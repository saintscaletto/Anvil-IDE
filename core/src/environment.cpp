#include "anvil/environment.hpp"

#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <optional>
#include <set>
#include <string>
#include <system_error>
#include <utility>

#include "anvil/util/fs_util.hpp"
#include "anvil/util/process.hpp"
#include "anvil/util/log.hpp"
#include "anvil/util/strings.hpp"

namespace anvil::environment {
namespace {

constexpr std::size_t kMaxDatabaseBytes = 64U * 1024U * 1024U;
constexpr std::size_t kMaxEntriesPerDatabase = 200'000;
constexpr std::size_t kMaxDiscoveredDatabases = 16;
constexpr std::size_t kMaxIncludeRoots = 32;
constexpr std::size_t kMaxQueryDrivers = 4;
constexpr std::size_t kMaxInspectedDirectories = 256;

// Directory names that must never be exposed to a language server, whether
// they are named by project data or by a settings file. These hold
// credentials, keys, and browser sessions.
constexpr const char* kSensitiveComponents[] = {
    ".ssh",     ".gnupg",  ".aws",          ".azure",    ".kube",   ".config",
    ".password-store",     ".pki",          ".mozilla",  ".thunderbird",
    ".docker",  ".cache",  ".npm",          ".git-credentials",     ".netrc",
    ".npmrc",   ".pypirc", ".vault-token",  "keyrings",  "credentials",
    "secrets",  "private-keys",
};

// System trees that a configured include path may not expose. /usr, /opt,
// /usr/local, /srv, /data and $HOME are handled separately.
constexpr const char* kDeniedSystemRoots[] = {"/etc", "/root", "/proc", "/sys",
                                              "/dev", "/run", "/boot"};

std::string trim_copy(std::string_view value) {
    const std::size_t begin = value.find_first_not_of(" \t\r\n");
    if (begin == std::string_view::npos) return {};
    const std::size_t end = value.find_last_not_of(" \t\r\n");
    return std::string(value.substr(begin, end - begin + 1));
}

bool is_control_free(const std::string& value) {
    for (const unsigned char c : value) {
        if (c < 0x20 || c == 0x7f) return false;
    }
    return true;
}

std::optional<fs::path> canonical_directory(const fs::path& candidate) {
    std::error_code ec;
    const fs::path canonical = fs::canonical(candidate, ec);
    if (ec || !fs::is_directory(canonical, ec)) return std::nullopt;
    return canonical;
}

bool has_prefix(const fs::path& path, const fs::path& prefix) {
    auto path_it = path.begin();
    auto prefix_it = prefix.begin();
    for (; prefix_it != prefix.end(); ++prefix_it, ++path_it) {
        if (path_it == path.end() || *path_it != *prefix_it) return false;
    }
    return true;
}

bool under_any(const fs::path& path, const char* const* roots, std::size_t count) {
    for (std::size_t index = 0; index < count; ++index) {
        if (has_prefix(path, roots[index])) return true;
    }
    return false;
}

std::optional<fs::path> home_directory() {
    const char* home = std::getenv("HOME");
    if (home == nullptr || *home == '\0') return std::nullopt;
    return canonical_directory(home);
}

std::string lowercase(std::string_view value) {
    std::string result(value);
    std::transform(result.begin(), result.end(), result.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return result;
}

bool is_version_component(const std::string& value) {
    if (value.empty()) return false;
    return std::all_of(value.begin(), value.end(), [](unsigned char c) {
        return std::isdigit(c) != 0 || c == '.';
    });
}

// A compiler executable name: an optional target triplet, the compiler, and an
// optional version.
//
//   g++   c++   clang++-18   gcc-10
//   x86_64-linux-gnu-g++-15   aarch64-linux-gnu-gcc   x86_64-w64-mingw32-g++
//
// The triplet form is not a corner case: on Debian and Ubuntu `/usr/bin/c++`
// is a symlink, and canonicalising it yields `x86_64-linux-gnu-g++-15`. The
// old filter only accepted `base[-version]`, so it rejected the canonical path,
// Anvil passed no --query-driver to clangd, and clangd then failed to discover
// GCC's C++ headers. On a toolchain newer than the clangd release (GCC 15 with
// clangd 18 on Ubuntu 26.04) that surfaced as `'string' file not found` for
// every standard header (BUG-018).
bool is_compiler_name(const std::string& name) {
    const std::vector<std::string> parts = strings::split(name, '-');
    if (parts.empty()) return false;
    std::size_t end = parts.size();
    if (end > 1 && is_version_component(parts[end - 1])) --end;
    if (end == 0) return false;
    const std::string& base = parts[end - 1];
    const bool known = base == "gcc" || base == "g++" || base == "cc" ||
                       base == "c++" || base == "clang" || base == "clang++";
    if (!known) return false;
    // Everything before the compiler is the target triplet. Keeping it to
    // letters, digits and underscores means a stray path separator, a space or
    // a shell metacharacter cannot ride along in the name.
    for (std::size_t index = 0; index + 1 < end; ++index) {
        if (parts[index].empty()) return false;
        for (const char character : parts[index]) {
            const unsigned char code = static_cast<unsigned char>(character);
            if (std::isalnum(code) == 0 && character != '_') return false;
        }
    }
    return true;
}

// Only these directories may contribute a driver automatically. The compiler
// path comes from compile_commands.json, which is project content and therefore
// untrusted; clangd executes whatever --query-driver names, so an auto-detected
// driver has to be a system tool, not an arbitrary file the project points at.
// A compiler somewhere else is still usable through the explicit
// `lsp.queryDriver` setting, which is the user's own decision.
bool is_trusted_driver_directory(const fs::path& directory) {
    static const char* kTrusted[] = {"/bin", "/usr/bin", "/usr/local/bin", "/usr/lib"};
    const std::string path = directory.string();
    for (const char* prefix : kTrusted) {
        const std::string prefix_path(prefix);
        if (path == prefix_path) return true;
        if (strings::starts_with(path, prefix_path + "/")) return true;
    }
    return false;
}

bool looks_like_include_flag(const std::string& argument) {
    return argument == "-I" || argument == "-isystem" || argument == "-iquote" ||
           argument == "-idirafter" || argument == "--include-directory";
}

bool is_include_flag_prefix(const std::string& argument, std::string_view* remainder) {
    for (const char* prefix : {"-isystem", "-iquote", "-idirafter", "-I"}) {
        const std::size_t length = std::string_view(prefix).size();
        if (argument.size() > length && argument.compare(0, length, prefix) == 0) {
            *remainder = std::string_view(argument.data() + length, argument.size() - length);
            return true;
        }
    }
    constexpr std::string_view kLong = "--include-directory=";
    if (argument.size() > kLong.size() && argument.compare(0, kLong.size(), kLong) == 0) {
        *remainder =
            std::string_view(argument.data() + kLong.size(), argument.size() - kLong.size());
        return true;
    }
    return false;
}

void append_unique(std::vector<std::string>& values, std::set<std::string>& seen,
                   const std::string& value, std::size_t max_values) {
    if (values.size() >= max_values) return;
    if (!seen.insert(value).second) return;
    values.push_back(value);
}

fs::path resolve_against(const fs::path& base, std::string_view raw) {
    const fs::path candidate(trim_copy(raw));
    if (candidate.is_absolute()) return candidate;
    return base / candidate;
}

}  // namespace

bool is_sensitive_path(const fs::path& path) {
    for (const auto& component : path) {
        const std::string name = lowercase(component.string());
        if (name.empty() || name == "/" || name == ".") continue;
        for (const char* sensitive : kSensitiveComponents) {
            if (name == sensitive) return true;
        }
    }
    return false;
}

bool is_valid_include_path(std::string_view value, std::string* reason) {
    if (value.empty() || value.size() > 1024) {
        if (reason != nullptr) *reason = "include path must be 1..1024 bytes";
        return false;
    }
    if (value.front() != '/') {
        if (reason != nullptr) *reason = "include path must be absolute";
        return false;
    }
    if (value == "/") {
        if (reason != nullptr) *reason = "include path must not be the filesystem root";
        return false;
    }
    if (!is_control_free(std::string(value))) {
        if (reason != nullptr) *reason = "include path contains control characters";
        return false;
    }
    if (!strings::is_valid_utf8(value)) {
        if (reason != nullptr) *reason = "include path is not valid UTF-8";
        return false;
    }
    return true;
}

bool is_valid_query_driver(std::string_view value, std::string* reason) {
    if (value.empty()) return true;
    if (!is_valid_include_path(value, reason)) return false;
    const fs::path path{std::string(value)};
    if (!is_compiler_name(path.filename().string())) {
        if (reason != nullptr) *reason = "query driver must be a compiler executable";
        return false;
    }
    if (!canonical_directory(path.parent_path()).has_value()) {
        if (reason != nullptr) *reason = "query driver directory does not exist";
        return false;
    }
    return true;
}

IncludePolicy classify_include_root(const fs::path& candidate, const fs::path& workspace,
                                    const fs::path& cache_dir) {
    const auto canonical = canonical_directory(candidate);
    if (!canonical.has_value()) return IncludePolicy::skip;
    if (is_sensitive_path(*canonical)) {
        // Never mountable, so never offered for approval either.
        logging::security_event("environment.sensitive_include_ignored",
                                Json{{"path", canonical->string()}});
        return IncludePolicy::skip;
    }
    if (!workspace.empty() && fsutil::is_within(workspace, *canonical)) {
        return IncludePolicy::skip;  // the workspace is already mounted read-only
    }
    if (!cache_dir.empty() && fsutil::is_within(cache_dir, *canonical)) {
        return IncludePolicy::skip;  // private cache, already writable
    }
    if (has_prefix(*canonical, "/usr") && !has_prefix(*canonical, "/usr/local")) {
        return IncludePolicy::skip;  // /usr is mounted as a whole
    }
    if (has_prefix(*canonical, "/usr/local") || has_prefix(*canonical, "/opt")) {
        return IncludePolicy::automatic;
    }
    const auto home = home_directory();
    if (home.has_value() && has_prefix(*canonical, *home)) {
        return *canonical == *home ? IncludePolicy::pending : IncludePolicy::automatic;
    }
    return IncludePolicy::pending;
}

bool is_mountable_include_root(const fs::path& candidate, bool configured,
                               const fs::path& workspace, const fs::path& cache_dir) {
    const auto canonical = canonical_directory(candidate);
    if (!canonical.has_value()) return false;
    if (is_sensitive_path(*canonical)) {
        logging::security_event("sandbox.include_root_denied",
                                Json{{"path", canonical->string()},
                                     {"reason", "sensitive directory"}});
        return false;
    }
    if (!workspace.empty() && fsutil::is_within(workspace, *canonical)) return false;
    if (!cache_dir.empty() && fsutil::is_within(cache_dir, *canonical)) return false;
    if (!configured) {
        if (has_prefix(*canonical, "/usr") && !has_prefix(*canonical, "/usr/local")) {
            return true;  // already mounted
        }
        if (has_prefix(*canonical, "/usr/local") || has_prefix(*canonical, "/opt")) {
            return true;
        }
        const auto home = home_directory();
        return home.has_value() && has_prefix(*canonical, *home) && *canonical != *home;
    }
    if (under_any(*canonical, kDeniedSystemRoots,
                  sizeof(kDeniedSystemRoots) / sizeof(kDeniedSystemRoots[0]))) {
        logging::security_event("sandbox.include_root_denied",
                                Json{{"path", canonical->string()},
                                     {"reason", "reserved system tree"}});
        return false;
    }
    return true;
}

std::vector<std::string> split_command_line(std::string_view command) {
    std::vector<std::string> tokens;
    std::string current;
    bool single_quote = false;
    bool double_quote = false;
    bool escaped = false;
    for (const char c : command) {
        if (escaped) {
            current.push_back(c);
            escaped = false;
            continue;
        }
        if (c == '\\' && !single_quote) {
            escaped = true;
            continue;
        }
        if (c == '\'' && !double_quote) {
            single_quote = !single_quote;
            continue;
        }
        if (c == '"' && !single_quote) {
            double_quote = !double_quote;
            continue;
        }
        if (std::isspace(static_cast<unsigned char>(c)) != 0 && !single_quote && !double_quote) {
            if (!current.empty()) {
                tokens.push_back(std::move(current));
                current.clear();
            }
            continue;
        }
        current.push_back(c);
    }
    if (!current.empty()) tokens.push_back(std::move(current));
    return tokens;
}

std::vector<CompileCommandEntry> load_compile_commands(const fs::path& file) {
    std::vector<CompileCommandEntry> entries;
    std::string error;
    const auto loaded = fsutil::try_read_json_file(file, kMaxDatabaseBytes, &error);
    if (!loaded.has_value() || !loaded->is_array()) {
        if (!error.empty()) {
            logging::warn("compile_commands.json ignored (" + file.string() + "): " + error);
        }
        return entries;
    }
    const fs::path base = file.parent_path();
    for (const auto& item : *loaded) {
        if (entries.size() >= kMaxEntriesPerDatabase) break;
        if (!item.is_object()) continue;
        if (!item.contains("directory") || !item["directory"].is_string()) continue;
        if (!item.contains("file") || !item["file"].is_string()) continue;

        std::vector<std::string> arguments;
        if (item.contains("arguments") && item["arguments"].is_array()) {
            for (const auto& argument : item["arguments"]) {
                if (!argument.is_string()) {
                    arguments.clear();
                    break;
                }
                arguments.push_back(argument.get<std::string>());
            }
        }
        if (arguments.empty()) {
            if (!item.contains("command") || !item["command"].is_string()) continue;
            arguments = split_command_line(item["command"].get<std::string>());
        }
        if (arguments.empty()) continue;

        const fs::path directory =
            fs::path(item["directory"].get<std::string>()).is_absolute()
                ? fs::path(item["directory"].get<std::string>())
                : base / item["directory"].get<std::string>();
        fs::path source(item["file"].get<std::string>());
        if (!source.is_absolute()) source = directory / source;

        CompileCommandEntry entry;
        entry.directory = directory.lexically_normal().string();
        entry.file = source.lexically_normal().string();
        entry.arguments = std::move(arguments);
        entries.push_back(std::move(entry));
    }
    return entries;
}

std::vector<fs::path> discover_compile_commands(const fs::path& root) {
    std::vector<fs::path> found;
    std::set<std::string> seen;
    std::size_t inspected = 0;

    auto add_if_present = [&](const fs::path& directory) {
        if (found.size() >= kMaxDiscoveredDatabases) return;
        if (inspected >= kMaxInspectedDirectories) return;
        ++inspected;
        std::error_code ec;
        const fs::path candidate = directory / "compile_commands.json";
        if (!fs::is_regular_file(candidate, ec)) return;
        if (!seen.insert(directory.string()).second) return;
        found.push_back(directory);
    };

    add_if_present(root);
    for (const char* relative : {"build", "out", ".build", "cmake-build-debug",
                                 "cmake-build-release", "cmake-build-relwithdebinfo",
                                 "build/Debug", "build/Release", "build/debug", "build/release"}) {
        add_if_present(root / relative);
    }

    // Multi-package builds put one database in each build/<package>
    // directory; unique CMake projects use build-<name>. Both are one level
    // below a known parent.
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(root, ec)) {
        if (found.size() >= kMaxDiscoveredDatabases || inspected >= kMaxInspectedDirectories) break;
        if (!entry.is_directory(ec)) continue;
        const std::string name = entry.path().filename().string();
        const bool multi_package_parent = name == "build" || name == "out" ||
                                      name == ".build";
        const bool cmake_variant = strings::starts_with(name, "cmake-build-") ||
                                   strings::starts_with(name, "build-");
        if (!multi_package_parent && !cmake_variant) continue;
        add_if_present(entry.path());
        for (const auto& child : fs::directory_iterator(entry.path(), ec)) {
            if (found.size() >= kMaxDiscoveredDatabases ||
                inspected >= kMaxInspectedDirectories) {
                break;
            }
            if (child.is_directory(ec)) add_if_present(child.path());
        }
    }
    return found;
}

std::vector<std::string> extract_include_roots(
    const std::vector<CompileCommandEntry>& entries) {
    std::vector<std::string> roots;
    std::set<std::string> seen;
    for (const auto& entry : entries) {
        const fs::path base(entry.directory);
        for (std::size_t index = 0; index < entry.arguments.size(); ++index) {
            const std::string& argument = entry.arguments[index];
            std::string raw;
            if (looks_like_include_flag(argument)) {
                if (index + 1 >= entry.arguments.size()) continue;
                raw = entry.arguments[++index];
            } else {
                std::string_view remainder;
                if (!is_include_flag_prefix(argument, &remainder)) continue;
                raw = std::string(remainder);
                if (raw.empty()) continue;
            }
            const auto canonical = canonical_directory(resolve_against(base, raw));
            if (!canonical.has_value()) continue;
            append_unique(roots, seen, canonical->string(), kMaxIncludeRoots);
        }
    }
    return roots;
}

std::vector<std::string> extract_query_drivers(
    const std::vector<CompileCommandEntry>& entries) {
    std::vector<std::string> drivers;
    std::set<std::string> seen;
    for (const auto& entry : entries) {
        if (entry.arguments.empty()) continue;
        const std::string token = entry.arguments.front();
        if (token.empty() || token.size() > 1024 || token.find('\0') != std::string::npos) {
            continue;
        }
        const fs::path raw(token);

        // `pattern` is what clangd will compare against: it resolves the driver
        // named in the compile command through PATH but does not follow
        // symlinks, so the pattern has to be that same textual path. Passing
        // the canonicalised target instead (x86_64-linux-gnu-g++-15 for
        // /usr/bin/c++) does not match and the driver is never queried, which
        // is what made every standard header disappear (BUG-018).
        fs::path pattern;
        if (raw.is_absolute()) {
            pattern = raw.lexically_normal();
        } else if (!raw.has_parent_path()) {
            // A compile database may name the compiler without a path ("c++",
            // "cc"), as a hand-written database does. Resolve it through the
            // core's fixed PATH. A relative path with a directory component is
            // project-controlled and is never resolved this way.
            const auto found = resolve_executable(token);
            if (!found.has_value()) continue;
            pattern = fs::path(*found).lexically_normal();
        } else {
            continue;
        }

        // Validation follows symlinks: what actually runs is the target, so the
        // trust decision is made on that, not on the name the project chose.
        std::error_code ec;
        const fs::path resolved = fs::weakly_canonical(pattern, ec);
        if (ec || !fs::is_regular_file(resolved, ec)) continue;
        if (!is_compiler_name(pattern.filename().string()) &&
            !is_compiler_name(resolved.filename().string())) {
            continue;
        }
        if (!is_trusted_driver_directory(resolved.parent_path())) {
            logging::warn("query driver from the compile database is outside the "
                          "system directories and was ignored: " +
                          resolved.string());
            continue;
        }
        if (::access(resolved.c_str(), X_OK) != 0) continue;
        append_unique(drivers, seen, pattern.string(), kMaxQueryDrivers);
    }
    return drivers;
}

Resolution resolve(const fs::path& workspace_root, const fs::path& output_dir,
                   const std::vector<std::string>& configured_include_paths,
                   const std::string& compile_commands_path) {
    Resolution resolution;

    // Candidate directories, in priority order. An explicit path wins, then
    // the workspace layouts.
    std::vector<fs::path> candidate_dirs;
    std::set<std::string> candidate_seen;
    auto add_candidate = [&](const fs::path& directory) {
        std::error_code ec;
        if (!fs::is_directory(directory, ec)) return;
        const fs::path canonical = fs::canonical(directory, ec);
        if (ec) return;
        if (!candidate_seen.insert(canonical.string()).second) return;
        candidate_dirs.push_back(canonical);
    };

    if (!compile_commands_path.empty()) {
        const fs::path configured(compile_commands_path);
        std::error_code ec;
        if (fs::is_regular_file(configured, ec)) {
            add_candidate(configured.parent_path());
        } else if (fs::is_directory(configured, ec)) {
            add_candidate(configured);
        } else {
            logging::warn("lsp.compileCommandsPath does not exist: " + compile_commands_path);
        }
    }
    for (const auto& directory : discover_compile_commands(workspace_root)) {
        add_candidate(directory);
    }

    struct LoadedDatabase {
        fs::path directory;
        std::size_t entries = 0;
    };
    std::vector<LoadedDatabase> loaded;
    std::vector<CompileCommandEntry> merged_entries;
    std::set<std::string> merged_keys;
    for (const auto& directory : candidate_dirs) {
        const fs::path file = directory / "compile_commands.json";
        std::error_code ec;
        if (!fs::is_regular_file(file, ec)) continue;
        const auto entries = load_compile_commands(file);
        if (entries.empty()) continue;
        loaded.push_back({directory, entries.size()});
        for (auto entry : entries) {
            const std::string key = entry.directory + '\n' + entry.file;
            if (!merged_keys.insert(key).second) continue;
            merged_entries.push_back(std::move(entry));
        }
    }
    resolution.entry_count = merged_entries.size();

    std::error_code path_ec;
    const fs::path root = fs::canonical(workspace_root, path_ec);
    const fs::path cache =
        output_dir.empty() ? fs::path() : fs::canonical(output_dir, path_ec);

    // clangd can only read files that the sandbox mounts. A database inside the
    // workspace or the private cache is passed through untouched; anything else
    // (a custom --build-base, for example) must be merged into the cache first.
    auto readable_in_sandbox = [&](const fs::path& directory) {
        if (!root.empty() && fsutil::is_within(root, directory)) return true;
        return !cache.empty() && fsutil::is_within(cache, directory);
    };

    if (loaded.size() == 1 && readable_in_sandbox(loaded.front().directory)) {
        resolution.compile_commands_dir = loaded.front().directory;
    } else if (!merged_entries.empty() && !output_dir.empty()) {
        Json database = Json::array();
        for (const auto& entry : merged_entries) {
            Json item{{"directory", entry.directory}, {"file", entry.file}};
            item["arguments"] = entry.arguments;
            database.push_back(std::move(item));
        }
        try {
            fsutil::ensure_private_directory(output_dir);
            fsutil::write_json_file_atomic(output_dir / "compile_commands.json", database);
            resolution.compile_commands_dir = output_dir;
        } catch (const std::exception& error) {
            logging::warn(std::string("cannot write merged compile_commands.json: ") +
                          error.what());
        }
    }
    if (resolution.compile_commands_dir.empty() && !loaded.empty()) {
        const auto largest = std::max_element(
            loaded.begin(), loaded.end(),
            [](const LoadedDatabase& left, const LoadedDatabase& right) {
                return left.entries < right.entries;
            });
        if (readable_in_sandbox(largest->directory)) {
            resolution.compile_commands_dir = largest->directory;
            logging::warn("using the original compile database at " +
                          largest->directory.string());
        }
    }
    if (resolution.compile_commands_dir.empty()) {
        for (const auto& candidate : candidate_dirs) {
            if (!readable_in_sandbox(candidate)) continue;
            // Every candidate failed to parse here (for example it exceeds our
            // limit). clangd has its own parser; point it at a mounted
            // candidate instead of silently running with no database at all.
            resolution.compile_commands_dir = candidate;
            logging::warn("compile database could not be parsed; deferring to clangd: " +
                          candidate.string());
            break;
        }
    }

    std::set<std::string> configured_seen;
    for (const auto& raw : configured_include_paths) {
        const auto canonical = canonical_directory(raw);
        if (!canonical.has_value()) {
            logging::warn("configured include path does not exist: " + raw);
            continue;
        }
        if (!is_mountable_include_root(*canonical, true, root, cache)) {
            logging::warn("configured include path is refused: " + raw);
            continue;
        }
        append_unique(resolution.configured_include_roots, configured_seen,
                      canonical->string(), kMaxIncludeRoots);
    }

    std::set<std::string> flag_seen;
    std::set<std::string> automatic_seen;
    for (const auto& raw : extract_include_roots(merged_entries)) {
        if (configured_seen.count(raw) != 0) continue;
        switch (classify_include_root(raw, root, cache)) {
            case IncludePolicy::automatic:
                append_unique(resolution.automatic_include_roots, automatic_seen, raw,
                              kMaxIncludeRoots);
                break;
            case IncludePolicy::pending:
                append_unique(resolution.pending_include_roots, automatic_seen, raw,
                              kMaxIncludeRoots);
                break;
            case IncludePolicy::skip:
                break;
        }
    }

    resolution.query_drivers = extract_query_drivers(merged_entries);
    return resolution;
}

}  // namespace anvil::environment
