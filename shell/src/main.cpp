#include <gtk/gtk.h>
#include <webkit2/webkit2.h>
#include <JavaScriptCore/JavaScript.h>

#include <cairo.h>
#include <dlfcn.h>
#include <fontconfig/fontconfig.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using Json = nlohmann::json;

namespace {

constexpr const char* kHandlerName = "anvil";
constexpr std::size_t kMaxJsMessageBytes = 32U * 1024U * 1024U;
constexpr std::size_t kMaxPendingJsMessages = 600;

struct ShellOptions {
    bool smoke_test = false;
    bool e2e = false;
    bool dev_mode = false;
    std::string screenshot_path;
    int screenshot_delay_seconds = 4;
    std::string workspace;
    std::string e2e_file;
    int e2e_hover_line = 0;
    int e2e_hover_character = 0;
    // Close the window after this many milliseconds, as the window manager's
    // close button does. Used by the shutdown regression test.
    int e2e_quit_after_ms = 0;
    std::string ui_dir;
    std::string core_path;
    std::string lang;
};

// The UI resolves "auto" from this value. LC_ALL wins over LC_MESSAGES and
// LANG, matching POSIX precedence. ANVIL_LANG and --lang exist for tests and
// deterministic screenshots.
std::string system_locale(const ShellOptions& options) {
    std::string value = options.lang;
    for (const char* name : {"ANVIL_LANG", "LC_ALL", "LC_MESSAGES", "LANG"}) {
        if (!value.empty()) break;
        const char* env = std::getenv(name);
        if (env != nullptr && *env != '\0') value = env;
    }
    if (value.empty()) return "en";
    std::string normalized;
    normalized.reserve(std::min<std::size_t>(value.size(), 64));
    for (const unsigned char c : value) {
        if (normalized.size() >= 64) break;
        if (c < 0x20 || c == 0x7f) continue;
        normalized.push_back(static_cast<char>(std::tolower(c)));
    }
    return normalized.empty() ? "en" : normalized;
}

std::filesystem::path shell_config_dir() {
    if (const char* env = std::getenv("ANVIL_CONFIG_DIR"); env != nullptr && *env != '\0') {
        return env;
    }
    if (const char* xdg = std::getenv("XDG_CONFIG_HOME"); xdg != nullptr && *xdg != '\0') {
        return std::filesystem::path(xdg) / "anvil";
    }
    const char* home = std::getenv("HOME");
    if (home != nullptr && *home != '\0') {
        return std::filesystem::path(home) / ".config" / "anvil";
    }
    return {};
}

// The UI renders before the core has answered system/info. Reading only the
// persisted theme id here lets the first frame use the user's theme instead of
// flashing the default. The value is an allowlisted enum; the core remains the
// owner of the setting and re-validates every write.
std::string initial_ui_theme() {
    const std::filesystem::path config_dir = shell_config_dir();
    if (config_dir.empty()) return "dark";
    const std::filesystem::path path = config_dir / "settings.json";
    std::ifstream input(path, std::ios::binary);
    if (!input) return "dark";
    std::string content((std::istreambuf_iterator<char>(input)),
                        std::istreambuf_iterator<char>());
    if (content.size() > 256U * 1024U) return "dark";
    const Json parsed = Json::parse(content, nullptr, false);
    if (parsed.is_discarded() || !parsed.is_object()) return "dark";
    const auto item = parsed.find("ui.theme");
    if (item == parsed.end() || !item->is_string()) return "dark";
    const std::string theme = item->get<std::string>();
    if (theme == "auto" || theme == "dark" || theme == "light" || theme == "high-contrast") {
        return theme;
    }
    return "dark";
}

// Enumerates installed font families through fontconfig. This is read-only and
// bounded: at most 300 unique families are returned, sorted by name. The UI
// treats the result as suggestions; free-text family names are still allowed.
Json list_font_families() {
    Json families = Json::array();
    if (FcInit() == FcFalse) {
        return Json{{"families", families}, {"truncated", false}};
    }
    FcPattern* pattern = FcPatternCreate();
    FcObjectSet* object_set =
        FcObjectSetBuild(FC_FAMILY, FC_SPACING, static_cast<char*>(nullptr));
    if (pattern == nullptr || object_set == nullptr) {
        if (object_set != nullptr) FcObjectSetDestroy(object_set);
        if (pattern != nullptr) FcPatternDestroy(pattern);
        return Json{{"families", families}, {"truncated", false}};
    }
    std::set<std::string> seen;
    std::vector<std::pair<std::string, bool>> entries;
    bool truncated = false;
    auto add_family = [&](std::string name, bool monospace) {
        const std::size_t begin = name.find_first_not_of(" \t");
        if (begin == std::string::npos) return true;
        const std::size_t end = name.find_last_not_of(" \t");
        name = name.substr(begin, end - begin + 1);
        if (name.empty() || name.size() > 128) return true;
        if (!seen.insert(name).second) return true;
        if (entries.size() >= 300) {
            truncated = true;
            return false;
        }
        entries.emplace_back(std::move(name), monospace);
        return true;
    };
    if (FcFontSet* fonts = FcFontList(nullptr, pattern, object_set); fonts != nullptr) {
        for (int index = 0; index < fonts->nfont && !truncated; ++index) {
            int spacing = FC_PROPORTIONAL;
            const bool monospace =
                FcPatternGetInteger(fonts->fonts[index], FC_SPACING, 0, &spacing) ==
                    FcResultMatch &&
                (spacing == FC_MONO || spacing == FC_DUAL || spacing == FC_CHARCELL);
            // Fontconfig can expose multiple family values per pattern, and a
            // single value may list aliases separated by commas. The settings
            // validator rejects commas, so split them into real families.
            for (int family_index = 0; !truncated; ++family_index) {
                FcChar8* family = nullptr;
                if (FcPatternGetString(fonts->fonts[index], FC_FAMILY, family_index,
                                       &family) != FcResultMatch ||
                    family == nullptr) {
                    break;
                }
                const std::string value(reinterpret_cast<const char*>(family));
                std::size_t start = 0;
                while (start <= value.size() && !truncated) {
                    const std::size_t comma = value.find(',', start);
                    const std::string alias =
                        value.substr(start, comma == std::string::npos
                                               ? std::string::npos
                                               : comma - start);
                    if (!add_family(alias, monospace)) break;
                    if (comma == std::string::npos) break;
                    start = comma + 1;
                }
            }
        }
        FcFontSetDestroy(fonts);
    }
    FcObjectSetDestroy(object_set);
    FcPatternDestroy(pattern);
    std::sort(entries.begin(), entries.end(),
              [](const auto& left, const auto& right) { return left.first < right.first; });
    for (const auto& [family, monospace] : entries) {
        families.push_back(Json{{"family", family}, {"monospace", monospace}});
    }
    return Json{{"families", families}, {"truncated", truncated}};
}

struct WriteTask {
    std::string data;
};

struct ShellApp {
    ShellOptions options;
    GtkApplication* application = nullptr;
    GtkWindow* window = nullptr;
    WebKitWebView* web_view = nullptr;
    WebKitUserContentManager* content_manager = nullptr;
    GSubprocess* core = nullptr;
    GOutputStream* core_stdin = nullptr;
    GDataInputStream* core_stdout = nullptr;
    GDataInputStream* core_stderr = nullptr;
    GCancellable* cancellable = nullptr;

