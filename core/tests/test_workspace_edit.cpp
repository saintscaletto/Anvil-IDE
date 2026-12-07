#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "anvil/lsp/workspace_edit.hpp"
#include "anvil/util/fs_util.hpp"
#include "test_util.hpp"

namespace {

using anvil::ApiError;
using anvil::Workspace;
using anvil::workspace_edit::TextEdit;

class TempWorkspace {
public:
    TempWorkspace() { workspace_.open(temp_.path()); }
    [[nodiscard]] const Workspace& workspace() const { return workspace_; }
    [[nodiscard]] anvil::test::TempDir& temp() { return temp_; }

private:
    anvil::test::TempDir temp_;
    Workspace workspace_;
};

TextEdit make_edit(int line, int start, std::string text) {
    TextEdit edit;
    edit.start_line = line;
    edit.start_character = start;
    edit.end_line = line;
    edit.end_character = start + static_cast<int>(text.size());
    edit.new_text = "renamed";
    return edit;
}

}  // namespace

TEST(WorkspaceEdit, PreviewListsChangedLines) {
    TempWorkspace temp;
    anvil::test::write_file(temp.temp().path() / "a.cpp", "int value = 1;\nint other = 2;\n");
    anvil::Json changes = anvil::Json::array();
    changes.push_back(anvil::Json{{"path", "a.cpp"},
                                  {"edits", anvil::Json::array({anvil::Json{
                                                {"range",
                                                 {{"start", {{"line", 0}, {"character", 4}}},
                                                  {"end", {{"line", 0}, {"character", 9}}}}},
                                                {"newText", "renamed"}}})}});

    const auto previews = anvil::workspace_edit::preview(temp.workspace(), changes);
    ASSERT_EQ(previews.size(), 1U);
    EXPECT_EQ(previews.front().path, "a.cpp");
    EXPECT_EQ(previews.front().edit_count, 1);
    ASSERT_EQ(previews.front().lines.size(), 1U);
    EXPECT_EQ(previews.front().lines.front().line, 1);
    EXPECT_EQ(previews.front().lines.front().after, "int renamed = 1;");
    EXPECT_GT(previews.front().mtime_ms, 0);
}

TEST(WorkspaceEdit, ApplyRewritesEveryFile) {
    TempWorkspace temp;
    anvil::test::write_file(temp.temp().path() / "a.cpp", "int value = 1;\n");
    anvil::test::write_file(temp.temp().path() / "b.cpp", "value += 2;\n");

    auto mtime_of = [&](const char* name) {
        return anvil::fsutil::stat_path(temp.temp().path() / name).mtime_ms;
    };
    std::vector<anvil::workspace_edit::FileEdit> files;
    files.push_back(anvil::workspace_edit::FileEdit{
        "a.cpp", mtime_of("a.cpp"), {make_edit(0, 4, "value")}});
    files.push_back(anvil::workspace_edit::FileEdit{
        "b.cpp", mtime_of("b.cpp"), {make_edit(0, 0, "value")}});

    const anvil::Json result = anvil::workspace_edit::apply(temp.workspace(), files);
    EXPECT_EQ(result["written"].size(), 2U);
    EXPECT_EQ(anvil::test::read_file(temp.temp().path() / "a.cpp"), "int renamed = 1;\n");
    EXPECT_EQ(anvil::test::read_file(temp.temp().path() / "b.cpp"), "renamed += 2;\n");
}

