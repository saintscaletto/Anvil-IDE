#include "anvil/git.hpp"

#include <sys/wait.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <thread>
#include <set>
#include <utility>

#include "anvil/error.hpp"
#include "anvil/git_branch.hpp"
#include "anvil/util/log.hpp"
#include "anvil/util/process.hpp"
#include "anvil/util/strings.hpp"

namespace anvil {
namespace fs = std::filesystem;
namespace {

constexpr std::size_t kMaxGitOutputBytes = 4U * 1024U * 1024U;
constexpr std::size_t kMaxGitErrorBytes = 64U * 1024U;
constexpr auto kGitTimeout = std::chrono::seconds(20);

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

// A private, explicit environment. No inherited variables reach Git, so an
// Anvil session cannot leak tokens through it. HOME is kept because Git needs
// the user's identity for commits; repository configuration is read from the
// workspace only.
std::vector<std::string> git_environment() {
    std::vector<std::string> env{
        "PATH=/usr/local/bin:/usr/bin:/bin",
        "LANG=C.UTF-8",
        "LC_ALL=C",
        "GIT_TERMINAL_PROMPT=0",
        "GIT_ASKPASS=/bin/true",
        "GIT_OPTIONAL_LOCKS=0",
        "GIT_CONFIG_NOSYSTEM=1",
        "GIT_PAGER=cat",
    };
    if (const char* home = std::getenv("HOME"); home != nullptr && *home == '/') {
        env.push_back(std::string("HOME=") + home);
    }
    return env;
}

using GitSettings = std::vector<std::pair<std::string, std::string>>;

GitResult run_git(const Workspace& workspace, const std::vector<std::string>& arguments,
                  const GitSettings& extra_settings = {}) {
    if (!workspace.is_open()) {
        throw ApiError(ErrorCode::WorkspaceNotOpen, "No workspace is open");
    }
    const std::string root = workspace.root_string();
    std::error_code ec;
    if (!fs::exists(fs::path(root) / ".git", ec)) {
        throw ApiError(ErrorCode::Unsupported,
                       "This workspace is not a Git repository");
    }

    std::vector<std::string> argv{git_executable(), "--no-optional-locks"};
    // Hardening: no hooks, no fsmonitor, no external diff, no pager, no
    // commit signing. These keys come before the subcommand so they win over
    // repository configuration.
    const std::vector<std::pair<std::string, std::string>> settings{
        {"core.hooksPath", "/dev/null"},
        {"core.fsmonitor", "false"},
        {"diff.external", ""},
        {"core.pager", "cat"},
        {"commit.gpgsign", "false"},
        {"advice.detachedHead", "false"},
        {"color.ui", "false"},
    };
    for (const auto& [key, value] : settings) {
        argv.push_back("-c");
        argv.push_back(key + "=" + value);
    }
    for (const auto& [key, value] : extra_settings) {
        argv.push_back("-c");
        argv.push_back(key + "=" + value);
    }
    argv.insert(argv.end(), arguments.begin(), arguments.end());

    SpawnRequest request;
    request.argv = argv;
    request.env = git_environment();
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
    child->close_stdin();

    std::string stderr_text;
    std::thread stderr_reader([&] {
        stderr_text = read_bounded(child->stderr_fd(), kMaxGitErrorBytes);
    });
    const std::string stdout_text = read_bounded(child->stdout_fd(), kMaxGitOutputBytes);

    GitResult result;
    const auto deadline = std::chrono::steady_clock::now() + kGitTimeout;
    while (std::chrono::steady_clock::now() < deadline) {
        const auto status = child->try_wait();
        if (status.has_value()) {
            result.exit_code = WIFEXITED(*status) ? WEXITSTATUS(*status) : -1;
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    if (result.exit_code < 0) {
        const auto status = child->try_wait();
        if (status.has_value()) {
            result.exit_code = WIFEXITED(*status) ? WEXITSTATUS(*status) : -1;
        } else {
            result.timed_out = true;
            child->terminate();
            child->wait();
        }
    }
    stderr_reader.join();
    child->close_output();

    result.output = std::move(stdout_text);
    result.error = strings::trim(stderr_text);
    logging::security_event(
        "git.spawn",
        Json{{"args", arguments.empty() ? std::string() : arguments.front()},
             {"exitCode", result.exit_code},
             {"timedOut", result.timed_out},
             {"workspace", root}});
    return result;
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
        std::string detail = result.error;
        if (detail.empty()) detail = result.output;
        if (detail.size() > 4096) detail.resize(4096);
        throw ApiError(ErrorCode::InternalError,
                       std::string("git ") + action + " failed: " + detail);
    }
}

std::string validate_git_path(const std::string& path) {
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
    return path;
}

std::vector<std::string> status_records(const std::string& output) {
    std::vector<std::string> records;
    std::size_t start = 0;
    while (start < output.size()) {
        const std::size_t end = output.find('\0', start);
        if (end == std::string::npos) {
            if (start != output.size()) records.push_back(output.substr(start));
            break;
        }
        records.push_back(output.substr(start, end - start));
        start = end + 1;
    }
    return records;
}

}  // namespace

GitStatus read_git_status(const Workspace& workspace) {
    GitStatus status;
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

    const auto records = status_records(result.output);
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

    if (!status.unborn) {
        const GitResult counts = run_git(
            workspace, {"rev-list", "--count", "--left-right", "@{upstream}...HEAD"});
        if (counts.exit_code == 0) {
            const auto parts = strings::split(strings::trim(counts.output), '\t');
            if (parts.size() == 2) {
                try {
                    status.behind = std::stoi(parts[0]);
                    status.ahead = std::stoi(parts[1]);
                } catch (const std::exception&) {
                    status.ahead = 0;
                    status.behind = 0;
                }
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
                {"changes", std::move(changes)},
                {"reason", status.reason}};
}

std::string read_git_diff(const Workspace& workspace, const std::string& path, bool staged) {
    const std::string relative = validate_git_path(path);
    std::vector<std::string> arguments{"diff", "--no-ext-diff", "--no-textconv", "--no-color",
                                       "--unified=3"};
    if (staged) arguments.push_back("--cached");
    arguments.push_back("--");
    arguments.push_back(relative);
    const GitResult result = run_git(workspace, arguments);
    if (result.exit_code != 0) {
        require_success(result, "diff");
    }
    if (result.output.size() > 512U * 1024U) {
        std::string truncated = result.output.substr(0, 512U * 1024U);
        truncated += "\n… diff truncated by Anvil …\n";
        return truncated;
    }
    return result.output;
}

void git_stage(const Workspace& workspace, const std::vector<std::string>& paths) {
    if (paths.empty() || paths.size() > 500) {
        throw ApiError(ErrorCode::InvalidParams, "Stage requires 1..500 paths");
    }
    std::vector<std::string> arguments{"add", "--"};
    for (const auto& path : paths) arguments.push_back(validate_git_path(path));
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
    for (const auto& path : paths) arguments.push_back(validate_git_path(path));
    GitResult result = run_git(workspace, arguments);
    if (result.exit_code != 0 && result.output.find("HEAD") == std::string::npos &&
        result.error.find("HEAD") == std::string::npos) {
        require_success(result, "restore --staged");
    }
    if (result.exit_code == 0) return;

    // Unborn branch: there is no HEAD to restore from, so drop the index entry.
    std::vector<std::string> fallback{"rm", "--cached", "--ignore-unmatch", "-r", "--"};
    for (const auto& path : paths) fallback.push_back(validate_git_path(path));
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

}  // namespace anvil