    bool page_ready = false;
    bool js_ready = false;
    bool shutting_down = false;
    bool allow_close = false;
    bool ready_received = false;
    bool screenshot_taken = false;
    bool quit_scheduled = false;
    int exit_code = 0;

    std::deque<std::string> js_queue;
    std::deque<std::string> write_queue;
    bool writing = false;

    std::string initial_workspace;
    int core_generation = 0;
    std::set<std::string> allowed_workspaces;

    void allow_workspace(const std::string& path) {
        std::error_code ec;
        const std::filesystem::path canonical =
            std::filesystem::canonical(path, ec);
        if (!ec && std::filesystem::is_directory(canonical)) {
            allowed_workspaces.insert(canonical.string());
        }
    }

    bool workspace_allowed(const std::string& path, std::string* reason) {
        std::error_code ec;
        const std::filesystem::path canonical =
            std::filesystem::canonical(path, ec);
        if (ec || !std::filesystem::is_directory(canonical)) {
            if (reason != nullptr) *reason = "Workspace is not an accessible directory";
            return false;
        }
        if (allowed_workspaces.count(canonical.string()) != 0) return true;

        // A user-approved recent project is also allowed. The recent file is
        // read-only user configuration, bounded here, and every path is
        // canonicalised and checked to be a directory before use.
        const std::filesystem::path recent_path = shell_config_dir() / "recent.json";
        std::ifstream input(recent_path, std::ios::binary);
        if (input) {
            std::string content((std::istreambuf_iterator<char>(input)),
                                std::istreambuf_iterator<char>());
            if (content.size() <= 256U * 1024U) {
                const Json recent = Json::parse(content, nullptr, false);
                if (recent.is_array()) {
                    for (const auto& item : recent) {
                        if (!item.is_object() || !item.contains("path") ||
                            !item["path"].is_string()) {
                            continue;
                        }
                        std::error_code item_ec;
                        const auto item_path = std::filesystem::canonical(
                            item["path"].get<std::string>(), item_ec);
                        if (!item_ec && std::filesystem::is_directory(item_path)) {
                            allowed_workspaces.insert(item_path.string());
                        }
                    }
                }
            }
        }
        if (allowed_workspaces.count(canonical.string()) != 0) return true;
        if (reason != nullptr) {
            *reason = "Workspace must be chosen through the native folder dialog, a recent project, or the command line";
        }
        return false;
    }
    std::string base_uri;
    guint timeout_id = 0;
    guint startup_budget_seconds = 30;
    guint screenshot_timer_id = 0;
};

std::string json_dump(const Json& value) { return value.dump(); }

void evaluate_js(ShellApp* app, const std::string& script);

void send_js(ShellApp* app, const Json& message) {
    std::string script = "window.__anvilReceive(" + json_dump(message) + ");";
    // Gate on the page having spoken to us, not on WEBKIT_LOAD_FINISHED: a
    // module bundle may still be executing when the load event fires, so an
    // early flush delivers events before __anvilReceive exists. That failure is
    // engine-timing dependent and was observed on Debian 12's WebKitGTK.
    if (!app->js_ready) {
        if (app->js_queue.size() < kMaxPendingJsMessages) {
            app->js_queue.push_back(std::move(script));
        }
        return;
    }
    evaluate_js(app, script);
}

void send_js_response(ShellApp* app, const Json& id, Json result) {
    send_js(app, Json{{"type", "response"}, {"id", id}, {"result", std::move(result)}});
}

void send_js_error(ShellApp* app, const Json& id, int code, const std::string& message) {
    send_js(app, Json{{"type", "response"},
                      {"id", id},
                      {"error", {{"code", code}, {"message", message}}}});
}

void send_js_event(ShellApp* app, const std::string& method, Json params) {
    send_js(app, Json{{"type", "event"}, {"method", method}, {"params", std::move(params)}});
}

void evaluate_js(ShellApp* app, const std::string& script) {
    if (app->web_view == nullptr) return;
#if defined(ANVIL_WEBKIT_HAS_EVALUATE_JAVASCRIPT)
    webkit_web_view_evaluate_javascript(app->web_view, script.c_str(),
                                        static_cast<gssize>(script.size()), nullptr, nullptr,
                                        nullptr, nullptr, nullptr);
#else
    // WebKitGTK before 2.40 (Ubuntu 20.04 and 22.04) has no
    // webkit_web_view_evaluate_javascript(); the run_javascript entry point
    // executes in the main world with the same semantics this bridge needs.
    webkit_web_view_run_javascript(app->web_view, script.c_str(), nullptr, nullptr, nullptr);
#endif
}

void flush_js_queue(ShellApp* app) {
    while (!app->js_queue.empty()) {
        std::string script = std::move(app->js_queue.front());
        app->js_queue.pop_front();
        evaluate_js(app, script);
    }
}

std::string detect_ui_dir(const ShellOptions& options) {
    if (!options.ui_dir.empty()) return options.ui_dir;
    if (const char* env = std::getenv("ANVIL_UI_DIR"); env != nullptr && *env != '\0') {
        return env;
    }
    const fs::path installed = "/usr/share/anvil/ui";
    if (fs::exists(installed / "index.html")) return installed.string();

    std::error_code ec;
    const fs::path executable = fs::read_symlink("/proc/self/exe", ec);
    if (!ec) {
        const fs::path directory = executable.parent_path();
        for (const fs::path& candidate : {directory / "ui", directory / "../share/anvil/ui",
                                          directory / "../../apps/desktop/dist"}) {
            if (fs::exists(candidate / "index.html")) {
                return fs::weakly_canonical(candidate, ec).string();
            }
        }
    }
    return installed.string();
}

std::string detect_core_path(const ShellOptions& options) {
    if (!options.core_path.empty()) return options.core_path;
    if (const char* env = std::getenv("ANVIL_CORE_PATH"); env != nullptr && *env != '\0') {
        return env;
    }
    std::error_code ec;
    const fs::path executable = fs::read_symlink("/proc/self/exe", ec);
    if (!ec) {
        const fs::path sibling = executable.parent_path() / "anvil-core";
        if (fs::exists(sibling)) return sibling.string();
    }
    const fs::path installed = "/usr/lib/anvil/anvil-core";
    if (fs::exists(installed)) return installed.string();
    if (gchar* found = g_find_program_in_path("anvil-core"); found != nullptr) {
        std::string result = found;
        g_free(found);
        return result;
    }
    return {};
}

void write_next(ShellApp* app);

struct WriteContext {
    ShellApp* app;
    WriteTask* task;
};

void write_finished(GObject* source, GAsyncResult* result, gpointer user_data) {
    auto* context = static_cast<WriteContext*>(user_data);
    ShellApp* app = context->app;
    delete context->task;
    delete context;
    GError* error = nullptr;
    gsize written = 0;
    const gboolean ok = g_output_stream_write_all_finish(G_OUTPUT_STREAM(source), result,
                                                         &written, &error);
    (void)written;
    app->writing = false;
    if (!ok) {
        if (error != nullptr) {
            if (!app->shutting_down) {
                g_printerr("anvil: core stdin write failed: %s\n", error->message);
                send_js_event(app, "core:error",
                              Json{{"message", "lost the core connection"}});
            }
            g_error_free(error);
        }
        app->write_queue.clear();
        return;
    }
    write_next(app);
}

void write_next(ShellApp* app) {
    if (app->writing || app->shutting_down || app->core_stdin == nullptr) return;
    if (app->write_queue.empty()) return;
    app->writing = true;
    auto* task = new WriteTask{std::move(app->write_queue.front())};
    app->write_queue.pop_front();
    auto* context = new WriteContext{app, task};
    g_output_stream_write_all_async(app->core_stdin, task->data.data(), task->data.size(),
                                    G_PRIORITY_DEFAULT, app->cancellable, write_finished,
                                    context);
}

void enqueue_core_line(ShellApp* app, const std::string& line) {
    if (app->core_stdin == nullptr) return;
    if (app->write_queue.size() > 512) {
        send_js_event(app, "core:overloaded", Json::object());
        return;
    }
    app->write_queue.push_back(line + "\n");
    write_next(app);
}

void handle_core_line(ShellApp* app, const std::string& line, bool is_stderr) {
    if (is_stderr) {
        std::string safe = line;
        if (safe.size() > 8192) safe.resize(8192);
        send_js_event(app, "core:log", Json{{"line", safe}});
        return;
    }
    if (line.empty()) return;
    const Json message = Json::parse(line, nullptr, false);
    if (message.is_discarded() || !message.is_object()) {
        send_js_event(app, "core:protocolError", Json{{"message", "invalid core message"}});
        return;
    }
    if (message.contains("method") && message["method"].is_string()) {
        send_js_event(app, message["method"].get<std::string>(),
                      message.value("params", Json::object()));
        return;
    }
    if (!message.contains("id")) return;
    const Json id = message["id"];
    if (message.contains("error")) {
        send_js(app, Json{{"type", "response"}, {"id", id}, {"error", message["error"]}});
    } else {
        send_js_response(app, id, message.value("result", Json()));
    }
}

void read_core_line(ShellApp* app, GDataInputStream* stream, bool is_stderr, int generation);

struct ReadContext {
    ShellApp* app;
    bool is_stderr;
    int generation;
};

void core_line_ready(GObject* source, GAsyncResult* result, gpointer user_data) {
    auto* context = static_cast<ReadContext*>(user_data);
    ShellApp* app = context->app;
    const bool is_stderr = context->is_stderr;
    const int generation = context->generation;
    delete context;

    GError* error = nullptr;
    gsize length = 0;
    gchar* line = g_data_input_stream_read_line_finish(
        G_DATA_INPUT_STREAM(source), result, &length, &error);
    if (line == nullptr) {
        if (error != nullptr) {
            if (!app->shutting_down && error->code != G_IO_ERROR_CANCELLED) {
                g_printerr("anvil: core stream ended: %s\n", error->message);
            }
            g_error_free(error);
        }
        return;
    }
    if (generation == app->core_generation && !app->shutting_down) {
        handle_core_line(app, std::string(line, length), is_stderr);
    }
    g_free(line);
    if (generation == app->core_generation && !app->shutting_down) {
        read_core_line(app, G_DATA_INPUT_STREAM(source), is_stderr, generation);
    }
}

void read_core_line(ShellApp* app, GDataInputStream* stream, bool is_stderr, int generation) {
    if (app->shutting_down || stream == nullptr) return;
    auto* context = new ReadContext{app, is_stderr, generation};
    g_data_input_stream_read_line_async(stream, G_PRIORITY_DEFAULT, app->cancellable,
                                        core_line_ready, context);
}

void core_wait_finished(GObject* source, GAsyncResult* result, gpointer user_data) {
    auto* app = static_cast<ShellApp*>(user_data);
    if (app->core == nullptr || G_SUBPROCESS(source) != app->core) return;
    GError* error = nullptr;
    if (g_subprocess_wait_finish(G_SUBPROCESS(source), result, &error)) {
        if (g_subprocess_get_if_exited(G_SUBPROCESS(source))) {
            const int status = g_subprocess_get_exit_status(G_SUBPROCESS(source));
            if (!app->shutting_down && status != 0) {
                send_js_event(app, "core:exited", Json{{"code", status}});
            }
        } else if (g_subprocess_get_if_signaled(G_SUBPROCESS(source))) {
            const int signal = g_subprocess_get_term_sig(G_SUBPROCESS(source));
            if (!app->shutting_down) {
                send_js_event(app, "core:exited", Json{{"signal", signal}});
            }
        }
    } else {
        if (error != nullptr) g_error_free(error);
    }
}

void start_core(ShellApp* app) {
    ++app->core_generation;
    const int generation = app->core_generation;
    const std::string core_path = detect_core_path(app->options);
    if (core_path.empty() || !fs::exists(core_path)) {
        send_js_event(app, "core:error",
                      Json{{"message", "anvil-core was not found; set ANVIL_CORE_PATH"}});
        return;
    }
    std::vector<std::string> arguments{core_path, "--stdio"};
    if (app->options.dev_mode) arguments.push_back("--dev");
    std::vector<const gchar*> argv;
    argv.reserve(arguments.size() + 1);
    for (const auto& argument : arguments) argv.push_back(argument.c_str());
    argv.push_back(nullptr);

    GError* error = nullptr;
    app->core = g_subprocess_newv(
        argv.data(),
        static_cast<GSubprocessFlags>(G_SUBPROCESS_FLAGS_STDIN_PIPE |
                                      G_SUBPROCESS_FLAGS_STDOUT_PIPE |
                                      G_SUBPROCESS_FLAGS_STDERR_PIPE),
        &error);
    if (app->core == nullptr) {
        const std::string message = error != nullptr ? error->message : "unknown error";
        if (error != nullptr) g_error_free(error);
        send_js_event(app, "core:error", Json{{"message", "cannot start anvil-core: " + message}});
        return;
    }
    app->core_stdin = g_subprocess_get_stdin_pipe(app->core);
    GInputStream* stdout_pipe = g_subprocess_get_stdout_pipe(app->core);
    GInputStream* stderr_pipe = g_subprocess_get_stderr_pipe(app->core);
    app->core_stdout = g_data_input_stream_new(stdout_pipe);
    app->core_stderr = g_data_input_stream_new(stderr_pipe);
    g_object_unref(stdout_pipe);
    g_object_unref(stderr_pipe);
    g_data_input_stream_set_newline_type(app->core_stdout, G_DATA_STREAM_NEWLINE_TYPE_LF);
    g_data_input_stream_set_newline_type(app->core_stderr, G_DATA_STREAM_NEWLINE_TYPE_LF);

    read_core_line(app, app->core_stdout, false, generation);
    read_core_line(app, app->core_stderr, true, generation);
    g_subprocess_wait_async(app->core, app->cancellable, core_wait_finished, app);
    send_js_event(app, "core:started", Json{{"path", core_path}});
}

// WebKit's web process is a separate OS process, and the UI process owns its
// lifetime. Exiting the UI process while the view is alive leaves the web
// process to discover a dead IPC channel and exit on its own; on some drivers
// that exit path runs a library destructor against a half-torn-down heap and
// segfaults, which apport reports as "WebKitWebProcess crashed" right after
// the user closes the window (BUG-019).
//
// Destroy the view first, then leave the loop on an idle callback so GTK and
// WebKit can finish the teardown they started. The quit must never happen
// inside the window's "destroy" handler: that signal runs *before* GTK
// finalizes the window's children.
void destroy_web_view(ShellApp* app) {
    if (app->web_view == nullptr) return;
    GtkWidget* view = GTK_WIDGET(app->web_view);

    // WebKit keeps a spare web process in a pool after its view is destroyed,
    // so destroying the view does not mean the process is gone. It is then
    // disconnected when the UI process exits and runs its own teardown; on
    // some graphics drivers that teardown crashes inside a library destructor,
    // and apport reports "WebKitWebProcess crashed" right after the window
    // closes (BUG-019). Terminating it explicitly makes the shutdown
    // deterministic and leaves nothing running behind the UI process.
    //
    // Resolved at runtime: WebKitGTK 2.18 (Astra 2.12) may not export it, and
    // a direct call would fail to link there.
    using TerminateWebProcess = void (*)(WebKitWebView*);
    static const auto terminate = reinterpret_cast<TerminateWebProcess>(
        dlsym(RTLD_DEFAULT, "webkit_web_view_terminate_web_process"));
    if (terminate != nullptr) terminate(WEBKIT_WEB_VIEW(view));

    app->web_view = nullptr;
    if (GTK_IS_WIDGET(view)) gtk_widget_destroy(view);
}

gboolean quit_idle(gpointer user_data) {
    auto* app = static_cast<ShellApp*>(user_data);
    g_application_quit(G_APPLICATION(app->application));
    return G_SOURCE_REMOVE;
}

// WebKit tears its web process down asynchronously after the view is destroyed,
// and that teardown needs the main loop to keep running: it is IPC, not a
// destructor. Quitting on the next idle lets the UI process exit first, which
// is exactly the state that leaves the web process to die on its own (and, on
// some GPU drivers, to crash inside a library destructor). The grace period is
// short enough to be invisible and long enough for the normal case; a web
// process that is still busy when it expires is terminated by WebKit when the
// context is finalized, not by us.
constexpr guint kWebProcessGraceMs = 300;

void request_quit(ShellApp* app) {
    destroy_web_view(app);
    if (app->quit_scheduled) return;
    app->quit_scheduled = true;
    g_timeout_add(kWebProcessGraceMs, quit_idle, app);
}

void stop_core(ShellApp* app) {
    ++app->core_generation;
    if (app->core == nullptr) return;
    if (app->cancellable != nullptr) g_cancellable_cancel(app->cancellable);
    if (app->core_stdin != nullptr) {
        g_output_stream_close(app->core_stdin, nullptr, nullptr);
        app->core_stdin = nullptr;
    }
    g_subprocess_force_exit(app->core);
    // Objects are intentionally released when the process exits. The window
    // close path must not block on a child that may be wedged; the core's
    // sandboxed children die through PDEATHSIG / bwrap --die-with-parent.
    app->core = nullptr;
    app->core_stdout = nullptr;
    app->core_stderr = nullptr;
    app->writing = false;
    app->write_queue.clear();
    app->cancellable = g_cancellable_new();
}

std::string choose_folder(ShellApp* app, const char* title) {
    GtkWidget* dialog = gtk_file_chooser_dialog_new(
        title, app->window, GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER, "Cancel",
        GTK_RESPONSE_CANCEL, "Open", GTK_RESPONSE_ACCEPT, nullptr);
    std::string result;
    if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT) {
        char* filename = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dialog));
        if (filename != nullptr) {
            result = filename;
            g_free(filename);
        }
    }
    gtk_widget_destroy(dialog);
    return result;
}