TEST(WorkspaceEdit, StaleFileAbortsBeforeAnyWrite) {
    TempWorkspace temp;
    anvil::test::write_file(temp.temp().path() / "a.cpp", "int value = 1;\n");
    anvil::test::write_file(temp.temp().path() / "b.cpp", "value += 2;\n");
    anvil::test::write_file(temp.temp().path() / "b.cpp", "value += 3;\n");
    const auto stale = anvil::fsutil::stat_path(temp.temp().path() / "b.cpp").mtime_ms -
                       10'000;

    std::vector<anvil::workspace_edit::FileEdit> files;
    files.push_back(anvil::workspace_edit::FileEdit{
        "a.cpp", anvil::fsutil::stat_path(temp.temp().path() / "a.cpp").mtime_ms,
        {make_edit(0, 4, "value")}});
    files.push_back(anvil::workspace_edit::FileEdit{"b.cpp", stale,
                                                     {make_edit(0, 0, "value")}});

    EXPECT_THROW(anvil::workspace_edit::apply(temp.workspace(), files), ApiError);
    // The first file must be untouched: nothing is written when any file is stale.
    EXPECT_EQ(anvil::test::read_file(temp.temp().path() / "a.cpp"),
              "int value = 1;\n");
}

TEST(WorkspaceEdit, RejectsEscapingPathsAndOverlaps) {
    TempWorkspace temp;
    anvil::test::write_file(temp.temp().path() / "a.cpp", "int value = 1;\n");
    anvil::Json changes = anvil::Json::array();
    changes.push_back(anvil::Json{{"path", "../outside.cpp"},
                                  {"edits", anvil::Json::array({anvil::Json{
                                                {"range",
                                                 {{"start", {{"line", 0}, {"character", 0}}},
                                                  {"end", {{"line", 0}, {"character", 3}}}}},
                                                {"newText", "x"}}})}});
    EXPECT_THROW(anvil::workspace_edit::preview(temp.workspace(), changes), ApiError);

    std::vector<TextEdit> overlapping{
        TextEdit{0, 0, 0, 5, "aaaa"},
        TextEdit{0, 3, 0, 8, "bbbb"},
    };
    std::vector<anvil::workspace_edit::FileEdit> files;
    files.push_back(anvil::workspace_edit::FileEdit{
        "a.cpp", anvil::fsutil::stat_path(temp.temp().path() / "a.cpp").mtime_ms,
        overlapping});
    EXPECT_THROW(anvil::workspace_edit::apply(temp.workspace(), files), ApiError);
    EXPECT_EQ(anvil::test::read_file(temp.temp().path() / "a.cpp"), "int value = 1;\n");
}

TEST(WorkspaceEdit, Utf16PositionsAndMultiLineEdits) {
    TempWorkspace temp;
    // "// é 😀": the emoji is four bytes but two UTF-16 code units, so a
    // position of 7 is the end of the line and 5 is the start of the emoji.
    anvil::test::write_file(temp.temp().path() / "u.cpp",
                            "// é 😀\nint a;\nint b;\n");

    anvil::Json single = anvil::Json::array();
    single.push_back(anvil::Json{{"path", "u.cpp"},
                                 {"edits", anvil::Json::array({anvil::Json{
                                               {"range",
                                                {{"start", {{"line", 0}, {"character", 5}}},
                                                 {"end", {{"line", 0}, {"character", 7}}}}},
                                               {"newText", "ok"}}})}});
    auto previews = anvil::workspace_edit::preview(temp.workspace(), single);
    ASSERT_EQ(previews.size(), 1U);
    ASSERT_FALSE(previews.front().lines.empty());
    EXPECT_EQ(previews.front().lines.front().after, "// é ok");

    anvil::Json multi = anvil::Json::array();
    multi.push_back(anvil::Json{{"path", "u.cpp"},
                                {"edits", anvil::Json::array({anvil::Json{
                                              {"range",
                                               {{"start", {{"line", 0}, {"character", 3}}},
                                                {"end", {{"line", 2}, {"character", 0}}}}},
                                              {"newText", "replaced"}}})}});
    previews = anvil::workspace_edit::preview(temp.workspace(), multi);
    ASSERT_EQ(previews.size(), 1U);
    ASSERT_FALSE(previews.front().lines.empty());
    // LSP semantics: the range (0,3)-(2,0) replaces everything from after
    // "// " up to the start of line 2, so the tail of that line follows the
    // replacement text directly.
    EXPECT_EQ(previews.front().lines.front().after, "// replacedint b;");
}
