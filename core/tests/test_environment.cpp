#include <gtest/gtest.h>

#include <unistd.h>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include "anvil/environment.hpp"
#include "test_util.hpp"

namespace {

using anvil::environment::IncludePolicy;
namespace env = anvil::environment;
namespace fs = std::filesystem;

bool contains(const std::vector<std::string>& values, const std::string& needle) {
    return std::find(values.begin(), values.end(), needle) != values.end();
}

std::string home_dir() {
    const char* home = std::getenv("HOME");
    return home == nullptr ? std::string() : std::string(home);
}

TEST(Environment, SplitsCommandLines) {
    const auto simple = env::split_command_line("/usr/bin/c++ -I/a -std=c++20 -c x.cpp");
    ASSERT_EQ(simple.size(), 5U);
    EXPECT_EQ(simple[0], "/usr/bin/c++");
    EXPECT_EQ(simple[1], "-I/a");

    const auto quoted = env::split_command_line(R"(/usr/bin/c++ -DVALUE="a b" -I'/a b' x.cpp)");
    ASSERT_EQ(quoted.size(), 4U);
    EXPECT_EQ(quoted[1], "-DVALUE=a b");
    EXPECT_EQ(quoted[2], "-I/a b");
}

TEST(Environment, LoadsAndNormalisesCompileCommands) {
    anvil::test::TempDir temp;
    const auto project = temp.path() / "project";
    anvil::test::write_file(project / "src" / "main.cpp", "int main() {}\n");
    anvil::test::write_file(
        project / "compile_commands.json",
        R"([{"directory":")" + project.string() +
            R"(","file":"src/main.cpp","arguments":["/usr/bin/c++","-Iinclude","-c","src/main.cpp"]},
               {"directory":")" + project.string() +
            R"(","file":"src/other.cpp","command":"/usr/bin/c++ -isystem /opt/sdk/include -c src/other.cpp"}])");

    const auto entries = env::load_compile_commands(project / "compile_commands.json");
    ASSERT_EQ(entries.size(), 2U);
    EXPECT_EQ(entries[0].file, (project / "src" / "main.cpp").lexically_normal().string());
    EXPECT_EQ(entries[0].directory, project.lexically_normal().string());
    ASSERT_EQ(entries[1].arguments.size(), 5U);
    EXPECT_EQ(entries[1].arguments[1], "-isystem");
}

TEST(Environment, RejectsMalformedDatabases) {
    anvil::test::TempDir temp;
    anvil::test::write_file(temp.path() / "compile_commands.json", R"({"not":"an array"})");
    EXPECT_TRUE(env::load_compile_commands(temp.path() / "compile_commands.json").empty());
    anvil::test::write_file(temp.path() / "broken.json", "{");
    EXPECT_TRUE(env::load_compile_commands(temp.path() / "broken.json").empty());
}

TEST(Environment, ExtractsIncludeRoots) {
    anvil::test::TempDir temp;
    const auto include = temp.path() / "include";
    const auto system = temp.path() / "system";
    std::filesystem::create_directories(include);
    std::filesystem::create_directories(system);

    env::CompileCommandEntry entry;
    entry.directory = temp.path().string();
    entry.file = (temp.path() / "main.cpp").string();
    entry.arguments = {"/usr/bin/c++", "-I", "include",        "-isystem", system.string(),
                       "-Irelative",   "-std=c++20"};

    const auto roots = env::extract_include_roots({entry});
    EXPECT_TRUE(contains(roots, include.string()));
    EXPECT_TRUE(contains(roots, system.string()));
    // A missing directory is skipped rather than mounted.
    EXPECT_FALSE(contains(roots, (temp.path() / "relative").string()));
}

TEST(Environment, DiscoversBuildLayouts) {
    anvil::test::TempDir temp;
    const auto project = temp.path() / "project";
    anvil::test::write_file(project / "compile_commands.json", "[]");
    anvil::test::write_file(project / "build" / "compile_commands.json", "[]");
    anvil::test::write_file(project / "build" / "pkg_a" / "compile_commands.json", "[]");
    anvil::test::write_file(project / "build" / "pkg_b" / "compile_commands.json", "[]");

    const auto found = env::discover_compile_commands(project);
    EXPECT_EQ(found.size(), 4U);
}