std::string choose_file(ShellApp* app, const char* title) {
    GtkWidget* dialog = gtk_file_chooser_dialog_new(
        title, app->window, GTK_FILE_CHOOSER_ACTION_OPEN, "Cancel", GTK_RESPONSE_CANCEL,
        "Open", GTK_RESPONSE_ACCEPT, nullptr);
    std::string result;
    if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT) {
        char* filename = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dialog));
        if (filename != nullptr) {
            result = filename;
            g_free(filename);
        }
    }
    gtk_widget_destroy(dialog);
    return result;
}

void capture_screenshot(ShellApp* app);

void screenshot_ready(GObject* source, GAsyncResult* result, gpointer user_data) {
    auto* app = static_cast<ShellApp*>(user_data);
    GError* error = nullptr;
    cairo_surface_t* surface = webkit_web_view_get_snapshot_finish(WEBKIT_WEB_VIEW(source),
                                                                   result, &error);
    if (surface == nullptr) {
        g_printerr("anvil: screenshot failed: %s\n",
                   error != nullptr ? error->message : "unknown error");
        if (error != nullptr) g_error_free(error);
        app->exit_code = 1;
        request_quit(app);
        return;
    }
    const cairo_status_t status =
        cairo_surface_write_to_png(surface, app->options.screenshot_path.c_str());
    cairo_surface_destroy(surface);
    if (status != CAIRO_STATUS_SUCCESS) {
        g_printerr("anvil: cannot write screenshot: %s\n",
                   cairo_status_to_string(status));
        app->exit_code = 1;
    } else {
        std::printf("SCREENSHOT %s\n", app->options.screenshot_path.c_str());
        std::fflush(stdout);
    }
    app->screenshot_taken = true;
    request_quit(app);
}

