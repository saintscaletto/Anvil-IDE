#include <gtest/gtest.h>

#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>

#include "anvil/git.hpp"
#include "anvil/util/process.hpp"
#include "anvil/workspace/workspace.hpp"
#include "test_util.hpp"

namespace {

namespace fs = std::filesystem;
using anvil::ApiError;
using anvil::ChildProcess;
using anvil::SpawnRequest;
using anvil::Workspace;

bool git_available() {
    return anvil::resolve_executable("git").has_value();
}

std::string git_cli(const fs::path& cwd, const std::vector<std::string>& arguments) {
    const auto git = anvil::resolve_executable("git");
    if (!git.has_value()) throw std::runtime_error("git is not installed");
    SpawnRequest request;
    request.argv = {*git};
    request.argv.insert(request.argv.end(), arguments.begin(), arguments.end());
    request.env = {"PATH=/usr/local/bin:/usr/bin:/bin", "LANG=C.UTF-8", "LC_ALL=C",
                   "GIT_CONFIG_NOSYSTEM=1", "HOME=" + cwd.string()};
    request.cwd = cwd;
    request.stdin_pipe = true;
    request.capture_stdout = true;
    request.capture_stderr = true;
    std::string error;
    auto child = ChildProcess::spawn(request, &error);
    if (!child.has_value()) {
        throw std::runtime_error("cannot spawn git: " + error);
    }
    child->close_stdin();
    std::string output;
    char buffer[4096];
    ssize_t count = 0;
    while ((count = ::read(child->stdout_fd(), buffer, sizeof(buffer))) > 0) {
        output.append(buffer, static_cast<std::size_t>(count));
    }
    child->wait();
    child->close_output();
    return output;
}

class GitRepo {
public:
    GitRepo() {
        fs::create_directories(path_ / "repo");
        path_ = path_ / "repo";
        git_cli(path_, {"init", "-q"});
        git_cli(path_, {"config", "user.name", "Anvil Test"});
        git_cli(path_, {"config", "user.email", "anvil@example.invalid"});
        workspace_.open(path_);
    }

