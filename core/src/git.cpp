#include "anvil/git.hpp"

#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <filesystem>
#include <set>
#include <thread>
#include <utility>


#include "anvil/error.hpp"
#include "anvil/git_branch.hpp"
#include "anvil/security/secrets.hpp"
#include "anvil/util/fs_util.hpp"
#include "anvil/util/log.hpp"
#include "anvil/util/process.hpp"
#include "anvil/util/strings.hpp"

namespace anvil {
namespace fs = std::filesystem;
namespace {

constexpr std::size_t kMaxGitOutputBytes = 4U * 1024U * 1024U;
constexpr std::size_t kMaxGitErrorBytes = 64U * 1024U;
constexpr std::size_t kMaxPatchBytes = 2U * 1024U * 1024U;
constexpr std::size_t kMaxDiffBytes = 512U * 1024U;
constexpr auto kGitTimeout = std::chrono::seconds(20);
// Network operations are explicit and foreground; the timeout is generous but
// finite so a hung remote cannot wedge a core worker thread forever.
constexpr auto kNetworkTimeout = std::chrono::seconds(180);
constexpr std::size_t kMaxBlameLines = 20000;

struct GitResult {
    int exit_code = -1;
    bool timed_out = false;
    std::string output;
    std::string error;
};

std::string read_bounded(int fd, std::size_t limit) {
    std::string result;
    std::array<char, 8192> buffer{};
    while (result.size() < limit) {
        const ssize_t count = ::read(fd, buffer.data(), buffer.size());
        if (count < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (count == 0) break;
        result.append(buffer.data(), static_cast<std::size_t>(count));
    }
    return result;
}

std::string git_executable() {
    const auto resolved = resolve_executable("git");
    if (!resolved.has_value()) {
        throw ApiError(ErrorCode::Unsupported,
                       "git is not installed; install it to use source control");
    }
    return *resolved;
}

// A session bus address is only ever accepted in its private unix form. The
// address is what libsecret needs to find the Secret Service; anything else
// (tcp:, nonce-tcp:, an abstract name from a different namespace) could point
// the credential helper at a bus Anvil did not mean to trust.
bool is_private_bus_address(const char* address) {
    constexpr const char* kUnixPath = "unix:path=/";
    if (std::strncmp(address, kUnixPath, std::strlen(kUnixPath)) != 0) return false;
    for (const char* cursor = address; *cursor != '\0'; ++cursor) {
        const unsigned char code = static_cast<unsigned char>(*cursor);
        if (code < 0x20 || code == 0x7f || *cursor == '\n' || *cursor == '\r') {
            return false;
        }
    }
    return true;
}

// A private, explicit environment. No inherited variables reach Git, so an
// Anvil session cannot leak tokens through it. HOME is kept because Git needs
// the user's identity for commits; repository configuration is read from the
// workspace only.
std::vector<std::string> git_environment(bool network) {
    std::vector<std::string> env{
        "PATH=/usr/local/bin:/usr/bin:/bin",
        "LANG=C.UTF-8",
        "LC_ALL=C",
        "GIT_TERMINAL_PROMPT=0",
        "GIT_ASKPASS=/bin/true",
        "GIT_OPTIONAL_LOCKS=0",
        "GIT_CONFIG_NOSYSTEM=1",
        "GIT_PAGER=cat",
        // A merge, revert or rebase continue must never open an editor: there
        // is no terminal attached and the process would hang until timeout.
        "GIT_EDITOR=/bin/true",
        "GIT_SEQUENCE_EDITOR=/bin/true",
        "GIT_MERGE_AUTOEDIT=no",
        "GIT_SSH_COMMAND=ssh",
    };
    if (const char* home = std::getenv("HOME"); home != nullptr && *home == '/') {
        env.push_back(std::string("HOME=") + home);
    }
    if (network) {
        // The SSH agent socket is a path, not a secret. Without it an SSH push
        // cannot authenticate at all; Anvil never reads key material itself.
        if (const char* agent = std::getenv("SSH_AUTH_SOCK");
            agent != nullptr && *agent == '/') {
            env.push_back(std::string("SSH_AUTH_SOCK=") + agent);
        }
        if (const char* runtime = std::getenv("XDG_RUNTIME_DIR");
            runtime != nullptr && *runtime == '/') {
            env.push_back(std::string("XDG_RUNTIME_DIR=") + runtime);
        }
        // The credential helper is spawned by *Git*, a child of this process,
        // so it inherits this environment and nothing else. Without the session
        // bus address libsecret cannot reach org.freedesktop.secrets at all:
        // the helper would exit 1 and the push would fail with "could not read
        // Username". The value is a socket address, not a secret, and only the
        // private unix transport is accepted so this cannot become a way to
        // redirect credentials to another machine's bus.
        if (const char* bus = std::getenv("DBUS_SESSION_BUS_ADDRESS");
            bus != nullptr && is_private_bus_address(bus)) {
            env.push_back(std::string("DBUS_SESSION_BUS_ADDRESS=") + bus);
        }
    }
    return env;
}

using GitSettings = std::vector<std::pair<std::string, std::string>>;

// Hardening shared by every spawn: no hooks, no fsmonitor, no external diff, no
// pager, no commit signing. They come before the subcommand, so they win over
// repository configuration.
const std::vector<std::pair<std::string, std::string>>& hardening_settings() {
    static const std::vector<std::pair<std::string, std::string>> settings{
        {"core.hooksPath", "/dev/null"},
        {"core.fsmonitor", "false"},
        {"diff.external", ""},
        {"core.pager", "cat"},
        {"commit.gpgsign", "false"},
        {"advice.detachedHead", "false"},
        {"color.ui", "false"},
    };
    return settings;
}

void append_settings(std::vector<std::string>* argv, const GitSettings& settings) {
    for (const auto& [key, value] : settings) {
        argv->push_back("-c");
        argv->push_back(key + "=" + value);
    }
}

GitResult collect(ChildProcess& child, const std::string& root, const std::string& label,
                  std::chrono::seconds timeout, bool network) {
    GitResult result;
    std::string stderr_text;
    std::thread stderr_reader([&] {
        stderr_text = read_bounded(child.stderr_fd(), kMaxGitErrorBytes);
    });
    const std::string stdout_text = read_bounded(child.stdout_fd(), kMaxGitOutputBytes);

    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (std::chrono::steady_clock::now() < deadline) {
        const auto status = child.try_wait();
        if (status.has_value()) {
            result.exit_code = WIFEXITED(*status) ? WEXITSTATUS(*status) : -1;
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    if (result.exit_code < 0) {
        const auto status = child.try_wait();
        if (status.has_value()) {
            result.exit_code = WIFEXITED(*status) ? WEXITSTATUS(*status) : -1;
        } else {
            result.timed_out = true;
            child.terminate();
            child.wait();
        }
    }
    stderr_reader.join();
    child.close_output();

    result.output = stdout_text;
    result.error = strings::trim(stderr_text);
    logging::security_event("git.spawn", Json{{"args", label},
                                              {"network", network},
                                              {"exitCode", result.exit_code},
                                              {"timedOut", result.timed_out},
                                              {"workspace", root}});
    return result;
}

GitResult run_git_at(const std::string& root, const std::vector<std::string>& arguments,
                     const GitSettings& extra_settings, const std::string& stdin_text,
                     bool network, std::chrono::seconds timeout) {
    std::vector<std::string> argv{git_executable(), "--no-optional-locks"};
    append_settings(&argv, hardening_settings());
    append_settings(&argv, extra_settings);
    argv.insert(argv.end(), arguments.begin(), arguments.end());

    SpawnRequest request;
    request.argv = argv;
    request.env = git_environment(network);
    request.cwd = root;
    request.new_session = true;
    request.stdin_pipe = true;
    request.capture_stdout = true;
    request.capture_stderr = true;

    std::string error;
    auto child = ChildProcess::spawn(request, &error);
    if (!child.has_value()) {
        throw ApiError(ErrorCode::InternalError, "Cannot start git: " + error);
    }
    if (!stdin_text.empty() && !child->write_stdin(stdin_text)) {
        child->close_stdin();
        child->terminate();
        child->wait();
        throw ApiError(ErrorCode::InternalError, "git rejected the input stream");
    }
    child->close_stdin();
    return collect(*child, root, arguments.empty() ? "" : arguments.front(), timeout,
                   network);
}

GitResult run_git(const Workspace& workspace, const std::vector<std::string>& arguments,
                  const GitSettings& extra_settings = {},
                  std::chrono::seconds timeout = kGitTimeout) {
    if (!workspace.is_open()) {
        throw ApiError(ErrorCode::WorkspaceNotOpen, "No workspace is open");
    }
    const std::string root = workspace.root_string();
    std::error_code ec;
    if (!fs::exists(fs::path(root) / ".git", ec)) {
        throw ApiError(ErrorCode::Unsupported,
                       "This workspace is not a Git repository");
    }
    return run_git_at(root, arguments, extra_settings, std::string(), false, timeout);
}

// Repository attributes can attach clean/smudge/process filters to files.
// Those are commands from repository configuration, so staging would execute
// project-controlled code. Enumerate configured drivers and replace them with
// a pass-through so `git add` cannot start them.
GitSettings filter_overrides(const Workspace& workspace, bool* has_process_filter) {
    GitSettings overrides;
    if (has_process_filter != nullptr) *has_process_filter = false;
    const GitResult listed = run_git(workspace, {"config", "--list"});
    if (listed.exit_code != 0) return overrides;

    std::set<std::string> drivers;
    std::size_t start = 0;
    while (start < listed.output.size()) {
        const std::size_t end = listed.output.find('\n', start);
        const std::string line = listed.output.substr(
            start, end == std::string::npos ? std::string::npos : end - start);
        start = end == std::string::npos ? listed.output.size() : end + 1;
        const std::size_t equals = line.find('=');
        if (equals == std::string::npos) continue;
        const std::string key = strings::trim(line.substr(0, equals));
        if (!strings::starts_with(key, "filter.")) continue;
        const std::size_t last_dot = key.rfind('.');
        if (last_dot == std::string::npos || last_dot <= 7) continue;
        const std::string suffix = key.substr(last_dot + 1);
        if (suffix != "clean" && suffix != "smudge" && suffix != "process") continue;
        const std::string driver = key.substr(7, last_dot - 7);
        if (driver.empty() || driver.size() > 128) continue;
        if (driver.find('\0') != std::string::npos ||
            driver.find('\n') != std::string::npos) {
            continue;
        }
        if (suffix == "process" && !strings::trim(line.substr(equals + 1)).empty()) {
            if (has_process_filter != nullptr) *has_process_filter = true;
        }
        drivers.insert(driver);
    }
    for (const auto& driver : drivers) {
        overrides.emplace_back("filter." + driver + ".clean", "cat");
        overrides.emplace_back("filter." + driver + ".smudge", "cat");
        overrides.emplace_back("filter." + driver + ".required", "false");
    }
    return overrides;
}

void require_success(const GitResult& result, const char* action) {
    if (result.timed_out) {
        throw ApiError(ErrorCode::InternalError, std::string("git ") + action + " timed out");
    }
    if (result.exit_code != 0) {
        std::string detail = result.error.empty() ? result.output : result.error;
        if (detail.size() > 4096) detail.resize(4096);
        throw ApiError(ErrorCode::InternalError,
                       std::string("git ") + action + " failed: " + detail);
    }
}

std::vector<std::string> nul_records(const std::string& output) {
    std::vector<std::string> records;
    std::size_t start = 0;
    while (start < output.size()) {
        const std::size_t end = output.find('\0', start);
        if (end == std::string::npos) {
            records.push_back(output.substr(start));
            break;
        }
        records.push_back(output.substr(start, end - start));
        start = end + 1;
    }
    return records;
}

std::vector<std::string> split_nul(const std::string& value) {
    std::vector<std::string> parts;
    std::size_t start = 0;
    while (start <= value.size()) {
        const std::size_t end = value.find('\0', start);
        if (end == std::string::npos) {
            parts.push_back(value.substr(start));
            break;
        }
        parts.push_back(value.substr(start, end - start));
        start = end + 1;
    }
    return parts;
}

int parse_int(const std::string& text, int fallback = 0) {
    try {
        return std::stoi(text);
    } catch (const std::exception&) {
        return fallback;
    }
}

std::string fingerprint(const std::string& text) {
    char buffer[17];
    std::snprintf(buffer, sizeof(buffer), "%016llx",
                  static_cast<unsigned long long>(strings::fnv1a64(text)));
    return std::string(buffer);
}

// ---------------------------------------------------------------------------
// Patch parsing and partial staging
// ---------------------------------------------------------------------------

struct RawLine {
    char kind = ' ';  // ' ', '+', '-' or '\\' (no-newline marker)
    std::string text;
    int id = 0;
};

struct RawHunk {
    int old_start = 0;
    int old_count = 0;
    int new_start = 0;
    int new_count = 0;
    std::string section;
    std::vector<RawLine> lines;
};

struct RawPatch {
    std::string preamble;
    std::vector<RawHunk> hunks;
    bool binary = false;
};

bool parse_range(const std::string& text, int* start, int* count) {
    const std::size_t comma = text.find(',');
    *start = parse_int(text.substr(0, comma));
    *count = comma == std::string::npos ? 1 : parse_int(text.substr(comma + 1));
    return *start >= 0 && *count >= 0;
}

bool parse_hunk_header(const std::string& line, RawHunk* hunk) {
    // @@ -a[,b] +c[,d] @@ section
    if (!strings::starts_with(line, "@@ -")) return false;
    const std::size_t plus = line.find(" +");
    if (plus == std::string::npos) return false;
    const std::size_t close = line.find(" @@", plus);
    if (close == std::string::npos) return false;
    const std::string old_part = line.substr(4, plus - 4);
    const std::string new_part = line.substr(plus + 2, close - (plus + 2));
    if (!parse_range(old_part, &hunk->old_start, &hunk->old_count)) return false;
    if (!parse_range(new_part, &hunk->new_start, &hunk->new_count)) return false;
    const std::size_t section = line.find("@@", close + 2);
    hunk->section = section == std::string::npos
                        ? std::string()
                        : strings::trim(line.substr(section + 2));
    return true;
}

RawPatch parse_patch(const std::string& text) {
    RawPatch patch;
    std::size_t start = 0;
    RawHunk* current = nullptr;
    int next_id = 1;
    bool in_hunk = false;
    while (start <= text.size()) {
        const std::size_t end = text.find('\n', start);
        if (end == std::string::npos && start >= text.size()) break;
        const std::string line =
            text.substr(start, end == std::string::npos ? std::string::npos : end - start);
        start = end == std::string::npos ? text.size() + 1 : end + 1;

        if (strings::starts_with(line, "@@ ")) {
            RawHunk hunk;
            if (!parse_hunk_header(line, &hunk)) continue;
            patch.hunks.push_back(std::move(hunk));
            current = &patch.hunks.back();
            in_hunk = true;
            continue;
        }
        if (!in_hunk) {
            if (line.find("Binary files") != std::string::npos ||
                line.find("GIT binary patch") != std::string::npos) {
                patch.binary = true;
            }
            patch.preamble += line;
            patch.preamble += '\n';
            continue;
        }
        if (current == nullptr) continue;
        if (line.empty()) continue;
        if (line[0] == '\\') {
            if (!current->lines.empty()) {
                RawLine marker;
                marker.kind = '\\';
                marker.text = line;
                marker.id = next_id++;
                current->lines.push_back(std::move(marker));
            }
            continue;
        }
        if (line[0] == ' ' || line[0] == '+' || line[0] == '-') {
            RawLine raw;
            raw.kind = line[0];
            raw.text = line.substr(1);
            raw.id = next_id++;
            current->lines.push_back(std::move(raw));
        }
    }
    return patch;
}

std::string hunk_header(const RawHunk& hunk, int old_start, int old_count, int new_start,
                        int new_count) {
    std::string header = "@@ -" + std::to_string(old_start) + "," +
                         std::to_string(old_count) + " +" + std::to_string(new_start) +
                         "," + std::to_string(new_count) + " @@";
    if (!hunk.section.empty()) header += " " + hunk.section;
    return header;
}

// Builds a patch that applies only the selected lines. In reverse mode
// (unstaging) an unselected '+' line becomes context and an unselected '-'
// line disappears, because the index already contains the former and no longer
// contains the latter.
std::string build_selected_patch(const RawPatch& patch, const std::set<int>& selected,
                                 bool reverse) {
    std::string out;
    if (!patch.hunks.empty()) out = patch.preamble;
    int new_delta = 0;
    for (const auto& hunk : patch.hunks) {
        bool any_selected = false;
        for (const auto& line : hunk.lines) {
            if (selected.count(line.id) != 0) {
                any_selected = true;
                break;
            }
        }
        if (!any_selected) continue;

        std::vector<std::string> body;
        int old_count = 0;
        int new_count = 0;
        for (const auto& line : hunk.lines) {
            const bool chosen = selected.count(line.id) != 0;
            char kind = line.kind;
            if (kind == '\\') {
                if (!body.empty()) body.push_back(line.text);
                continue;
            }
            if (reverse) {
                if (kind == '+' && !chosen) {
                    kind = ' ';
                } else if (kind == '+' && chosen) {
                    kind = '-';
                } else if (kind == '-' && !chosen) {
                    continue;
                } else if (kind == '-' && chosen) {
                    kind = '+';
                }
            } else {
                if (kind == '+' && !chosen) continue;
                if (kind == '-' && !chosen) kind = ' ';
            }
            body.push_back(std::string(1, kind) + line.text);
            if (kind != '+') ++old_count;
            if (kind != '-') ++new_count;
        }
        if (body.empty()) continue;

        const int old_start = reverse ? hunk.new_start : hunk.old_start;
        const int new_start = old_start + new_delta;
        out += hunk_header(hunk, old_start, old_count, new_start, new_count);
        out += '\n';
        for (const auto& line : body) {
            out += line;
            out += '\n';
        }
        new_delta += new_count - old_count;
    }
    return out;
}

void apply_patch_to_index(const Workspace& workspace, const std::string& patch) {
    if (patch.empty()) {
        throw ApiError(ErrorCode::InvalidParams, "No changes selected");
    }
    if (patch.size() > kMaxPatchBytes) {
        throw ApiError(ErrorCode::PayloadTooLarge, "Selected patch is too large");
    }
    const GitResult result =
        run_git_at(workspace.root_string(),
                   {"apply", "--cached", "--whitespace=nowarn", "--recount", "-"},
                   {}, patch, false, kGitTimeout);
    require_success(result, "apply");
}

// ---------------------------------------------------------------------------
// Network helper
// ---------------------------------------------------------------------------

// In libsecret and prompt modes Anvil installs its own credential helper. The
// empty value first clears any helper from the user's configuration, so the
// two cannot both answer; Anvil's helper then reads and writes the keyring.
GitSettings credential_settings(const std::string& helper) {
    GitSettings settings;
    if (!helper.empty()) {
        settings.emplace_back("credential.helper", "");
        settings.emplace_back("credential.helper", helper);
        settings.emplace_back("credential.useHttpPath", "false");
    }
    return settings;
}

std::string summarize(const GitResult& result) {
    std::string text = strings::trim(result.output);
    if (text.empty()) text = strings::trim(result.error);
    if (text.size() > 8192) text.resize(8192);
    return text;
}

std::string failure_text(const GitResult& result) {
    std::string detail = result.error.empty() ? result.output : result.error;
    if (detail.size() > 4096) detail.resize(4096);
    return detail;
}

std::vector<std::string> conflicted_paths(const Workspace& workspace) {
    const GitResult result =
        run_git(workspace, {"diff", "--name-only", "--diff-filter=U", "-z"});
    std::vector<std::string> paths;
    if (result.exit_code != 0) return paths;
    std::size_t start = 0;
    while (start < result.output.size()) {
        const std::size_t end = result.output.find('\0', start);
        const std::string path = result.output.substr(
            start, end == std::string::npos ? std::string::npos : end - start);
        start = end == std::string::npos ? result.output.size() : end + 1;
        if (!path.empty()) paths.push_back(path);
        if (paths.size() >= 5000) break;
    }
    return paths;
}

GitNetworkResult run_network(const Workspace& workspace,
                             const std::vector<std::string>& arguments,
                             const std::string& credential_helper, const char* action) {
    const GitResult result =
        run_git_at(workspace.root_string(), arguments, credential_settings(credential_helper),
                   std::string(), true, kNetworkTimeout);
    if (result.timed_out) {
        throw ApiError(ErrorCode::InternalError, std::string("git ") + action + " timed out");
    }
    if (result.exit_code != 0) {
        throw ApiError(ErrorCode::InternalError,
                       std::string("git ") + action + " failed: " + failure_text(result));
    }
    GitNetworkResult outcome;
    outcome.output = summarize(result);
    outcome.message = outcome.output;
    return outcome;
}

}  // namespace

// ---------------------------------------------------------------------------
// Validation
// ---------------------------------------------------------------------------

void validate_git_path(const std::string& path) {
    if (path.empty() || path.size() > 1024 || path.front() == '/' ||
        path.find('\\') != std::string::npos ||
        path.find('\0') != std::string::npos) {
        throw ApiError(ErrorCode::InvalidParams, "Invalid Git path");
    }
    for (const auto& part : strings::split(path, '/')) {
        if (part.empty() || part == "." || part == "..") {
            throw ApiError(ErrorCode::InvalidParams, "Invalid Git path");
        }
    }
}

void validate_git_branch_name(const std::string& name) {
    if (name.empty() || name.size() > 255) {
        throw ApiError(ErrorCode::InvalidParams, "Invalid branch name");
    }
    if (name.front() == '-' || name.front() == '/' || name.front() == '.' ||
        name.back() == '/' || name.back() == '.') {
        throw ApiError(ErrorCode::InvalidParams, "Invalid branch name");
    }
    if (name.find("..") != std::string::npos || name.find("//") != std::string::npos ||
        name.find("@{") != std::string::npos || strings::ends_with(name, ".lock")) {
        throw ApiError(ErrorCode::InvalidParams, "Invalid branch name");
    }
    for (const char character : name) {
        const unsigned char code = static_cast<unsigned char>(character);
        if (code < 0x20 || code == 0x7f || character == ' ' || character == '~' ||
            character == '^' || character == ':' || character == '?' ||
            character == '*' || character == '[' || character == '\\') {
            throw ApiError(ErrorCode::InvalidParams, "Invalid branch name");
        }
    }
}

void validate_git_remote_name(const std::string& name) {
    if (name.empty() || name.size() > 64) {
        throw ApiError(ErrorCode::InvalidParams, "Invalid remote name");
    }
    for (const char character : name) {
        const bool ok = (character >= 'a' && character <= 'z') ||
                        (character >= 'A' && character <= 'Z') ||
                        (character >= '0' && character <= '9') || character == '.' ||
                        character == '_' || character == '-';
        if (!ok) throw ApiError(ErrorCode::InvalidParams, "Invalid remote name");
    }
    if (name.front() == '-' || name.front() == '.') {
        throw ApiError(ErrorCode::InvalidParams, "Invalid remote name");
    }
}

std::string validate_git_url(const std::string& url) {
    if (url.empty() || url.size() > 4096) {
        throw ApiError(ErrorCode::InvalidParams, "Invalid remote URL");
    }
    for (const char character : url) {
        const unsigned char code = static_cast<unsigned char>(character);
        if (code < 0x20 || code == 0x7f) {
            throw ApiError(ErrorCode::InvalidParams, "Invalid remote URL");
        }
    }
    const bool https = strings::starts_with(url, "https://");
    const bool ssh = strings::starts_with(url, "ssh://");
    const bool file = strings::starts_with(url, "file://");
    // scp-like syntax (user@host:path) is SSH and is accepted as such.
    const bool scp_like = !https && !ssh && !file &&
                          url.find("://") == std::string::npos &&
                          url.find('@') != std::string::npos &&
                          url.find(':') != std::string::npos;
    if (!https && !ssh && !file && !scp_like) {
        throw ApiError(ErrorCode::PermissionDenied,
                       "Only https://, ssh:// and scp-style remotes are allowed");
    }
    if (https || ssh) {
        const std::size_t scheme = url.find("://") + 3;
        const std::size_t authority_end = url.find('/', scheme);
        const std::string authority =
            url.substr(scheme, authority_end == std::string::npos
                                    ? std::string::npos
                                    : authority_end - scheme);
        const std::size_t at = authority.find('@');
        if (at != std::string::npos) {
            // ssh://git@host is the normal way to name the SSH user, but a
            // userinfo with a colon is a password and is never accepted.
            if (https || authority.substr(0, at).find(':') != std::string::npos) {
                throw ApiError(ErrorCode::PermissionDenied,
                               "Remote URLs must not embed credentials; configure a "
                               "credential helper instead");
            }
        }
        if (authority.empty()) {
            throw ApiError(ErrorCode::InvalidParams, "Remote URL has no host");
        }
    }
    if (file && url.substr(7).find('@') != std::string::npos) {
        throw ApiError(ErrorCode::PermissionDenied,
                       "Remote URLs must not embed credentials");
    }
    return url;
}

std::string validate_git_refspec(const std::string& refspec) {
    if (refspec.empty() || refspec.size() > 256) {
        throw ApiError(ErrorCode::InvalidParams, "Invalid refspec");
    }
    std::string value = refspec;
    if (value.front() == '+') value.erase(0, 1);
    if (value.empty()) throw ApiError(ErrorCode::InvalidParams, "Invalid refspec");
    if (value.front() == '-' || value.front() == '/' || value.back() == '/' ||
        value.find("..") != std::string::npos || strings::ends_with(value, ".lock")) {
        throw ApiError(ErrorCode::InvalidParams, "Invalid refspec");
    }
    for (const char character : value) {
        const unsigned char code = static_cast<unsigned char>(character);
        const bool alnum = (code >= 0x21 && code < 0x7f);
        if (!alnum) {
            throw ApiError(ErrorCode::InvalidParams, "Invalid refspec");
        }
        if (character == '\\' || character == ' ' || character == '~' ||
            character == '^' || character == '?' || character == '[' ||
            character == ']') {
            throw ApiError(ErrorCode::InvalidParams, "Invalid refspec");
        }
    }
    return refspec;
}

// ---------------------------------------------------------------------------
// Status
// ---------------------------------------------------------------------------

GitStatus read_git_status(const Workspace& workspace) {
    GitStatus status;
    status.operation = "none";
    const Json branch_info = read_git_branch(workspace);
    if (!branch_info.value("repository", false)) {
        status.reason = "not a Git repository";
        return status;
    }
    status.repository = true;
    status.branch = branch_info.value("branch", "");
    status.detached = branch_info.value("detached", false);

    const GitResult result = run_git(
        workspace,
        {"status", "--porcelain=v1", "-z", "--untracked-files=all",
         "--ignore-submodules=none"});
    require_success(result, "status");

    const auto records = nul_records(result.output);
    for (std::size_t index = 0; index < records.size(); ++index) {
        const std::string& record = records[index];
        if (record.size() < 4) continue;
        GitChange change;
        change.index_status = record[0];
        change.worktree_status = record[1];
        change.path = record.substr(3);
        if (change.index_status == 'R' || change.index_status == 'C' ||
            change.worktree_status == 'R' || change.worktree_status == 'C') {
            if (index + 1 < records.size()) {
                change.original_path = records[++index];
            }
        }
        if (status.changes.size() < 5000) status.changes.push_back(std::move(change));
    }

    const GitResult head = run_git(workspace, {"rev-parse", "--verify", "--quiet", "HEAD"});
    status.unborn = head.exit_code != 0;

    // An interrupted merge, rebase or cherry-pick changes what the next action
    // means, so the panel must know about it.
    const fs::path git_dir = fs::path(workspace.root_string()) / ".git";
    std::error_code ec;
    if (fs::exists(git_dir / "rebase-merge", ec) ||
        fs::exists(git_dir / "rebase-apply", ec)) {
        status.operation = "rebase";
    } else if (fs::exists(git_dir / "MERGE_HEAD", ec)) {
        status.operation = "merge";
    } else if (fs::exists(git_dir / "CHERRY_PICK_HEAD", ec)) {
        status.operation = "cherry-pick";
    } else if (fs::exists(git_dir / "REVERT_HEAD", ec)) {
        status.operation = "revert";
    }

    if (!status.unborn) {
        const GitResult counts = run_git(
            workspace, {"rev-list", "--count", "--left-right", "@{upstream}...HEAD"});
        if (counts.exit_code == 0) {
            const auto parts = strings::split(strings::trim(counts.output), '\t');
            if (parts.size() == 2) {
                status.behind = parse_int(parts[0]);
                status.ahead = parse_int(parts[1]);
            }
        }
    }
    return status;
}

Json git_status_json(const GitStatus& status) {
    Json changes = Json::array();
    for (const auto& change : status.changes) {
        changes.push_back(Json{{"path", change.path},
                               {"originalPath", change.original_path},
                               {"index", std::string(1, change.index_status)},
                               {"worktree", std::string(1, change.worktree_status)}});
    }
    return Json{{"repository", status.repository},
                {"branch", status.branch},
                {"detached", status.detached},
                {"unborn", status.unborn},
                {"ahead", status.ahead},
                {"behind", status.behind},
                {"operation", status.operation},
                {"changes", std::move(changes)},
                {"reason", status.reason}};
}

// ---------------------------------------------------------------------------
// Diffs
// ---------------------------------------------------------------------------

std::string read_git_diff(const Workspace& workspace, const std::string& path, bool staged) {
    validate_git_path(path);
    std::vector<std::string> arguments{"diff", "--no-ext-diff", "--no-textconv", "--no-color",
                                       "--unified=3"};
    if (staged) arguments.push_back("--cached");
    arguments.push_back("--");
    arguments.push_back(path);
    const GitResult result = run_git(workspace, arguments);
    if (result.exit_code != 0) {
        require_success(result, "diff");
    }
    std::string text = result.output;
    if (text.empty() && !staged) {
        // An untracked file has no index entry, so `git diff` prints nothing.
        // Render it against /dev/null, exactly as `git add -N` would.
        std::error_code ec;
        if (fs::exists(workspace.resolve(path), ec)) {
            const GitResult untracked =
                run_git(workspace, {"diff", "--no-index", "--no-ext-diff", "--no-color",
                                    "--unified=3", "--", "/dev/null", path});
            // diff --no-index exits 1 when the files differ, which is the
            // normal case here and not a failure.
            text = untracked.output;
        }
    }
    if (text.size() > kMaxDiffBytes) {
        std::string truncated = text.substr(0, kMaxDiffBytes);
        truncated += "\n… diff truncated by Anvil …\n";
        return truncated;
    }
    return text;
}

GitFileDiff read_git_file_diff(const Workspace& workspace, const std::string& path,
                               bool staged) {
    validate_git_path(path);
    GitFileDiff diff;
    diff.path = path;
    diff.staged = staged;

    const std::string raw = read_git_diff(workspace, path, staged);
    const RawPatch patch = parse_patch(raw);
    diff.hash = fingerprint(raw);
    diff.binary = patch.binary;
    for (const auto& hunk : patch.hunks) {
        GitDiffHunk converted;
        converted.old_start = hunk.old_start;
        converted.old_count = hunk.old_count;
        converted.new_start = hunk.new_start;
        converted.new_count = hunk.new_count;
        converted.header = hunk_header(hunk, hunk.old_start, hunk.old_count, hunk.new_start,
                                       hunk.new_count);
        int old_line = hunk.old_start;
        int new_line = hunk.new_start;
        for (const auto& line : hunk.lines) {
            if (line.kind == '\\') continue;
            GitDiffLine converted_line;
            converted_line.kind = line.kind;
            converted_line.text = line.text;
            converted_line.id = line.id;
            if (line.kind != '+') converted_line.old_line = old_line++;
            if (line.kind != '-') converted_line.new_line = new_line++;
            converted.lines.push_back(std::move(converted_line));
        }
        diff.hunks.push_back(std::move(converted));
    }
    if (!staged) {
        const GitStatus status = read_git_status(workspace);
        for (const auto& change : status.changes) {
            if (change.path == path && change.index_status == '?' &&
                change.worktree_status == '?') {
                diff.untracked = true;
            }
        }
    }
    return diff;
}

Json git_file_diff_json(const GitFileDiff& diff) {
    Json hunks = Json::array();
    for (const auto& hunk : diff.hunks) {
        Json lines = Json::array();
        for (const auto& line : hunk.lines) {
            lines.push_back(Json{{"id", line.id},
                                 {"kind", std::string(1, line.kind)},
                                 {"text", line.text},
                                 {"oldLine", line.old_line},
                                 {"newLine", line.new_line}});
        }
        hunks.push_back(Json{{"oldStart", hunk.old_start},
                             {"oldCount", hunk.old_count},
                             {"newStart", hunk.new_start},
                             {"newCount", hunk.new_count},
                             {"header", hunk.header},
                             {"lines", std::move(lines)}});
    }
    return Json{{"path", diff.path},
                {"hash", diff.hash},
                {"binary", diff.binary},
                {"untracked", diff.untracked},
                {"staged", diff.staged},
                {"hunks", std::move(hunks)}};
}

GitFileContent read_git_file_content(const Workspace& workspace, const std::string& path,
                                     const std::string& side) {
    validate_git_path(path);
    GitFileContent content;
    if (side != "head" && side != "index") {
        throw ApiError(ErrorCode::InvalidParams, "side must be head or index");
    }
    // "HEAD:path" reads the committed blob, ":path" the index entry. Both are
    // read-only and bounded; a missing object is an added file, not an error.
    const std::string specifier = (side == "head" ? "HEAD:" : ":") + path;
    const GitResult result = run_git(workspace, {"show", specifier});
    if (result.exit_code != 0) return content;
    if (result.output.size() > kMaxDiffBytes * 4) {
        throw ApiError(ErrorCode::PayloadTooLarge, "The file is too large to diff");
    }
    content.exists = true;
    content.text = result.output;
    if (!strings::is_valid_utf8(content.text)) {
        content.text.clear();
        content.exists = false;
    }
    return content;
}

void git_apply_selection(const Workspace& workspace, const std::string& path,
                         const std::string& hash, bool staged,
                         const std::vector<int>& line_ids) {
    validate_git_path(path);
    if (line_ids.empty() || line_ids.size() > 20000) {
        throw ApiError(ErrorCode::InvalidParams, "Select between 1 and 20000 lines");
    }
    const std::string raw = read_git_diff(workspace, path, staged);
    if (fingerprint(raw) != hash) {
        throw ApiError(ErrorCode::Conflict,
                       "The diff changed since it was displayed; reload it and retry");
    }
    if (raw.empty()) {
        throw ApiError(ErrorCode::InvalidParams, "There is no diff to apply");
    }
    const RawPatch patch = parse_patch(raw);
    if (patch.binary) {
        throw ApiError(ErrorCode::Unsupported, "Binary files cannot be partially staged");
    }
    std::set<int> selected;
    for (const int id : line_ids) {
        if (id <= 0) throw ApiError(ErrorCode::InvalidParams, "Invalid line id");
        selected.insert(id);
    }
    // Staging adds selected worktree lines to the index; unstaging removes
    // selected index lines from it. Both are expressed as a forward patch
    // applied to the index, so the worktree is never touched.
    const std::string patch_text = build_selected_patch(patch, selected, staged);
    apply_patch_to_index(workspace, patch_text);
}

// ---------------------------------------------------------------------------
// Stage / unstage / commit / discard
// ---------------------------------------------------------------------------

void git_stage(const Workspace& workspace, const std::vector<std::string>& paths) {
    if (paths.empty() || paths.size() > 500) {
        throw ApiError(ErrorCode::InvalidParams, "Stage requires 1..500 paths");
    }
    std::vector<std::string> arguments{"add", "--"};
    for (const auto& path : paths) {
        validate_git_path(path);
        arguments.push_back(path);
    }
    bool has_process_filter = false;
    const GitSettings overrides = filter_overrides(workspace, &has_process_filter);
    if (has_process_filter) {
        throw ApiError(ErrorCode::PermissionDenied,
                       "This repository defines a process filter; staging is blocked "
                       "because it would execute repository-configured commands");
    }
    require_success(run_git(workspace, arguments, overrides), "add");
}

void git_unstage(const Workspace& workspace, const std::vector<std::string>& paths) {
    if (paths.empty() || paths.size() > 500) {
        throw ApiError(ErrorCode::InvalidParams, "Unstage requires 1..500 paths");
    }
    std::vector<std::string> arguments{"restore", "--staged", "--"};
    for (const auto& path : paths) {
        validate_git_path(path);
        arguments.push_back(path);
    }
    GitResult result = run_git(workspace, arguments);
    if (result.exit_code == 0) return;

    // `git restore` arrived in 2.23; Ubuntu 20.04 has 2.25 but Astra 1.7 ships
    // 2.20, so a plain `git reset` path is kept for those systems.
    std::vector<std::string> reset{"reset", "-q", "HEAD", "--"};
    for (const auto& path : paths) reset.push_back(path);
    result = run_git(workspace, reset);
    if (result.exit_code == 0) return;

    // Unborn branch: there is no HEAD to restore from, so drop the index entry.
    std::vector<std::string> fallback{"rm", "--cached", "--ignore-unmatch", "-r", "--"};
    for (const auto& path : paths) fallback.push_back(path);
    require_success(run_git(workspace, fallback), "rm --cached");
}

std::string git_commit(const Workspace& workspace, const std::string& message) {
    if (message.empty() || message.size() > 4000 ||
        message.find('\0') != std::string::npos) {
        throw ApiError(ErrorCode::InvalidParams, "Invalid commit message");
    }
    const GitResult result = run_git(workspace, {"commit", "-m", message});
    require_success(result, "commit");
    return strings::trim(result.output);
}

void git_discard(const Workspace& workspace, const std::vector<std::string>& paths,
                 bool untracked) {
    if (paths.empty() || paths.size() > 500) {
        throw ApiError(ErrorCode::InvalidParams, "Discard requires 1..500 paths");
    }
    if (untracked) {
        std::vector<std::string> arguments{"clean", "-f", "-d", "-q", "--"};
        for (const auto& path : paths) {
            validate_git_path(path);
            arguments.push_back(path);
        }
        require_success(run_git(workspace, arguments), "clean");
        return;
    }
    std::vector<std::string> arguments{"checkout", "--"};
    for (const auto& path : paths) {
        validate_git_path(path);
        arguments.push_back(path);
    }
    require_success(run_git(workspace, arguments), "checkout");
}

// ---------------------------------------------------------------------------
// Branches
// ---------------------------------------------------------------------------

GitBranches read_git_branches(const Workspace& workspace) {
    GitBranches branches;
    const Json branch_info = read_git_branch(workspace);
    if (!branch_info.value("repository", false)) {
        branches.reason = "not a Git repository";
        return branches;
    }
    branches.repository = true;
    branches.current = branch_info.value("branch", "");
    branches.detached = branch_info.value("detached", false);

    const GitResult head = run_git(workspace, {"rev-parse", "--short", "HEAD"});
    if (head.exit_code == 0) branches.head = strings::trim(head.output);
    branches.unborn = head.exit_code != 0;

    const GitResult listed = run_git(
        workspace,
        {"for-each-ref",
         "--format=%(refname:short)%00%(HEAD)%00%(upstream:short)%00%(upstream:track)",
         "refs/heads"});
    if (listed.exit_code != 0) return branches;

    std::size_t start = 0;
    while (start < listed.output.size()) {
        const std::size_t end = listed.output.find('\n', start);
        const std::string line = listed.output.substr(
            start, end == std::string::npos ? std::string::npos : end - start);
        start = end == std::string::npos ? listed.output.size() : end + 1;
        if (line.empty()) continue;
        const auto fields = split_nul(line);
        if (fields.size() < 4) continue;
        GitBranch branch;
        branch.name = fields[0];
        branch.current = fields[1] == "*";
        branch.upstream = fields[2];
        const std::string track = fields[3];
        const std::size_t ahead = track.find("ahead ");
        if (ahead != std::string::npos) {
            branch.ahead = parse_int(track.substr(ahead + 6));
        }
        const std::size_t behind = track.find("behind ");
        if (behind != std::string::npos) {
            branch.behind = parse_int(track.substr(behind + 7));
        }
        branches.branches.push_back(std::move(branch));
        if (branches.branches.size() >= 5000) break;
    }
    return branches;
}

Json git_branches_json(const GitBranches& branches) {
    Json list = Json::array();
    for (const auto& branch : branches.branches) {
        list.push_back(Json{{"name", branch.name},
                            {"current", branch.current},
                            {"upstream", branch.upstream},
                            {"ahead", branch.ahead},
                            {"behind", branch.behind}});
    }
    return Json{{"repository", branches.repository},
                {"current", branches.current},
                {"head", branches.head},
                {"detached", branches.detached},
                {"unborn", branches.unborn},
                {"branches", std::move(list)},
                {"reason", branches.reason}};
}

void git_switch_branch(const Workspace& workspace, const std::string& name, bool create) {
    validate_git_branch_name(name);
    // `git switch` needs 2.23; `checkout` exists everywhere in the matrix and
    // behaves identically for a validated branch name.
    std::vector<std::string> arguments{"checkout"};
    if (create) arguments.push_back("-b");
    arguments.push_back(name);
    require_success(run_git(workspace, arguments), create ? "checkout -b" : "checkout");
}

void git_delete_branch(const Workspace& workspace, const std::string& name, bool force) {
    validate_git_branch_name(name);
    require_success(run_git(workspace, {"branch", force ? "-D" : "-d", name}),
                    force ? "branch -D" : "branch -d");
}

// ---------------------------------------------------------------------------
// History and blame
// ---------------------------------------------------------------------------

std::vector<GitCommit> read_git_log(const Workspace& workspace, const std::string& path,
                                    int limit) {
    if (!path.empty()) validate_git_path(path);
    const int bounded = std::clamp(limit, 1, 1000);
    std::vector<std::string> arguments{
        "log", "-n", std::to_string(bounded), "--date=short",
        "--pretty=format:%H%x00%h%x00%an%x00%ae%x00%aI%x00%s%x01"};
    if (!path.empty()) {
        arguments.push_back("--");
        arguments.push_back(path);
    }
    const GitResult result = run_git(workspace, arguments);
    // An unborn branch has no history; that is an empty log, not an error.
    if (result.exit_code != 0) return {};

    std::vector<GitCommit> commits;
    std::size_t start = 0;
    while (start < result.output.size() &&
           commits.size() < static_cast<std::size_t>(bounded)) {
        const std::size_t end = result.output.find('\x01', start);
        const std::string record = result.output.substr(
            start, end == std::string::npos ? std::string::npos : end - start);
        start = end == std::string::npos ? result.output.size() : end + 1;
        if (record.empty()) continue;
        const auto fields = split_nul(record);
        if (fields.size() < 6) continue;
        GitCommit commit;
        commit.hash = fields[0];
        commit.short_hash = fields[1];
        commit.author = fields[2];
        commit.email = fields[3];
        commit.date = fields[4];
        commit.subject = fields[5];
        commits.push_back(std::move(commit));
    }
    return commits;
}

Json git_log_json(const std::vector<GitCommit>& commits) {
    Json list = Json::array();
    for (const auto& commit : commits) {
        list.push_back(Json{{"hash", commit.hash},
                            {"shortHash", commit.short_hash},
                            {"author", commit.author},
                            {"email", commit.email},
                            {"date", commit.date},
                            {"subject", commit.subject}});
    }
    return Json{{"commits", std::move(list)}};
}

std::string read_git_show(const Workspace& workspace, const std::string& hash) {
    if (hash.empty() || hash.size() > 40) {
        throw ApiError(ErrorCode::InvalidParams, "Invalid commit id");
    }
    for (const char character : hash) {
        const bool ok = (character >= '0' && character <= '9') ||
                        (character >= 'a' && character <= 'f') ||
                        (character >= 'A' && character <= 'F');
        if (!ok) throw ApiError(ErrorCode::InvalidParams, "Invalid commit id");
    }
    const GitResult result =
        run_git(workspace, {"show", "--no-ext-diff", "--no-textconv", "--no-color",
                            "--format=", "--unified=3", hash});
    require_success(result, "show");
    if (result.output.size() > kMaxDiffBytes) {
        std::string truncated = result.output.substr(0, kMaxDiffBytes);
        truncated += "\n… commit diff truncated by Anvil …\n";
        return truncated;
    }
    return result.output;
}

std::vector<GitBlameLine> read_git_blame(const Workspace& workspace,
                                         const std::string& path) {
    validate_git_path(path);
    const GitResult result = run_git(workspace, {"blame", "--line-porcelain", "--", path});
    require_success(result, "blame");

    std::vector<GitBlameLine> lines;
    std::size_t start = 0;
    GitBlameLine current;
    bool pending = false;
    bool header_pending = true;
    while (start < result.output.size()) {
        const std::size_t end = result.output.find('\n', start);
        const std::string line = result.output.substr(
            start, end == std::string::npos ? std::string::npos : end - start);
        start = end == std::string::npos ? result.output.size() : end + 1;

        if (!line.empty() && line[0] == '\t') {
            if (pending) {
                lines.push_back(std::move(current));
                current = GitBlameLine{};
                pending = false;
                if (lines.size() >= kMaxBlameLines) break;
            }
            header_pending = true;
            continue;
        }
        // A header is "<40-hex sha> <orig-line> <final-line> [<group>]"; the
        // first line of every block carries it, the rest of the block only
        // repeats indented metadata.
        if (line.size() > 40 && line[40] == ' ' && header_pending) {
            const auto parts = strings::split(line, ' ');
            if (parts.size() >= 3) {
                current = GitBlameLine{};
                current.hash = parts[0];
                current.short_hash = parts[0].substr(0, 8);
                current.line = parse_int(parts[2]);
                pending = true;
            }
            header_pending = false;
            continue;
        }
        if (!pending) continue;
        if (strings::starts_with(line, "author ")) {
            current.author = line.substr(7);
        } else if (strings::starts_with(line, "author-time ")) {
            current.date = line.substr(12);
        } else if (strings::starts_with(line, "summary ")) {
            current.summary = line.substr(8);
        }
    }
    return lines;
}

Json git_blame_json(const std::vector<GitBlameLine>& lines) {
    Json list = Json::array();
    for (const auto& line : lines) {
        list.push_back(Json{{"line", line.line},
                            {"hash", line.hash},
                            {"shortHash", line.short_hash},
                            {"author", line.author},
                            {"date", line.date},
                            {"summary", line.summary}});
    }
    return Json{{"lines", std::move(list)}};
}

// ---------------------------------------------------------------------------
// Stash
// ---------------------------------------------------------------------------

std::vector<GitStashEntry> read_git_stash(const Workspace& workspace) {
    const GitResult result =
        run_git(workspace, {"stash", "list", "--format=%gd%x00%gs%x01"});
    if (result.exit_code != 0) return {};
    std::vector<GitStashEntry> entries;
    std::size_t start = 0;
    while (start < result.output.size() && entries.size() < 200) {
        const std::size_t end = result.output.find('\x01', start);
        const std::string record = result.output.substr(
            start, end == std::string::npos ? std::string::npos : end - start);
        start = end == std::string::npos ? result.output.size() : end + 1;
        if (record.empty()) continue;
        const auto fields = split_nul(record);
        if (fields.size() < 2) continue;
        GitStashEntry entry;
        const std::size_t open = fields[0].find('{');
        const std::size_t close = fields[0].find('}');
        entry.index = open != std::string::npos && close != std::string::npos
                          ? parse_int(fields[0].substr(open + 1, close - open - 1))
                          : 0;
        const std::string subject = fields[1];
        const std::size_t on = subject.find("on ");
        const std::size_t colon =
            subject.find(':', on == std::string::npos ? 0 : on);
        if (on != std::string::npos && colon != std::string::npos && colon > on) {
            entry.branch = subject.substr(on + 3, colon - on - 3);
        }
        entry.message =
            colon == std::string::npos ? subject : strings::trim(subject.substr(colon + 1));
        entries.push_back(std::move(entry));
    }
    return entries;
}

Json git_stash_json(const std::vector<GitStashEntry>& entries) {
    Json list = Json::array();
    for (const auto& entry : entries) {
        list.push_back(Json{{"index", entry.index},
                            {"branch", entry.branch},
                            {"message", entry.message}});
    }
    return Json{{"stashes", std::move(list)}};
}

void git_stash_push(const Workspace& workspace, const std::string& message) {
    if (message.size() > 1000 || message.find('\0') != std::string::npos) {
        throw ApiError(ErrorCode::InvalidParams, "Invalid stash message");
    }
    std::vector<std::string> arguments{"stash", "push"};
    if (!message.empty()) {
        arguments.push_back("-m");
        arguments.push_back(message);
    }
    require_success(run_git(workspace, arguments), "stash push");
}

void git_stash_apply(const Workspace& workspace, int index, bool pop) {
    if (index < 0 || index > 1000) {
        throw ApiError(ErrorCode::InvalidParams, "Invalid stash index");
    }
    const std::string reference = "stash@{" + std::to_string(index) + "}";
    require_success(run_git(workspace, {"stash", pop ? "pop" : "apply", reference}),
                    pop ? "stash pop" : "stash apply");
}

void git_stash_drop(const Workspace& workspace, int index) {
    if (index < 0 || index > 1000) {
        throw ApiError(ErrorCode::InvalidParams, "Invalid stash index");
    }
    require_success(
        run_git(workspace, {"stash", "drop", "stash@{" + std::to_string(index) + "}"}),
        "stash drop");
}

// ---------------------------------------------------------------------------
// Merge, rebase and conflicts
// ---------------------------------------------------------------------------

GitOperationResult git_merge(const Workspace& workspace, const std::string& branch) {
    validate_git_branch_name(branch);
    const GitResult result = run_git(workspace, {"merge", "--no-edit", "--", branch});
    GitOperationResult outcome;
    outcome.ok = result.exit_code == 0;
    outcome.message = outcome.ok ? strings::trim(result.output) : failure_text(result);
    if (!outcome.ok) outcome.conflicts = conflicted_paths(workspace);
    return outcome;
}

GitOperationResult git_rebase(const Workspace& workspace, const std::string& onto) {
    validate_git_branch_name(onto);
    const GitResult result = run_git(workspace, {"rebase", "--", onto});
    GitOperationResult outcome;
    outcome.ok = result.exit_code == 0;
    outcome.message = outcome.ok ? strings::trim(result.output) : failure_text(result);
    if (!outcome.ok) outcome.conflicts = conflicted_paths(workspace);
    return outcome;
}

void git_abort(const Workspace& workspace, const std::string& operation) {
    if (operation == "merge") {
        require_success(run_git(workspace, {"merge", "--abort"}), "merge --abort");
        return;
    }
    if (operation == "rebase") {
        require_success(run_git(workspace, {"rebase", "--abort"}), "rebase --abort");
        return;
    }
    if (operation == "cherry-pick") {
        require_success(run_git(workspace, {"cherry-pick", "--abort"}),
                        "cherry-pick --abort");
        return;
    }
    throw ApiError(ErrorCode::InvalidParams, "Unknown operation to abort");
}

void git_continue(const Workspace& workspace, const std::string& operation) {
    if (operation == "merge") {
        require_success(run_git(workspace, {"commit", "--no-edit"}), "commit");
        return;
    }
    if (operation == "rebase") {
        require_success(run_git(workspace, {"rebase", "--continue"}), "rebase --continue");
        return;
    }
    if (operation == "cherry-pick") {
        require_success(run_git(workspace, {"cherry-pick", "--continue"}),
                        "cherry-pick --continue");
        return;
    }
    throw ApiError(ErrorCode::InvalidParams, "Unknown operation to continue");
}

// ---------------------------------------------------------------------------
// Remotes and network operations
// ---------------------------------------------------------------------------

std::vector<GitRemote> read_git_remotes(const Workspace& workspace) {
    const GitResult result = run_git(workspace, {"remote", "--verbose"});
    if (result.exit_code != 0) return {};
    std::vector<GitRemote> remotes;
    std::size_t start = 0;
    while (start < result.output.size()) {
        const std::size_t end = result.output.find('\n', start);
        const std::string line = result.output.substr(
            start, end == std::string::npos ? std::string::npos : end - start);
        start = end == std::string::npos ? result.output.size() : end + 1;
        if (line.empty()) continue;
        // "<name>\t<url> (fetch)" and the same with (push) after it.
        const std::size_t tab = line.find('\t');
        if (tab == std::string::npos) continue;
        std::string url = line.substr(tab + 1);
        const std::size_t space = url.rfind(' ');
        if (space != std::string::npos) url = url.substr(0, space);
        const std::string name = line.substr(0, tab);
        bool seen = false;
        for (auto& remote : remotes) {
            if (remote.name == name) {
                if (remote.url.empty()) remote.url = url;
                seen = true;
                break;
            }
        }
        if (!seen) remotes.push_back(GitRemote{name, url});
        if (remotes.size() >= 100) break;
    }
    return remotes;
}

Json git_remotes_json(const std::vector<GitRemote>& remotes) {
    Json list = Json::array();
    for (const auto& remote : remotes) {
        list.push_back(Json{{"name", remote.name}, {"url", remote.url}});
    }
    return Json{{"remotes", std::move(list)}};
}

void git_remote_add(const Workspace& workspace, const std::string& name,
                    const std::string& url) {
    validate_git_remote_name(name);
    validate_git_url(url);
    require_success(run_git(workspace, {"remote", "add", name, url}), "remote add");
}

void git_remote_remove(const Workspace& workspace, const std::string& name) {
    validate_git_remote_name(name);
    require_success(run_git(workspace, {"remote", "remove", name}), "remote remove");
}

void git_remote_rename(const Workspace& workspace, const std::string& from,
                       const std::string& to) {
    validate_git_remote_name(from);
    validate_git_remote_name(to);
    require_success(run_git(workspace, {"remote", "rename", from, to}), "remote rename");
}

GitNetworkResult git_fetch(const Workspace& workspace, const std::string& remote,
                           const std::string& refspec, const std::string& credential_helper) {
    std::vector<std::string> arguments{"fetch", "--no-tags"};
    if (!remote.empty()) {
        validate_git_remote_name(remote);
        arguments.push_back(remote);
        if (!refspec.empty()) {
            validate_git_refspec(refspec);
            arguments.push_back(refspec);
        }
    }
    return run_network(workspace, arguments, credential_helper, "fetch");
}

GitNetworkResult git_pull(const Workspace& workspace, const std::string& remote,
                          const std::string& branch, const std::string& credential_helper) {
    std::vector<std::string> arguments{"pull", "--no-edit"};
    if (!remote.empty()) {
        validate_git_remote_name(remote);
        arguments.push_back(remote);
        if (!branch.empty()) {
            validate_git_branch_name(branch);
            arguments.push_back(branch);
        }
    }
    return run_network(workspace, arguments, credential_helper, "pull");
}

GitNetworkResult git_push(const Workspace& workspace, const std::string& remote,
                          const std::string& refspec, bool force,
                          const std::string& credential_helper) {
    std::vector<std::string> arguments{"push"};
    // A force-push is destructive and must never be implied; --force-with-lease
    // is used instead of --force so a remote that moved is not overwritten.
    if (force) arguments.push_back("--force-with-lease");
    if (!remote.empty()) {
        validate_git_remote_name(remote);
        arguments.push_back(remote);
        if (!refspec.empty()) {
            validate_git_refspec(refspec);
            arguments.push_back(refspec);
        }
    }
    return run_network(workspace, arguments, credential_helper, "push");
}

GitCloneResult git_clone(const std::string& url, const std::string& destination,
                         const std::string& credential_helper) {
    validate_git_url(url);
    if (destination.empty() || destination.size() > 4096 || destination.front() != '/') {
        throw ApiError(ErrorCode::InvalidParams, "Clone destination must be absolute");
    }
    for (const char character : destination) {
        const unsigned char code = static_cast<unsigned char>(character);
        if (code < 0x20 || code == 0x7f || character == '\\') {
            throw ApiError(ErrorCode::InvalidParams, "Invalid clone destination");
        }
    }
    const fs::path destination_path(destination);
    for (const auto& part : destination_path) {
        if (part == "..") {
            throw ApiError(ErrorCode::InvalidParams, "Invalid clone destination");
        }
    }
    std::error_code ec;
    if (!fs::exists(destination_path.parent_path(), ec)) {
        throw ApiError(ErrorCode::NotFound, "The clone destination's parent does not exist");
    }
    if (fs::exists(destination_path, ec) && !fs::is_empty(destination_path, ec)) {
        throw ApiError(ErrorCode::AlreadyExists,
                       "The clone destination must be empty or not exist");
    }

    const GitResult result = run_git_at(
        destination_path.parent_path().string(),
        {"clone", "--", url, destination_path.filename().string()},
        credential_settings(credential_helper), std::string(), true, kNetworkTimeout);
    if (result.timed_out) {
        throw ApiError(ErrorCode::InternalError, "git clone timed out");
    }
    if (result.exit_code != 0) {
        throw ApiError(ErrorCode::InternalError,
                       "git clone failed: " + failure_text(result));
    }
    GitCloneResult outcome;
    outcome.output = summarize(result);
    return outcome;
}

std::string git_credential_helper_path() {
    // The helper lives next to anvil-core, in /usr/lib/anvil. The path is
    // derived from the running executable so a development build finds its own.
    static const std::string path = [] {
        std::error_code ec;
        const fs::path self = fs::read_symlink("/proc/self/exe", ec);
        if (!ec) {
            const fs::path sibling = self.parent_path() / "anvil-git-credential";
            if (fs::exists(sibling, ec)) return sibling.string();
        }
        return std::string("/usr/lib/anvil/anvil-git-credential");
    }();
    return path;
}

bool git_libsecret_available() {
    return secrets::available();
}

}  // namespace anvil