void capture_screenshot(ShellApp* app) {
    if (app->web_view == nullptr || app->screenshot_taken) return;
    webkit_web_view_get_snapshot(app->web_view, WEBKIT_SNAPSHOT_REGION_VISIBLE,
                                 WEBKIT_SNAPSHOT_OPTIONS_NONE, app->cancellable,
                                 screenshot_ready, app);
}

gboolean screenshot_timer(gpointer user_data) {
    auto* app = static_cast<ShellApp*>(user_data);
    app->screenshot_timer_id = 0;
    if (app->shutting_down) return G_SOURCE_REMOVE;
    capture_screenshot(app);
    return G_SOURCE_REMOVE;
}

void handle_ready(ShellApp* app, const Json& params) {
    if (app->ready_received) return;
    app->ready_received = true;
    // Ready means the startup watchdog must never fire later during normal use.
    if (app->timeout_id != 0) {
        g_source_remove(app->timeout_id);
        app->timeout_id = 0;
    }
    const bool ok = params.value("ok", true);
    if (!ok && app->options.smoke_test) {
        const std::string error = params.value("error", "UI did not become ready");
        std::printf("SMOKE_FAIL %s\n", error.c_str());
        std::fflush(stdout);
        app->exit_code = 1;
        request_quit(app);
        return;
    }
    if (app->options.e2e && app->options.e2e_hover_line > 0) {
        const std::string script =
            "window.__anvilTest && window.__anvilTest.hover(" +
            std::to_string(app->options.e2e_hover_line) + "," +
            std::to_string(app->options.e2e_hover_character) + ");";
        evaluate_js(app, script);
    }
    if (!app->options.screenshot_path.empty()) {
        const int delay = std::max(1, app->options.screenshot_delay_seconds);
        app->screenshot_timer_id =
            g_timeout_add_seconds(static_cast<guint>(delay), screenshot_timer, app);
        return;
    }
    if (app->options.smoke_test) {
        std::printf("SMOKE_OK\n");
        std::fflush(stdout);
        request_quit(app);
    }
}