TEST(Environment, ClassifiesIncludeRoots) {
    anvil::test::TempDir temp;
    const auto workspace = temp.path() / "workspace";
    const auto cache = temp.path() / "cache";
    const auto inside = workspace / "include";
    std::filesystem::create_directories(inside);
    std::filesystem::create_directories(cache);

    EXPECT_EQ(env::classify_include_root(inside, workspace, cache), IncludePolicy::skip);
    EXPECT_EQ(env::classify_include_root(cache, workspace, cache), IncludePolicy::skip);
    EXPECT_EQ(env::classify_include_root("/usr/include", workspace, cache),
              IncludePolicy::skip);
    EXPECT_EQ(env::classify_include_root("/opt", workspace, cache),
              IncludePolicy::automatic);
    EXPECT_EQ(env::classify_include_root("/usr/local/include", workspace, cache),
              IncludePolicy::automatic);

    const std::string home = home_dir();
    if (!home.empty()) {
        EXPECT_EQ(env::classify_include_root(home, workspace, cache), IncludePolicy::pending);
        const fs::path sensitive = fs::path(home) / ".ssh";
        if (fs::is_directory(sensitive)) {
            EXPECT_EQ(env::classify_include_root(sensitive, workspace, cache),
                      IncludePolicy::skip);
        }
    }
    // A random non-system directory must not be mounted automatically.
    EXPECT_EQ(env::classify_include_root(temp.path(), workspace, cache),
              IncludePolicy::pending);
}

TEST(Environment, SensitivePaths) {
    EXPECT_TRUE(env::is_sensitive_path("/home/user/.ssh"));
    EXPECT_TRUE(env::is_sensitive_path("/home/user/.ssh/id_ed25519"));
    EXPECT_TRUE(env::is_sensitive_path("/home/user/.gnupg"));
    EXPECT_TRUE(env::is_sensitive_path("/home/user/.local/share/keyrings"));
    EXPECT_TRUE(env::is_sensitive_path("/home/user/.aws"));
    EXPECT_FALSE(env::is_sensitive_path("/home/user/deps/include"));
    EXPECT_FALSE(env::is_sensitive_path("/opt/sdk/include"));
    EXPECT_FALSE(env::is_sensitive_path("/usr/include"));
}

TEST(Environment, MountPolicy) {
    anvil::test::TempDir temp;
    const auto workspace = temp.path() / "workspace";
    const auto cache = temp.path() / "cache";
    const auto deps = temp.path() / "deps";
    std::filesystem::create_directories(workspace);
    std::filesystem::create_directories(cache);
    std::filesystem::create_directories(deps);
    std::filesystem::create_directories(deps / ".ssh");

    // Configured roots may be mounted anywhere that is not reserved.
    EXPECT_TRUE(env::is_mountable_include_root(deps, true, workspace, cache));
    EXPECT_FALSE(env::is_mountable_include_root(deps / ".ssh", true, workspace, cache));
    EXPECT_FALSE(env::is_mountable_include_root(workspace, true, workspace, cache));
    EXPECT_FALSE(env::is_mountable_include_root(cache, true, workspace, cache));
    EXPECT_FALSE(env::is_mountable_include_root("/etc", true, workspace, cache));
    EXPECT_FALSE(env::is_mountable_include_root("/root", true, workspace, cache));

    // Automatic roots are limited to trusted prefixes and safe home dirs.
    EXPECT_FALSE(env::is_mountable_include_root(deps, false, workspace, cache));
    EXPECT_TRUE(env::is_mountable_include_root("/opt", false, workspace, cache));
}