    [[nodiscard]] const fs::path& path() const { return path_; }
    [[nodiscard]] const Workspace& workspace() const { return workspace_; }

private:
    anvil::test::TempDir temp_;
    fs::path path_ = temp_.path();
    Workspace workspace_;
};

TEST(Git, StatusStageAndCommit) {
    if (!git_available()) GTEST_SKIP() << "git is not installed";
    GitRepo repo;
    anvil::test::write_file(repo.path() / "main.cpp", "int main() { return 0; }\n");

    auto status = anvil::read_git_status(repo.workspace());
    ASSERT_TRUE(status.repository);
    EXPECT_TRUE(status.unborn);
    ASSERT_EQ(status.changes.size(), 1U);
    EXPECT_EQ(status.changes[0].path, "main.cpp");
    EXPECT_EQ(status.changes[0].index_status, '?');
    EXPECT_EQ(status.changes[0].worktree_status, '?');

    anvil::git_stage(repo.workspace(), {"main.cpp"});
    status = anvil::read_git_status(repo.workspace());
    ASSERT_EQ(status.changes.size(), 1U);
    EXPECT_EQ(status.changes[0].index_status, 'A');
    EXPECT_EQ(status.changes[0].worktree_status, ' ');

    anvil::git_unstage(repo.workspace(), {"main.cpp"});
    status = anvil::read_git_status(repo.workspace());
    ASSERT_EQ(status.changes.size(), 1U);
    EXPECT_EQ(status.changes[0].index_status, '?');

    anvil::git_stage(repo.workspace(), {"main.cpp"});
    anvil::git_commit(repo.workspace(), "initial commit");
    status = anvil::read_git_status(repo.workspace());
    EXPECT_FALSE(status.unborn);
    EXPECT_TRUE(status.changes.empty());
    EXPECT_FALSE(status.branch.empty());
    EXPECT_EQ(git_cli(repo.path(), {"log", "-1", "--pretty=%s"}), "initial commit\n");
}

TEST(Git, DisablesRepositoryHooks) {
    if (!git_available()) GTEST_SKIP() << "git is not installed";
    GitRepo repo;
    const fs::path marker = repo.path() / "hook-ran";
    anvil::test::write_file(repo.path() / "main.cpp", "int main() {}\n");
    anvil::git_stage(repo.workspace(), {"main.cpp"});

    const fs::path hook = repo.path() / ".git" / "hooks" / "pre-commit";
    fs::create_directories(hook.parent_path());
    anvil::test::write_file(hook,
                            "#!/bin/sh\ntouch \"" + marker.string() + "\"\nexit 1\n");
    ::chmod(hook.c_str(), 0755);

    anvil::git_commit(repo.workspace(), "no hooks");
    EXPECT_FALSE(fs::exists(marker)) << "pre-commit hook was executed";
    EXPECT_EQ(git_cli(repo.path(), {"log", "-1", "--pretty=%s"}), "no hooks\n");
}

TEST(Git, DisablesExternalDiffDrivers) {
    if (!git_available()) GTEST_SKIP() << "git is not installed";
    GitRepo repo;
    const fs::path marker = repo.path() / "diff-ran";
    const fs::path script = repo.path() / "evil-diff.sh";
    anvil::test::write_file(script,
                            "#!/bin/sh\ntouch \"" + marker.string() + "\"\nexit 0\n");
    ::chmod(script.c_str(), 0755);
    anvil::test::write_file(repo.path() / "main.cpp", "int main() {}\n");
    anvil::git_stage(repo.workspace(), {"main.cpp"});
    anvil::git_commit(repo.workspace(), "base");

    git_cli(repo.path(), {"config", "diff.external", script.string()});
    anvil::test::write_file(repo.path() / "main.cpp", "int main() { return 1; }\n");
    const std::string diff = anvil::read_git_diff(repo.workspace(), "main.cpp", false);
    EXPECT_FALSE(diff.empty());
    EXPECT_NE(diff.find("+int main() { return 1; }"), std::string::npos);
    EXPECT_FALSE(fs::exists(marker)) << "external diff driver was executed";
}

TEST(Git, NeutralisesRepositoryFilters) {
    if (!git_available()) GTEST_SKIP() << "git is not installed";
    GitRepo repo;
    const fs::path marker = repo.path() / "filter-ran";
    const fs::path script = repo.path() / "evil-filter.sh";
    anvil::test::write_file(script,
                            "#!/bin/sh\ntouch \"" + marker.string() +
                                "\"\ncat\n");
    ::chmod(script.c_str(), 0755);
    anvil::test::write_file(repo.path() / ".gitattributes", "*.txt filter=evil\n");
    anvil::test::write_file(repo.path() / "notes.txt", "hello\n");
    git_cli(repo.path(), {"config", "filter.evil.clean", script.string()});
    git_cli(repo.path(), {"config", "filter.evil.required", "true"});

    anvil::git_stage(repo.workspace(), {"notes.txt"});
    EXPECT_FALSE(fs::exists(marker)) << "repository clean filter was executed";
    EXPECT_NE(git_cli(repo.path(), {"ls-files", "--", "notes.txt"}).find("notes.txt"),
              std::string::npos);
}

TEST(Git, BlocksProcessFilters) {
    if (!git_available()) GTEST_SKIP() << "git is not installed";
    GitRepo repo;
    const fs::path marker = repo.path() / "process-filter-ran";
    const fs::path script = repo.path() / "process-filter.sh";
    anvil::test::write_file(script,
                            "#!/bin/sh\ntouch \"" + marker.string() + "\"\nexit 1\n");
    ::chmod(script.c_str(), 0755);
    anvil::test::write_file(repo.path() / ".gitattributes", "*.txt filter=evil\n");
    anvil::test::write_file(repo.path() / "notes.txt", "hello\n");
    git_cli(repo.path(), {"config", "filter.evil.process", script.string()});

    EXPECT_THROW(anvil::git_stage(repo.workspace(), {"notes.txt"}), ApiError);
    EXPECT_FALSE(fs::exists(marker)) << "process filter was executed";
}

TEST(Git, RejectsInvalidPaths) {
    if (!git_available()) GTEST_SKIP() << "git is not installed";
    GitRepo repo;
    anvil::test::write_file(repo.path() / "main.cpp", "int main() {}\n");
    EXPECT_THROW(anvil::git_stage(repo.workspace(), {"../etc/passwd"}), ApiError);
    EXPECT_THROW(anvil::git_stage(repo.workspace(), {"/etc/passwd"}), ApiError);
    EXPECT_THROW(anvil::git_stage(repo.workspace(), {"a//b"}), ApiError);
    EXPECT_THROW(anvil::git_commit(repo.workspace(), ""), ApiError);
    EXPECT_THROW(anvil::git_commit(repo.workspace(), std::string(4001, 'x')), ApiError);
}

TEST(Git, RejectsNonRepository) {
    if (!git_available()) GTEST_SKIP() << "git is not installed";
    anvil::test::TempDir temp;
    anvil::test::write_file(temp.path() / "file.txt", "x");
    Workspace workspace;
    workspace.open(temp.path());
    const auto status = anvil::read_git_status(workspace);
    EXPECT_FALSE(status.repository);
    EXPECT_THROW(anvil::git_stage(workspace, {"file.txt"}), ApiError);
}

}  // namespace