void handle_shell_message(ShellApp* app, const Json& message) {
    const std::string type = message.value("type", "");
    const std::string method = message.value("method", "");
    const Json id = message.value("id", Json());
    const Json params = message.value("params", Json::object());

    if (method == "shell/ready" && type == "notification") {
        handle_ready(app, params);
        return;
    }
    if (method == "shell/log" && type == "notification") {
        const std::string line = params.value("line", "");
        g_printerr("anvil-ui: %s\n", line.substr(0, 4096).c_str());
        return;
    }
    if (type != "request") return;

    if (method == "shell/info") {
        send_js_response(app, id,
                         Json{{"version", ANVIL_VERSION},
                              {"native", true},
                              {"platform", "linux"},
                              {"uiDir", app->options.ui_dir},
                              {"core", app->options.core_path},
                              {"devMode", app->options.dev_mode}});
        return;
    }
    if (method == "shell/listFonts") {
        send_js_response(app, id, list_font_families());
        return;
    }
    if (method == "shell/openFolder") {
        const std::string path = choose_folder(app, "Open Folder");
        if (path.empty()) {
            send_js_response(app, id, Json{{"cancelled", true}});
        } else {
            app->allow_workspace(path);
            send_js_response(app, id, Json{{"path", path}});
        }
        return;
    }
    if (method == "shell/openFile") {
        const std::string path = choose_file(app, "Open File");
        if (path.empty()) {
            send_js_response(app, id, Json{{"cancelled", true}});
        } else {
            app->allow_workspace(std::filesystem::path(path).parent_path().string());
            send_js_response(app, id, Json{{"path", path}});
        }
        return;
    }
    if (method == "shell/setTitle") {
        const std::string title = params.value("title", "Anvil IDE");
        gtk_window_set_title(app->window, title.substr(0, 200).c_str());
        send_js_response(app, id, Json{{"ok", true}});
        return;
    }
    if (method == "shell/close") {
        app->allow_close = true;
        send_js_response(app, id, Json{{"ok", true}});
        gtk_window_close(app->window);
        return;
    }
    if (method == "shell/restartCore") {
        app->shutting_down = false;
        stop_core(app);
        start_core(app);
        send_js_response(app, id, Json{{"ok", true}});
        return;
    }
    send_js_error(app, id, -32601, "Unknown shell method: " + method);
}

void forward_to_core(ShellApp* app, const Json& message) {
    // Every message from the page passes through here, and the first one proves
    // the bundle has run and installed window.__anvilReceive. Releasing the
    // queue at this single choke point avoids two failures: flushing on
    // WEBKIT_LOAD_FINISHED, which can precede the module and leaves a blank
    // window on older WebKitGTK; and waiting for shell/ready, which the UI only
    // sends after it has heard from the core. The first message is normally a
    // core request (system/info), not a shell/* one, so the trigger cannot live
    // in handle_shell_message.
    if (!app->js_ready) {
        app->js_ready = true;
        flush_js_queue(app);
    }

    const std::string type = message.value("type", "");
    const std::string method = message.value("method", "");
    const Json params = message.value("params", Json::object());
    if (method.empty() || method.rfind("shell/", 0) == 0) {
        handle_shell_message(app, message);
        return;
    }
    const int api_version = message.value("apiVersion", 0);
    if (api_version != 1) {
        send_js_error(app, message.value("id", Json()), -32600,
                      "apiVersion 1 is required");
        return;
    }
    if (method == "workspace/open") {
        if (!params.is_object() || !params.contains("path") ||
            !params["path"].is_string()) {
            send_js_error(app, message.value("id", Json()), -32602,
                          "workspace/open requires a path");
            return;
        }
        std::string reason;
        if (!app->workspace_allowed(params["path"].get<std::string>(), &reason)) {
            send_js_error(app, message.value("id", Json()), -32002, reason);
            return;
        }
    }
    Json request{{"jsonrpc", "2.0"}, {"method", method}, {"params", params},
                 {"apiVersion", 1}};
    if (type == "request") {
        if (!message.contains("id")) {
            send_js_error(app, Json(), -32600, "request id is required");
            return;
        }
        request["id"] = message["id"];
        if (method == "workspace/open" && params.is_object() && params.contains("path") &&
            params["path"].is_string()) {
            app->initial_workspace = params["path"].get<std::string>();
        }
    } else if (type != "notification") {
        send_js_error(app, message.value("id", Json()), -32600, "unknown message type");
        return;
    }
    enqueue_core_line(app, request.dump());
}