TEST(Environment, ResolvesIncludeRootsFromDatabase) {
    anvil::test::TempDir temp;
    const auto project = temp.path() / "project";
    const auto cache = temp.path() / "cache";
    const auto include = project / "include";
    std::filesystem::create_directories(include);
    std::filesystem::create_directories(cache);
    anvil::test::write_file(project / "main.cpp", "int main() {}\n");
    anvil::test::write_file(
        project / "compile_commands.json",
        R"([{"directory":")" + project.string() + R"(","file":"main.cpp",
            "arguments":["/usr/bin/c++","-Iinclude","-c","main.cpp"]}])");

    const auto resolution = env::resolve(project, cache, {});
    ASSERT_FALSE(resolution.compile_commands_dir.empty());
    EXPECT_EQ(resolution.entry_count, 1U);
    EXPECT_TRUE(std::filesystem::is_regular_file(
        resolution.compile_commands_dir / "compile_commands.json"));
    // An include directory inside the workspace is already mounted.
    EXPECT_TRUE(resolution.automatic_include_roots.empty());
    EXPECT_TRUE(resolution.pending_include_roots.empty());
}

TEST(Environment, PassesThroughSingleWorkspaceDatabase) {
    anvil::test::TempDir temp;
    const auto project = temp.path() / "project";
    const auto cache = temp.path() / "cache";
    std::filesystem::create_directories(project / "build");
    std::filesystem::create_directories(cache);
    anvil::test::write_file(project / "main.cpp", "int main() {}\n");
    anvil::test::write_file(
        project / "build" / "compile_commands.json",
        R"([{"directory":")" + project.string() + R"(","file":"main.cpp",
            "arguments":["/usr/bin/c++","-c","main.cpp"]}])");

    const auto resolution = env::resolve(project, cache, {});
    // One database inside the workspace is handed to clangd unchanged.
    EXPECT_EQ(resolution.compile_commands_dir,
              std::filesystem::canonical(project / "build"));
    EXPECT_EQ(resolution.entry_count, 1U);
}

TEST(Environment, MergesDatabaseFromOutsideTheWorkspace) {
    anvil::test::TempDir temp;
    const auto project = temp.path() / "project";
    const auto external = temp.path() / "external-build";
    const auto cache = temp.path() / "cache";
    std::filesystem::create_directories(project / "src");
    std::filesystem::create_directories(external);
    std::filesystem::create_directories(cache);
    anvil::test::write_file(project / "src" / "main.cpp", "int main() {}\n");
    anvil::test::write_file(
        external / "compile_commands.json",
        R"([{"directory":")" + external.string() + R"(","file":")" +
            (project / "src" / "main.cpp").string() +
            R"(","arguments":["/usr/bin/c++","-Iinclude","-c","main.cpp"]}])");

    // Without the setting: nothing is found inside the workspace.
    const auto none = env::resolve(project, cache / "a", {});
    EXPECT_TRUE(none.compile_commands_dir.empty());

    // With an explicit path the database is merged into the mounted cache,
    // never passed through from an unmounted directory.
    const auto resolution =
        env::resolve(project, cache / "b", {}, (external / "compile_commands.json").string());
    EXPECT_EQ(resolution.compile_commands_dir, std::filesystem::canonical(cache / "b"));
    EXPECT_EQ(resolution.entry_count, 1U);
}

TEST(Environment, UsesLargeCompileDatabases) {
    anvil::test::TempDir temp;
    const auto project = temp.path() / "project";
    const auto cache = temp.path() / "cache";
    std::filesystem::create_directories(project / "build");
    std::filesystem::create_directories(cache);
    anvil::test::write_file(project / "main.cpp", "int main() {}\n");

    // Larger than the old 8 MiB cap: real colcon workspaces exceed it.
    std::string database = "[";
    for (int index = 0; index < 80000; ++index) {
        if (index != 0) database += ",";
        database += R"({"directory":")" + project.string() + R"(","file":")" +
                    (project / ("file_" + std::to_string(index) + ".cpp")).string() +
                    R"(","arguments":["/usr/bin/c++","-DPADDING_LONG_MACRO_NAME=1","-c","x.cpp"]})";
    }
    database += "]";
    ASSERT_GT(database.size(), 9U * 1024U * 1024U);
    anvil::test::write_file(project / "build" / "compile_commands.json", database);

    const auto resolution = env::resolve(project, cache, {});
    EXPECT_FALSE(resolution.compile_commands_dir.empty());
    EXPECT_GT(resolution.entry_count, 1000U);
}