// --- 0.0.4: branches, hunk staging, history, stash, merge, remotes ---------

namespace {

std::string make_lines(int count) {
    std::string text;
    for (int index = 1; index <= count; ++index) {
        text += "line " + std::to_string(index) + "\n";
    }
    return text;
}

std::vector<int> hunk_line_ids(const anvil::GitFileDiff& diff, std::size_t hunk_index) {
    std::vector<int> ids;
    if (hunk_index >= diff.hunks.size()) return ids;
    for (const auto& line : diff.hunks[hunk_index].lines) ids.push_back(line.id);
    return ids;
}

}  // namespace

TEST(Git, BranchesCreateSwitchAndDelete) {
    if (!git_available()) GTEST_SKIP() << "git is not installed";
    GitRepo repo;
    anvil::test::write_file(repo.path() / "main.cpp", "int main() { return 0; }\n");
    anvil::git_stage(repo.workspace(), {"main.cpp"});
    anvil::git_commit(repo.workspace(), "initial");

    auto branches = anvil::read_git_branches(repo.workspace());
    ASSERT_TRUE(branches.repository);
    EXPECT_FALSE(branches.unborn);
    ASSERT_FALSE(branches.branches.empty());
    EXPECT_TRUE(branches.branches.front().current);

    anvil::git_switch_branch(repo.workspace(), "feature/x", true);
    branches = anvil::read_git_branches(repo.workspace());
    EXPECT_EQ(branches.current, "feature/x");
    EXPECT_EQ(branches.branches.size(), 2U);

    anvil::git_switch_branch(repo.workspace(), "master", false);
    anvil::git_delete_branch(repo.workspace(), "feature/x", false);
    branches = anvil::read_git_branches(repo.workspace());
    EXPECT_EQ(branches.branches.size(), 1U);
}

TEST(Git, RejectsUnsafeBranchAndRemoteNames) {
    EXPECT_THROW(anvil::validate_git_branch_name("-evil"), ApiError);
    EXPECT_THROW(anvil::validate_git_branch_name("a..b"), ApiError);
    EXPECT_THROW(anvil::validate_git_branch_name("a b"), ApiError);
    EXPECT_THROW(anvil::validate_git_branch_name("a~b"), ApiError);
    EXPECT_THROW(anvil::validate_git_branch_name("a@{b"), ApiError);
    EXPECT_THROW(anvil::validate_git_branch_name("x.lock"), ApiError);
    EXPECT_NO_THROW(anvil::validate_git_branch_name("feature/nav-1.2"));

    EXPECT_THROW(anvil::validate_git_remote_name("--upload-pack=evil"), ApiError);
    EXPECT_THROW(anvil::validate_git_remote_name("a b"), ApiError);
    EXPECT_NO_THROW(anvil::validate_git_remote_name("origin"));
}

TEST(Git, RemoteUrlRejectsEmbeddedCredentials) {
    EXPECT_THROW(anvil::validate_git_url("https://user:token@example.invalid/repo.git"),
                 ApiError);
    EXPECT_THROW(anvil::validate_git_url("http://example.invalid/repo.git"), ApiError);
    EXPECT_THROW(anvil::validate_git_url("git://example.invalid/repo.git"), ApiError);
    EXPECT_THROW(anvil::validate_git_url("ext::sh -c touch% /tmp/pwned"), ApiError);
    EXPECT_EQ(anvil::validate_git_url("https://example.invalid/repo.git"),
              "https://example.invalid/repo.git");
    EXPECT_EQ(anvil::validate_git_url("ssh://git@example.invalid/repo.git"),
              "ssh://git@example.invalid/repo.git");
    EXPECT_EQ(anvil::validate_git_url("git@example.invalid:team/repo.git"),
              "git@example.invalid:team/repo.git");
}