// Serialize the page's postMessage argument to JSON.
//
// The JSCValue helpers (webkit_javascript_result_get_js_value, jsc_value_to_json)
// arrived in WebKitGTK 2.22. Astra Linux 2.12 ships 2.18, where they do not
// exist at all: the shell would fail to load with undefined symbols, so a
// package built for the current API cannot run there. The JavaScriptCore C API
// below exists in every version from 2.18 to 2.52 and is therefore the single
// code path.
//
// The two WebKit entry points are resolved with dlsym rather than called
// directly: they are marked deprecated in newer headers, and a direct call
// would fail the -Werror build. A missing symbol here also means the message
// cannot be read, so the function returns empty and the caller drops it.
std::string javascript_result_json(WebKitJavascriptResult* result) {
    using GetContext = JSGlobalContextRef (*)(WebKitJavascriptResult*);
    using GetValue = JSValueRef (*)(WebKitJavascriptResult*);
    static const auto get_context = reinterpret_cast<GetContext>(
        dlsym(RTLD_DEFAULT, "webkit_javascript_result_get_global_context"));
    static const auto get_value = reinterpret_cast<GetValue>(
        dlsym(RTLD_DEFAULT, "webkit_javascript_result_get_value"));
    if (get_context == nullptr || get_value == nullptr) return {};

    JSGlobalContextRef context = get_context(result);
    JSValueRef value = get_value(result);
    if (context == nullptr || value == nullptr) return {};
    if (!JSValueIsObject(context, value)) return {};

    JSValueRef exception = nullptr;
    JSStringRef json = JSValueCreateJSONString(context, value, 0, &exception);
    if (json == nullptr) return {};

    const std::size_t capacity = JSStringGetMaximumUTF8CStringSize(json);
    std::string text(capacity, '\0');
    const std::size_t written = JSStringGetUTF8CString(json, text.data(), capacity);
    JSStringRelease(json);
    if (written == 0) return {};
    // JSStringGetUTF8CString includes the terminating NUL in its count.
    text.resize(written - 1);
    return text;
}

void on_script_message(WebKitUserContentManager* manager, WebKitJavascriptResult* result,
                       gpointer user_data) {
    (void)manager;
    auto* app = static_cast<ShellApp*>(user_data);
    const std::string json_text = javascript_result_json(result);
    if (json_text.empty()) return;
    if (json_text.size() > kMaxJsMessageBytes) {
        g_printerr("anvil: oversized UI message ignored\n");
        return;
    }
    const Json message = Json::parse(json_text, nullptr, false);
    if (message.is_discarded() || !message.is_object()) {
        send_js_event(app, "core:protocolError", Json{{"message", "invalid UI message"}});
        return;
    }
    forward_to_core(app, message);
}

void on_load_changed(WebKitWebView* view, WebKitLoadEvent event, gpointer user_data) {
    (void)view;
    auto* app = static_cast<ShellApp*>(user_data);
    if (event == WEBKIT_LOAD_FINISHED) {
        app->page_ready = true;
        // No flush here: the queue is released when the UI reports ready, so
        // every message arrives after `window.__anvilReceive` is installed.
        gtk_widget_show_all(GTK_WIDGET(app->window));
    }
}

gboolean on_decide_policy(WebKitWebView* view, WebKitPolicyDecision* decision,
                          WebKitPolicyDecisionType decision_type, gpointer user_data) {
    (void)view;
    auto* app = static_cast<ShellApp*>(user_data);
    if (decision_type != WEBKIT_POLICY_DECISION_TYPE_NAVIGATION_ACTION &&
        decision_type != WEBKIT_POLICY_DECISION_TYPE_NEW_WINDOW_ACTION) {
        return FALSE;
    }
    WebKitNavigationAction* action =
        webkit_navigation_policy_decision_get_navigation_action(
            WEBKIT_NAVIGATION_POLICY_DECISION(decision));
    if (action == nullptr) {
        webkit_policy_decision_ignore(decision);
        return TRUE;
    }
    WebKitURIRequest* request = webkit_navigation_action_get_request(action);
    const char* uri = request != nullptr ? webkit_uri_request_get_uri(request) : nullptr;
    if (uri != nullptr && app->base_uri == uri) return FALSE;
    webkit_policy_decision_ignore(decision);
    return TRUE;
}

GtkWidget* on_create(WebKitWebView* view, WebKitNavigationAction* action, gpointer user_data) {
    (void)view;
    (void)action;
    (void)user_data;
    return nullptr;
}

gboolean on_permission_request(WebKitWebView* view, WebKitPermissionRequest* request,
                               gpointer user_data) {
    (void)view;
    (void)user_data;
    webkit_permission_request_deny(request);
    return TRUE;
}

gboolean on_context_menu(WebKitWebView* view, WebKitContextMenu* menu, GdkEvent* event,
                         WebKitHitTestResult* hit_test, gpointer user_data) {
    (void)view;
    (void)menu;
    (void)event;
    (void)hit_test;
    (void)user_data;
    return TRUE;
}

void on_download_started(WebKitWebContext* context, WebKitDownload* download,
                         gpointer user_data) {
    (void)context;
    (void)user_data;
    webkit_download_cancel(download);
}

void on_web_process_terminated(WebKitWebView* view, WebKitWebProcessTerminationReason reason,
                               gpointer user_data) {
    (void)view;
    auto* app = static_cast<ShellApp*>(user_data);
    const char* text = reason == WEBKIT_WEB_PROCESS_CRASHED ? "web process crashed"
                                                             : "web process terminated";
    send_js_event(app, "ui:processTerminated", Json{{"reason", text}});
}

// WebKitGTK 2.18 emits web-process-crashed with the old two-argument
// signature. Calling the three-argument handler for it would shift user_data
// into the reason parameter, so the adapter supplies the reason itself.
void on_web_process_crashed(WebKitWebView* view, gpointer user_data) {
    on_web_process_terminated(view, WEBKIT_WEB_PROCESS_CRASHED, user_data);
}

gboolean on_delete_event(GtkWidget* widget, GdkEvent* event, gpointer user_data) {
    (void)widget;
    (void)event;
    auto* app = static_cast<ShellApp*>(user_data);
    if (app->allow_close || app->shutting_down) return FALSE;
    send_js_event(app, "shell:closeRequested", Json::object());
    return TRUE;
}

void on_window_destroy(GtkWidget* widget, gpointer user_data) {
    (void)widget;
    auto* app = static_cast<ShellApp*>(user_data);
    app->shutting_down = true;
    if (app->timeout_id != 0) {
        g_source_remove(app->timeout_id);
        app->timeout_id = 0;
    }
    destroy_web_view(app);
    app->window = nullptr;
    if (app->cancellable != nullptr) g_cancellable_cancel(app->cancellable);
    stop_core(app);
    // Leave the loop only after this handler returns, so the window and its
    // children are finalized first.
    if (!app->quit_scheduled) {
        app->quit_scheduled = true;
        g_timeout_add(kWebProcessGraceMs, quit_idle, app);
    }
}

// The startup watchdog exists so a broken UI fails a *test* instead of hanging
// it. It must never end a user's session: WebKitGTK 2.18 on Astra 2.12 is a
// 2017 engine, and on a loaded or cold machine the bundle can take longer than
// any fixed budget. In a normal launch the watchdog therefore reports the delay
// and disarms; only the test modes (smoke, e2e, screenshot) treat it as a
// failure, because there the handshake is the thing being measured.
gboolean startup_timeout(gpointer user_data) {
    auto* app = static_cast<ShellApp*>(user_data);
    app->timeout_id = 0;
    const bool test_mode = app->options.smoke_test || app->options.e2e ||
                           !app->options.screenshot_path.empty();
    if (!test_mode) {
        std::fprintf(stderr,
                     "anvil: the UI has not reported ready after %u s; the window "
                     "will keep loading. Set ANVIL_STARTUP_TIMEOUT_SECONDS to "
                     "raise the budget.\n",
                     app->startup_budget_seconds);
        return G_SOURCE_REMOVE;
    }
    std::printf("SMOKE_TIMEOUT\n");
    std::fflush(stdout);
    app->exit_code = 1;
    request_quit(app);
    return G_SOURCE_REMOVE;
}

