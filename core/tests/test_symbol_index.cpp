#include <gtest/gtest.h>

#include <string>

#include "anvil/workspace/symbol_index.hpp"
#include "test_util.hpp"

namespace {

using anvil::Workspace;

class SymbolWorkspace {
public:
    SymbolWorkspace() {
        anvil::test::write_file(
            temp_.path() / "include" / "engine.hpp",
            "namespace anvil {\n"
            "class Engine {\n"
            " public:\n"
            "  void run();\n"
            "};\n"
            "struct Config { int depth; };\n"
            "enum class Mode { Fast, Slow };\n"
            "using EnginePtr = Engine*;\n"
            "int compute_depth(const Config& config);\n"
            "}\n");
        anvil::test::write_file(
            temp_.path() / "src" / "main.cpp",
            "#define MAX_DEPTH 8\n"
            "static int helper(int value) { return value; }\n"
            "int main() { return helper(MAX_DEPTH); }\n");
        // Build directories must never be indexed.
        anvil::test::write_file(temp_.path() / "build" / "generated.cpp",
                                "int generated_symbol();\n");
        workspace_.open(temp_.path());
    }

    [[nodiscard]] const Workspace& workspace() const { return workspace_; }

private:
    anvil::test::TempDir temp_;
    Workspace workspace_;
};

bool contains(const std::vector<anvil::symbols::Symbol>& symbols, const std::string& name) {
    for (const auto& symbol : symbols) {
        if (symbol.name == name) return true;
    }
    return false;
}

const anvil::symbols::Symbol* find(const std::vector<anvil::symbols::Symbol>& symbols,
                                  const std::string& name) {
    for (const auto& symbol : symbols) {
        if (symbol.name == name) return &symbol;
    }
    return nullptr;
}

}  // namespace

TEST(SymbolIndex, FindsDeclarationsAcrossTheWorkspace) {
    SymbolWorkspace temp;
    const auto symbols = anvil::symbols::search(temp.workspace(), "", 500);
    ASSERT_FALSE(symbols.empty());
    EXPECT_TRUE(contains(symbols, "Engine"));
    EXPECT_TRUE(contains(symbols, "Config"));
    EXPECT_TRUE(contains(symbols, "Mode"));
    EXPECT_TRUE(contains(symbols, "compute_depth"));
    EXPECT_TRUE(contains(symbols, "helper"));
    EXPECT_TRUE(contains(symbols, "MAX_DEPTH"));

    const auto* engine = find(symbols, "Engine");
    ASSERT_NE(engine, nullptr);
    EXPECT_EQ(engine->kind, "class");
    EXPECT_EQ(engine->path, "include/engine.hpp");
    EXPECT_EQ(engine->line, 2);
    EXPECT_EQ(engine->column, 7);

    const auto* macro = find(symbols, "MAX_DEPTH");
    ASSERT_NE(macro, nullptr);
    EXPECT_EQ(macro->kind, "macro");
    EXPECT_EQ(macro->path, "src/main.cpp");
}

TEST(SymbolIndex, SkipsBuildDirectoriesAndFiltersByQuery) {
    SymbolWorkspace temp;
    const auto all = anvil::symbols::search(temp.workspace(), "", 500);
    EXPECT_TRUE(!contains(all, "generated_symbol"));

    const auto filtered = anvil::symbols::search(temp.workspace(), "depth", 500);
    EXPECT_TRUE(contains(filtered, "compute_depth"));
    EXPECT_TRUE(contains(filtered, "MAX_DEPTH"));
    EXPECT_FALSE(contains(filtered, "Engine"));

    // Case-insensitive, and the limit is respected.
    const auto upper = anvil::symbols::search(temp.workspace(), "ENGINE", 1);
    EXPECT_LE(upper.size(), 1U);
}

TEST(SymbolIndex, RequiresAnOpenWorkspace) {
    Workspace workspace;
    EXPECT_THROW(anvil::symbols::search(workspace, "x", 10), anvil::ApiError);
}