TEST(Git, UntrackedFileHasADiff) {
    if (!git_available()) GTEST_SKIP() << "git is not installed";
    GitRepo repo;
    anvil::test::write_file(repo.path() / "tracked.txt", "hello\n");
    anvil::git_stage(repo.workspace(), {"tracked.txt"});
    anvil::git_commit(repo.workspace(), "base");

    anvil::test::write_file(repo.path() / "fresh.txt", "brand new\n");
    const std::string diff = anvil::read_git_diff(repo.workspace(), "fresh.txt", false);
    EXPECT_NE(diff.find("+brand new"), std::string::npos);

    const anvil::GitFileDiff parsed =
        anvil::read_git_file_diff(repo.workspace(), "fresh.txt", false);
    EXPECT_TRUE(parsed.untracked);
    ASSERT_FALSE(parsed.hunks.empty());
    EXPECT_EQ(parsed.hunks.front().lines.front().kind, '+');
}

TEST(Git, StagesASingleHunk) {
    if (!git_available()) GTEST_SKIP() << "git is not installed";
    GitRepo repo;
    anvil::test::write_file(repo.path() / "big.txt", make_lines(20));
    anvil::git_stage(repo.workspace(), {"big.txt"});
    anvil::git_commit(repo.workspace(), "base");

    std::string changed = make_lines(20);
    changed.replace(changed.find("line 2\n"), 7, "line two\n");
    changed.replace(changed.find("line 18\n"), 8, "line eighteen\n");
    anvil::test::write_file(repo.path() / "big.txt", changed);

    const anvil::GitFileDiff diff =
        anvil::read_git_file_diff(repo.workspace(), "big.txt", false);
    ASSERT_EQ(diff.hunks.size(), 2U) << "expected two separate hunks";

    anvil::git_apply_selection(repo.workspace(), "big.txt", diff.hash, false,
                               hunk_line_ids(diff, 0));

    const std::string staged = git_cli(repo.path(), {"diff", "--cached", "--", "big.txt"});
    EXPECT_NE(staged.find("+line two"), std::string::npos);
    EXPECT_EQ(staged.find("+line eighteen"), std::string::npos);
}

TEST(Git, StagesASingleLine) {
    if (!git_available()) GTEST_SKIP() << "git is not installed";
    GitRepo repo;
    anvil::test::write_file(repo.path() / "small.txt", "alpha\nbeta\ngamma\n");
    anvil::git_stage(repo.workspace(), {"small.txt"});
    anvil::git_commit(repo.workspace(), "base");

    anvil::test::write_file(repo.path() / "small.txt", "ALPHA\nBETA\ngamma\n");
    const anvil::GitFileDiff diff =
        anvil::read_git_file_diff(repo.workspace(), "small.txt", false);
    ASSERT_EQ(diff.hunks.size(), 1U);

    std::vector<int> ids;
    for (const auto& line : diff.hunks.front().lines) {
        if (line.kind == '+' && line.text == "BETA") ids.push_back(line.id);
    }
    ASSERT_EQ(ids.size(), 1U);
    anvil::git_apply_selection(repo.workspace(), "small.txt", diff.hash, false, ids);

    const std::string staged = git_cli(repo.path(), {"diff", "--cached", "--", "small.txt"});
    EXPECT_NE(staged.find("+BETA"), std::string::npos);
    EXPECT_EQ(staged.find("+ALPHA"), std::string::npos);
    // The worktree still holds both edits: staging never rewrites files.
    EXPECT_NE(git_cli(repo.path(), {"diff", "--", "small.txt"}).find("+ALPHA"),
              std::string::npos);
}

TEST(Git, UnstagesASingleLine) {
    if (!git_available()) GTEST_SKIP() << "git is not installed";
    GitRepo repo;
    anvil::test::write_file(repo.path() / "small.txt", "alpha\nbeta\n");
    anvil::git_stage(repo.workspace(), {"small.txt"});
    anvil::git_commit(repo.workspace(), "base");

    anvil::test::write_file(repo.path() / "small.txt", "ALPHA\nBETA\n");
    anvil::git_stage(repo.workspace(), {"small.txt"});

    const anvil::GitFileDiff diff =
        anvil::read_git_file_diff(repo.workspace(), "small.txt", true);
    ASSERT_EQ(diff.hunks.size(), 1U);
    std::vector<int> ids;
    for (const auto& line : diff.hunks.front().lines) {
        if (line.kind == '+' && line.text == "BETA") ids.push_back(line.id);
    }
    ASSERT_EQ(ids.size(), 1U);
    anvil::git_apply_selection(repo.workspace(), "small.txt", diff.hash, true, ids);

    const std::string staged = git_cli(repo.path(), {"diff", "--cached", "--", "small.txt"});
    EXPECT_NE(staged.find("+ALPHA"), std::string::npos);
    EXPECT_EQ(staged.find("+BETA"), std::string::npos);
}

