#pragma once

#include <string>
#include <vector>

#include "anvil/error.hpp"
#include "anvil/workspace/workspace.hpp"

namespace anvil::workspace_edit {

// A rename is a WorkspaceEdit: several files, each with several text ranges.
// The preview and the apply step are separate IPC calls so the user sees the
// exact result first, and the apply step re-checks every range against the
// file as it is on disk now.
//
// Nothing here trusts the UI: paths go through the workspace jail, ranges are
// validated against the real text, overlapping edits are refused, and each
// write uses the atomic temp-file + rename path with an mtime check.

struct TextEdit {
    int start_line = 0;       // 0-based
    int start_character = 0;  // 0-based, UTF-16 code units as in LSP
    int end_line = 0;
    int end_character = 0;
    std::string new_text;
};

struct FileEdit {
    std::string path;
    std::int64_t expected_mtime_ms = 0;
    std::vector<TextEdit> edits;
};

struct PreviewLine {
    int line = 0;  // 1-based for display
    std::string before;
    std::string after;
};

struct FilePreview {
    std::string path;
    std::int64_t mtime_ms = 0;
    int edit_count = 0;
    std::vector<PreviewLine> lines;
    std::vector<TextEdit> edits;
};

// Turns the normalised LSP {changes:[{path, edits}]} payload into a preview.
// A file that cannot be read as UTF-8 text is reported as an error instead of
// being silently skipped, because a partial rename is worse than none.
std::vector<FilePreview> preview(const Workspace& workspace, const Json& changes);

// Applies every file edit. All files are validated and rendered in memory
// first; only then are they written. A mtime mismatch or an out-of-range edit
// aborts before anything is written, so the workspace is never half-renamed.
Json apply(const Workspace& workspace, const std::vector<FileEdit>& files);

// Parses the IPC payload; throws on anything malformed.
std::vector<FileEdit> parse_files(const Json& params);

}  // namespace anvil::workspace_edit