// The budget is configurable so a slow machine — a CI runner, an old Astra
// install, a cold disk — can be given room without weakening the check.
guint startup_budget_seconds() {
    const char* value = std::getenv("ANVIL_STARTUP_TIMEOUT_SECONDS");
    if (value == nullptr || *value == '\0') return 30;
    char* end = nullptr;
    const long parsed = std::strtol(value, &end, 10);
    if (end == value || parsed < 1 || parsed > 3600) return 30;
    return static_cast<guint>(parsed);
}

// The window icon is loaded from a file, never from the icon theme.
//
// 0.0.4-1 could break a system's image loaders by installing an AppArmor
// profile that displaced the distribution's own bwrap profile. When that
// happened, resolving a *named* icon ended in GTK's "image-missing" fallback,
// and GTK treats a failed fallback as fatal (the g_error assertion in
// gtkiconhelper.c), which aborts the process before the window is shown. A
// file load that fails is just a missing icon: the editor still starts, which
// is what a user needs from an IDE on a damaged system.
//
// The paths cover the installed package (/usr/share/icons/...) and a tarball
// unpacked anywhere (share/anvil/ui next to share/icons/...).
void set_window_icon(GtkWindow* window, const std::string& ui_dir) {
    std::vector<std::filesystem::path> candidates{
        "/usr/share/icons/hicolor/512x512/apps/anvil.png",
        "/usr/share/icons/hicolor/256x256/apps/anvil.png",
    };
    if (!ui_dir.empty()) {
        const std::filesystem::path ui(ui_dir);
        candidates.push_back(ui / ".." / ".." / "icons" / "hicolor" / "512x512" /
                             "apps" / "anvil.png");
        candidates.push_back(ui / ".." / "icons" / "hicolor" / "512x512" / "apps" /
                             "anvil.png");
    }
    for (const auto& candidate : candidates) {
        std::error_code ec;
        if (!std::filesystem::is_regular_file(candidate, ec)) continue;
        GError* error = nullptr;
        GdkPixbuf* pixbuf = gdk_pixbuf_new_from_file(candidate.string().c_str(), &error);
        if (pixbuf == nullptr) {
            // A broken loader is not a reason to refuse to start.
            if (error != nullptr) g_error_free(error);
            continue;
        }
        gtk_window_set_icon(window, pixbuf);
        g_object_unref(pixbuf);
        return;
    }
}

void on_activate(GtkApplication* application, gpointer user_data) {
    auto* app = static_cast<ShellApp*>(user_data);
    app->application = application;

    app->window = GTK_WINDOW(gtk_application_window_new(application));
    gtk_window_set_title(app->window, "Anvil IDE");
    gtk_window_set_default_size(app->window, 1400, 900);
    gtk_window_set_position(app->window, GTK_WIN_POS_CENTER);
    set_window_icon(app->window, app->options.ui_dir);

    app->content_manager = webkit_user_content_manager_new();
    webkit_user_content_manager_register_script_message_handler(app->content_manager,
                                                                kHandlerName);
    g_signal_connect(app->content_manager, "script-message-received::anvil",
                     G_CALLBACK(on_script_message), app);

    Json boot{{"native", true},
              {"version", ANVIL_VERSION},
              {"e2e", app->options.e2e},
              {"devMode", app->options.dev_mode},
              {"initialWorkspace", app->options.workspace},
              {"e2eFile", app->options.e2e_file},
              {"theme", initial_ui_theme()},
              {"locale", system_locale(app->options)}};
    std::string bootstrap =
        "window.__ANVIL_BOOT__ = " + boot.dump() +
        "; window.__ANVIL_NATIVE__ = true;";
    WebKitUserScript* script = webkit_user_script_new(
        bootstrap.c_str(), WEBKIT_USER_CONTENT_INJECT_TOP_FRAME,
        WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START, nullptr, nullptr);
    webkit_user_content_manager_add_script(app->content_manager, script);
    webkit_user_script_unref(script);

    app->web_view = WEBKIT_WEB_VIEW(
        webkit_web_view_new_with_user_content_manager(app->content_manager));
    WebKitSettings* settings = webkit_settings_new();
    webkit_settings_set_enable_javascript(settings, TRUE);
    webkit_settings_set_enable_webgl(settings, FALSE);
    // webkit_settings_set_enable_media() does not exist in WebKitGTK 2.18
    // (Astra). Media is disabled by default there, so skipping the call keeps
    // the same policy instead of breaking startup.
    using SetBoolean = void (*)(WebKitSettings*, gboolean);
    static const auto set_enable_media = reinterpret_cast<SetBoolean>(
        dlsym(RTLD_DEFAULT, "webkit_settings_set_enable_media"));
    if (set_enable_media != nullptr) set_enable_media(settings, FALSE);
    webkit_settings_set_enable_webaudio(settings, FALSE);
    webkit_settings_set_enable_page_cache(settings, FALSE);
    webkit_settings_set_enable_html5_local_storage(settings, FALSE);
    webkit_settings_set_javascript_can_access_clipboard(settings, TRUE);
    webkit_settings_set_allow_file_access_from_file_urls(settings, FALSE);
    webkit_settings_set_allow_universal_access_from_file_urls(settings, FALSE);
    webkit_settings_set_enable_developer_extras(settings, app->options.dev_mode);
    webkit_settings_set_enable_write_console_messages_to_stdout(settings, app->options.dev_mode);
    webkit_web_view_set_settings(app->web_view, settings);
    g_object_unref(settings);

    g_signal_connect(app->web_view, "load-changed", G_CALLBACK(on_load_changed), app);
    g_signal_connect(app->web_view, "decide-policy", G_CALLBACK(on_decide_policy), app);
    g_signal_connect(app->web_view, "create", G_CALLBACK(on_create), app);
    g_signal_connect(app->web_view, "permission-request", G_CALLBACK(on_permission_request), app);
    g_signal_connect(app->web_view, "context-menu", G_CALLBACK(on_context_menu), app);
    g_signal_connect(webkit_web_view_get_context(app->web_view), "download-started",
                     G_CALLBACK(on_download_started), app);
    // The signal was renamed in WebKitGTK 2.20: 2.18 (Astra) only has
    // web-process-crashed. Connecting a name the engine does not know raises a
    // GLib warning and silently leaves the web process unsupervised, so the
    // name is looked up instead of assumed.
    if (g_signal_lookup("web-process-terminated", WEBKIT_TYPE_WEB_VIEW) != 0) {
        g_signal_connect(app->web_view, "web-process-terminated",
                         G_CALLBACK(on_web_process_terminated), app);
    } else {
        g_signal_connect(app->web_view, "web-process-crashed",
                         G_CALLBACK(on_web_process_crashed), app);
    }
    g_signal_connect(app->window, "delete-event", G_CALLBACK(on_delete_event), app);
    g_signal_connect(app->window, "destroy", G_CALLBACK(on_window_destroy), app);
    gtk_container_add(GTK_CONTAINER(app->window), GTK_WIDGET(app->web_view));

    app->cancellable = g_cancellable_new();
    if (!app->options.workspace.empty()) app->allow_workspace(app->options.workspace);
    start_core(app);

    const fs::path index = fs::path(app->options.ui_dir) / "index.html";
    GError* error = nullptr;
    gchar* uri = g_filename_to_uri(index.c_str(), nullptr, &error);
    if (uri == nullptr) {
        g_printerr("anvil: cannot build UI URI: %s\n",
                   error != nullptr ? error->message : "unknown error");
        if (error != nullptr) g_error_free(error);
        app->exit_code = 1;
        request_quit(app);
        return;
    }
    app->base_uri = uri;
    webkit_web_view_load_uri(app->web_view, uri);
    g_free(uri);
    gtk_widget_show_all(GTK_WIDGET(app->window));
    app->startup_budget_seconds = startup_budget_seconds();
    app->timeout_id = g_timeout_add_seconds(app->startup_budget_seconds,
                                            startup_timeout, app);
    if (app->options.e2e_quit_after_ms > 0) {
        // Exactly what the window manager's close button does: a close request
        // the UI answers with shell/close. Used to exercise the real shutdown
        // path (and the WebKit teardown behind it) in tests.
        g_timeout_add(static_cast<guint>(app->options.e2e_quit_after_ms),
                      [](gpointer data) -> gboolean {
                          auto* shell = static_cast<ShellApp*>(data);
                          if (shell->window != nullptr) gtk_window_close(shell->window);
                          return G_SOURCE_REMOVE;
                      },
                      app);
    }
}

}  // namespace