TEST(Environment, ValidatesPathsAndDrivers) {
    std::string reason;
    EXPECT_TRUE(env::is_valid_include_path("/opt/sdk/include", &reason));
    EXPECT_FALSE(env::is_valid_include_path("relative/path", &reason));
    EXPECT_FALSE(env::is_valid_include_path("/", &reason));
    EXPECT_FALSE(env::is_valid_include_path(std::string("/opt/") + std::string(1, '\0'),
                                            &reason));

    EXPECT_TRUE(env::is_valid_query_driver("", &reason));
    EXPECT_TRUE(env::is_valid_query_driver("/usr/bin/c++", &reason));
    EXPECT_FALSE(env::is_valid_query_driver("/usr/bin/notacompiler", &reason));
    EXPECT_FALSE(env::is_valid_query_driver("/etc/passwd", &reason));

    // Debian and Ubuntu name the real compiler with a target triplet, and
    // `/usr/bin/c++` canonicalises to exactly that. Rejecting the triplet form
    // meant no --query-driver reached clangd, and a clangd older than the
    // installed GCC then found no C++ standard headers at all (BUG-018).
    // These are name checks: `/usr/bin` exists on every supported system, the
    // executables themselves need not.
    for (const char* name : {"/usr/bin/x86_64-linux-gnu-g++-15",
                             "/usr/bin/x86_64-linux-gnu-g++",
                             "/usr/bin/x86_64-linux-gnu-gcc-13",
                             "/usr/bin/aarch64-linux-gnu-g++",
                             "/usr/bin/x86_64-w64-mingw32-g++",
                             "/usr/bin/clang++-18"}) {
        EXPECT_TRUE(env::is_valid_query_driver(name, &reason)) << name;
    }
    // The triplet allowance must not turn a path into a compiler name.
    for (const char* name : {"/usr/bin/g++-extra", "/usr/bin/x86_64..linux-g++",
                             "/usr/bin/gcc--15", "/usr/bin/g++_15"}) {
        EXPECT_FALSE(env::is_valid_query_driver(name, &reason)) << name;
    }
}

TEST(Environment, ExtractsOnlyTrustedQueryDrivers) {
    // The compile database is project content: a driver taken from it is
    // executed by clangd, so only system directories may contribute one.
    // `/usr/bin/c++` exists on every supported system; on Debian-family
    // systems resolving it yields a triplet-prefixed name, which is exactly
    // the case that used to be dropped (BUG-018).
    std::vector<env::CompileCommandEntry> entries;

    env::CompileCommandEntry direct;
    direct.directory = "/tmp";
    direct.arguments = {"/usr/bin/c++", "-c", "a.cpp"};
    entries.push_back(direct);

    // The same compiler through a different path deduplicates to one entry.
    env::CompileCommandEntry alias;
    alias.directory = "/tmp";
    alias.arguments = {"/usr/bin/c++", "-c", "b.cpp"};
    entries.push_back(alias);

    env::CompileCommandEntry from_project;
    from_project.directory = "/tmp";
    from_project.arguments = {"/tmp/build/g++", "-c", "c.cpp"};
    entries.push_back(from_project);

    env::CompileCommandEntry not_a_compiler;
    not_a_compiler.directory = "/tmp";
    not_a_compiler.arguments = {"/usr/bin/ld", "-c", "d.cpp"};
    entries.push_back(not_a_compiler);

    const auto drivers = env::extract_query_drivers(entries);
    ASSERT_EQ(drivers.size(), 1U);
    EXPECT_NE(drivers.front().find("/usr/bin/"), std::string::npos) << drivers.front();
    EXPECT_EQ(drivers.front().find("/tmp/"), std::string::npos) << drivers.front();
}

}  // namespace