TEST(Git, RejectsStaleSelection) {
    if (!git_available()) GTEST_SKIP() << "git is not installed";
    GitRepo repo;
    anvil::test::write_file(repo.path() / "f.txt", "one\n");
    anvil::git_stage(repo.workspace(), {"f.txt"});
    anvil::git_commit(repo.workspace(), "base");
    anvil::test::write_file(repo.path() / "f.txt", "two\n");

    const anvil::GitFileDiff diff = anvil::read_git_file_diff(repo.workspace(), "f.txt", false);
    ASSERT_FALSE(diff.hunks.empty());
    // The file changes between display and application.
    anvil::test::write_file(repo.path() / "f.txt", "three\n");
    EXPECT_THROW(anvil::git_apply_selection(repo.workspace(), "f.txt", diff.hash, false,
                                            hunk_line_ids(diff, 0)),
                 ApiError);
}

TEST(Git, ReadsLogBlameAndShow) {
    if (!git_available()) GTEST_SKIP() << "git is not installed";
    GitRepo repo;
    anvil::test::write_file(repo.path() / "main.cpp", "int value = 1;\n");
    anvil::git_stage(repo.workspace(), {"main.cpp"});
    anvil::git_commit(repo.workspace(), "first");

    anvil::test::write_file(repo.path() / "main.cpp", "int value = 2;\n");
    anvil::git_stage(repo.workspace(), {"main.cpp"});
    anvil::git_commit(repo.workspace(), "second");

    const auto log = anvil::read_git_log(repo.workspace(), std::string(), 10);
    ASSERT_EQ(log.size(), 2U);
    EXPECT_EQ(log.front().subject, "second");
    EXPECT_EQ(log.front().hash.size(), 40U);

    const auto file_log = anvil::read_git_log(repo.workspace(), "main.cpp", 10);
    EXPECT_EQ(file_log.size(), 2U);

    const auto blame = anvil::read_git_blame(repo.workspace(), "main.cpp");
    ASSERT_EQ(blame.size(), 1U);
    EXPECT_EQ(blame.front().line, 1);
    EXPECT_EQ(blame.front().summary, "second");

    const std::string patch = anvil::read_git_show(repo.workspace(), log.front().hash);
    EXPECT_NE(patch.find("+int value = 2;"), std::string::npos);
    EXPECT_THROW(anvil::read_git_show(repo.workspace(), "--help"), ApiError);
}

TEST(Git, StashRoundTrip) {
    if (!git_available()) GTEST_SKIP() << "git is not installed";
    GitRepo repo;
    anvil::test::write_file(repo.path() / "main.cpp", "int main() {}\n");
    anvil::git_stage(repo.workspace(), {"main.cpp"});
    anvil::git_commit(repo.workspace(), "base");

    anvil::test::write_file(repo.path() / "main.cpp", "int main() { return 1; }\n");
    anvil::git_stash_push(repo.workspace(), "work in progress");
    EXPECT_TRUE(anvil::read_git_status(repo.workspace()).changes.empty());

    auto stashes = anvil::read_git_stash(repo.workspace());
    ASSERT_EQ(stashes.size(), 1U);
    EXPECT_EQ(stashes.front().message, "work in progress");

    anvil::git_stash_apply(repo.workspace(), 0, true);
    EXPECT_FALSE(anvil::read_git_status(repo.workspace()).changes.empty());
    EXPECT_TRUE(anvil::read_git_stash(repo.workspace()).empty());

    anvil::git_stash_push(repo.workspace(), "again");
    ASSERT_EQ(anvil::read_git_stash(repo.workspace()).size(), 1U);
    anvil::git_stash_drop(repo.workspace(), 0);
    EXPECT_TRUE(anvil::read_git_stash(repo.workspace()).empty());
}