int main(int argc, char** argv) {
    ShellOptions options;
    std::vector<std::string> positional;
    for (int i = 1; i < argc; ++i) {
        const std::string argument = argv[i];
        if (argument == "--version" || argument == "-v") {
            std::printf("anvil %s\n", ANVIL_VERSION);
            return 0;
        }
        if (argument == "--help" || argument == "-h") {
            std::printf("Usage: anvil [options] [workspace]\n"
                        "  --smoke-test            load the UI, verify the bridge, exit\n"
                        "  --screenshot PATH       capture the web view after startup\n"
                        "  --screenshot-delay SEC  seconds to wait before capture (default 4)\n"
                        "  --e2e                   enable UI test hooks\n"
                        "  --e2e-file PATH         open a workspace-relative file after startup\n"
                        "  --e2e-hover LINE:COL     show a clangd hover at a 1-based position\n"
                        "  --e2e-quit-after MS      close the window after MS milliseconds\n"
                        "  --workspace PATH        initial workspace\n"
                        "  --ui-dir PATH           override the bundled UI directory\n"
                        "  --core PATH             override the anvil-core path\n"
                        "  --lang LOCALE           override the UI locale (also ANVIL_LANG)\n"
                        "  --dev                   enable developer extras and debug logging\n");
            return 0;
        }
        if (argument == "--smoke-test") {
            options.smoke_test = true;
            continue;
        }
        if (argument == "--e2e") {
            options.e2e = true;
            continue;
        }
        if (argument == "--dev") {
            options.dev_mode = true;
            continue;
        }
        if (argument == "--screenshot" && i + 1 < argc) {
            options.screenshot_path = argv[++i];
            continue;
        }
        if (argument == "--screenshot-delay" && i + 1 < argc) {
            options.screenshot_delay_seconds = std::atoi(argv[++i]);
            continue;
        }
        if (argument == "--e2e-file" && i + 1 < argc) {
            options.e2e_file = argv[++i];
            options.e2e = true;
            continue;
        }
        if (argument == "--e2e-quit-after" && i + 1 < argc) {
            options.e2e_quit_after_ms = std::atoi(argv[++i]);
            options.e2e = true;
            continue;
        }
        if (argument == "--e2e-hover" && i + 1 < argc) {
            const std::string value = argv[++i];
            const std::size_t colon = value.find(':');
            if (colon != std::string::npos) {
                options.e2e_hover_line = std::atoi(value.substr(0, colon).c_str());
                options.e2e_hover_character =
                    std::atoi(value.substr(colon + 1).c_str());
                options.e2e = true;
            }
            continue;
        }
        if (argument == "--workspace" && i + 1 < argc) {
            options.workspace = argv[++i];
            continue;
        }
        if (argument == "--ui-dir" && i + 1 < argc) {
            options.ui_dir = argv[++i];
            continue;
        }
        if (argument == "--core" && i + 1 < argc) {
            options.core_path = argv[++i];
            continue;
        }
        if (argument == "--lang" && i + 1 < argc) {
            options.lang = argv[++i];
            continue;
        }
        if (argument.rfind("--", 0) == 0) {
            std::fprintf(stderr, "anvil: unknown option: %s\n", argument.c_str());
            return 2;
        }
        positional.push_back(argument);
    }
    if (options.workspace.empty() && !positional.empty()) {
        options.workspace = positional.front();
    }
    if (options.workspace.empty() && options.e2e) {
        options.workspace = fs::current_path().string();
    }
    // Desktop files and file-manager launches pass a file path. Open its
    // parent as the workspace and the file itself as the active editor.
    if (!options.workspace.empty()) {
        std::error_code ec;
        const fs::path absolute = fs::weakly_canonical(options.workspace, ec);
        if (!ec) options.workspace = absolute.string();
        if (fs::is_regular_file(options.workspace, ec)) {
            const fs::path file(options.workspace);
            if (options.e2e_file.empty()) options.e2e_file = file.filename().string();
            options.workspace = file.parent_path().string();
        }
    }
    options.ui_dir = detect_ui_dir(options);
    options.core_path = detect_core_path(options);
    if (options.ui_dir.empty() || !fs::exists(fs::path(options.ui_dir) / "index.html")) {
        std::fprintf(stderr, "anvil: UI bundle not found at %s\n", options.ui_dir.c_str());
        return 1;
    }

    auto* app = new ShellApp();
    app->options = options;
    GtkApplication* application =
        gtk_application_new("dev.anvil.Anvil", G_APPLICATION_NON_UNIQUE);
    app->application = application;
    g_signal_connect(application, "activate", G_CALLBACK(on_activate), app);
    char* gtk_argv[] = {argv[0], nullptr};
    const int status = g_application_run(G_APPLICATION(application), 1, gtk_argv);
    const int app_exit_code = app->exit_code;
    delete app;
    g_object_unref(application);
    if (status != 0) return status;
    return app_exit_code;
}
