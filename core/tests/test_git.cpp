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