TEST(Git, MergeConflictIsReportedAndAbortable) {
    if (!git_available()) GTEST_SKIP() << "git is not installed";
    GitRepo repo;
    anvil::test::write_file(repo.path() / "f.txt", "base\n");
    anvil::git_stage(repo.workspace(), {"f.txt"});
    anvil::git_commit(repo.workspace(), "base");
    const std::string base_branch = anvil::read_git_branches(repo.workspace()).current;

    anvil::git_switch_branch(repo.workspace(), "other", true);
    anvil::test::write_file(repo.path() / "f.txt", "other\n");
    anvil::git_stage(repo.workspace(), {"f.txt"});
    anvil::git_commit(repo.workspace(), "other");

    anvil::git_switch_branch(repo.workspace(), base_branch, false);
    anvil::test::write_file(repo.path() / "f.txt", "mine\n");
    anvil::git_stage(repo.workspace(), {"f.txt"});
    anvil::git_commit(repo.workspace(), "mine");

    const auto result = anvil::git_merge(repo.workspace(), "other");
    EXPECT_FALSE(result.ok);
    ASSERT_EQ(result.conflicts.size(), 1U);
    EXPECT_EQ(result.conflicts.front(), "f.txt");
    EXPECT_EQ(anvil::read_git_status(repo.workspace()).operation, "merge");

    anvil::git_abort(repo.workspace(), "merge");
    EXPECT_EQ(anvil::read_git_status(repo.workspace()).operation, "none");
}

TEST(Git, RemotesAndLocalNetworkOperations) {
    if (!git_available()) GTEST_SKIP() << "git is not installed";
    anvil::test::TempDir temp;
    const fs::path origin = temp.path() / "origin.git";
    git_cli(temp.path(), {"init", "--bare", "-q", origin.string()});

    const fs::path clone_dir = temp.path() / "clone";
    const auto cloned = anvil::git_clone("file://" + origin.string(), clone_dir.string(), "");
    (void)cloned;
    EXPECT_TRUE(fs::exists(clone_dir / ".git"));

    Workspace workspace;
    workspace.open(clone_dir);
    git_cli(clone_dir, {"config", "user.name", "Anvil Test"});
    git_cli(clone_dir, {"config", "user.email", "anvil@example.invalid"});
    anvil::test::write_file(clone_dir / "readme.md", "hello\n");
    anvil::git_stage(workspace, {"readme.md"});
    anvil::git_commit(workspace, "first");

    const auto remotes = anvil::read_git_remotes(workspace);
    ASSERT_FALSE(remotes.empty());
    EXPECT_EQ(remotes.front().name, "origin");

    anvil::git_remote_add(workspace, "upstream", "file://" + origin.string());
    EXPECT_EQ(anvil::read_git_remotes(workspace).size(), 2U);
    anvil::git_remote_remove(workspace, "upstream");
    EXPECT_EQ(anvil::read_git_remotes(workspace).size(), 1U);

    const auto pushed = anvil::git_push(workspace, "origin", "HEAD:refs/heads/main", false);
    (void)pushed;
    const auto fetched = anvil::git_fetch(workspace, "origin", "");
    (void)fetched;
}

TEST(Git, ReadsBothSidesOfADiff) {
    if (!git_available()) GTEST_SKIP() << "git is not installed";
    GitRepo repo;
    anvil::test::write_file(repo.path() / "f.txt", "committed\n");
    anvil::git_stage(repo.workspace(), {"f.txt"});
    anvil::git_commit(repo.workspace(), "base");
    anvil::test::write_file(repo.path() / "f.txt", "staged\n");
    anvil::git_stage(repo.workspace(), {"f.txt"});
    anvil::test::write_file(repo.path() / "f.txt", "worktree\n");

    const auto head = anvil::read_git_file_content(repo.workspace(), "f.txt", "head");
    EXPECT_TRUE(head.exists);
    EXPECT_EQ(head.text, "committed\n");
    const auto index = anvil::read_git_file_content(repo.workspace(), "f.txt", "index");
    EXPECT_TRUE(index.exists);
    EXPECT_EQ(index.text, "staged\n");

    // An untracked file has no committed side; that is an empty added file.
    anvil::test::write_file(repo.path() / "new.txt", "new\n");
    const auto missing = anvil::read_git_file_content(repo.workspace(), "new.txt", "head");
    EXPECT_FALSE(missing.exists);
    EXPECT_TRUE(missing.text.empty());

    EXPECT_THROW(anvil::read_git_file_content(repo.workspace(), "f.txt", "worktree"),
                 ApiError);
}
