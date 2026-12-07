#include "anvil/lsp/workspace_edit.hpp"

#include <algorithm>
#include <cstdint>
#include <utility>

#include "anvil/util/fs_util.hpp"
#include "anvil/util/log.hpp"
#include "anvil/util/strings.hpp"

namespace anvil::workspace_edit {
namespace {

constexpr std::size_t kMaxFileBytes = 4U * 1024U * 1024U;
constexpr std::size_t kMaxFiles = 500;
constexpr std::size_t kMaxEditsPerFile = 5000;

struct Document {
    std::vector<std::string> lines;  // without the newline
    bool trailing_newline = false;
};

Document split_lines(const std::string& text) {
    Document document;
    std::size_t start = 0;
    while (start < text.size()) {
        const std::size_t end = text.find('\n', start);
        if (end == std::string::npos) {
            document.lines.push_back(text.substr(start));
            break;
        }
        std::string line = text.substr(start, end - start);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        document.lines.push_back(std::move(line));
        start = end + 1;
        if (start == text.size()) document.trailing_newline = true;
    }
    if (text.empty()) document.trailing_newline = false;
    return document;
}

std::string join_lines(const Document& document) {
    std::string text;
    for (std::size_t index = 0; index < document.lines.size(); ++index) {
        text += document.lines[index];
        if (index + 1 < document.lines.size() || document.trailing_newline) text += '\n';
    }
    return text;
}

// LSP positions count UTF-16 code units. Converting to a byte offset here keeps
// the rest of the code byte-oriented, which is what the file write needs.
std::size_t byte_offset_for(const std::string& line, int character) {
    std::size_t units = 0;
    for (std::size_t index = 0; index < line.size();) {
        if (units >= static_cast<std::size_t>(character)) return index;
        const unsigned char byte = static_cast<unsigned char>(line[index]);
        std::size_t width = 1;
        if ((byte & 0x80) == 0) {
            width = 1;
            units += 1;
        } else if ((byte & 0xE0) == 0xC0) {
            width = 2;
            units += 1;
        } else if ((byte & 0xF0) == 0xE0) {
            width = 3;
            units += 1;
        } else if ((byte & 0xF8) == 0xF0) {
            width = 4;
            units += 2;  // outside the BMP: two UTF-16 code units
        } else {
            return index;
        }
        index += width;
    }
    return line.size();
}

void validate_edit(const TextEdit& edit, std::size_t line_count) {
    if (edit.start_line < 0 || edit.end_line < 0) {
        throw ApiError(ErrorCode::InvalidParams, "Rename edit has a negative line");
    }
    if (static_cast<std::size_t>(edit.end_line) >= line_count &&
        !(static_cast<std::size_t>(edit.end_line) == line_count &&
          edit.end_character == 0)) {
        throw ApiError(ErrorCode::InvalidParams, "Rename edit is outside the file");
    }
    if (edit.start_line > edit.end_line ||
        (edit.start_line == edit.end_line && edit.start_character > edit.end_character)) {
        throw ApiError(ErrorCode::InvalidParams, "Rename edit range is inverted");
    }
    if (edit.new_text.size() > 4096 || edit.new_text.find('\0') != std::string::npos) {
        throw ApiError(ErrorCode::InvalidParams, "Rename edit text is invalid");
    }
}

// Applies edits in reverse document order so earlier offsets stay valid.
std::string render(const std::string& original, const std::vector<TextEdit>& edits) {
    Document document = split_lines(original);
    std::vector<TextEdit> ordered = edits;
    std::sort(ordered.begin(), ordered.end(), [](const TextEdit& a, const TextEdit& b) {
        if (a.start_line != b.start_line) return a.start_line > b.start_line;
        return a.start_character > b.start_character;
    });

    // Overlap check: two edits may not touch the same text.
    for (std::size_t index = 1; index < ordered.size(); ++index) {
        const TextEdit& later = ordered[index - 1];
        const TextEdit& earlier = ordered[index];
        if (earlier.end_line > later.start_line ||
            (earlier.end_line == later.start_line &&
             earlier.end_character > later.start_character)) {
            throw ApiError(ErrorCode::Conflict, "Rename edits overlap");
        }
    }

    for (const auto& edit : ordered) {
        validate_edit(edit, document.lines.size());
        if (edit.start_line == edit.end_line &&
            static_cast<std::size_t>(edit.start_line) == document.lines.size()) {
            // Insertion past the last line: only possible for an empty file.
            document.lines.push_back(edit.new_text);
            continue;
        }
        std::string& line = document.lines[static_cast<std::size_t>(edit.start_line)];
        const std::size_t start = byte_offset_for(line, edit.start_character);
        std::size_t end = start;
        if (edit.end_line == edit.start_line) {
            end = byte_offset_for(line, edit.end_character);
        } else {
            // Multi-line edit: the replacement swallows the intermediate lines.
            std::string tail;
            const std::string& last = document.lines[static_cast<std::size_t>(edit.end_line)];
            tail = last.substr(byte_offset_for(last, edit.end_character));
            document.lines.erase(
                document.lines.begin() + edit.start_line + 1,
                document.lines.begin() + edit.end_line + 1);
            end = line.size();
            line = line.substr(0, start) + edit.new_text + tail;
            continue;
        }
        line = line.substr(0, start) + edit.new_text + line.substr(end);
    }
    return join_lines(document);
}

FilePreview build_preview(const Workspace& workspace, const std::string& path,
                          const Json& edits) {
    FilePreview preview;
    preview.path = path;
    const auto absolute = workspace.resolve(path);
    const auto stat = fsutil::stat_path(absolute);
    preview.mtime_ms = stat.mtime_ms;
    const std::string original = fsutil::read_text_file(absolute, kMaxFileBytes);

    std::vector<TextEdit> parsed;
    if (!edits.is_array()) {
        throw ApiError(ErrorCode::InvalidParams, "Rename edits must be an array");
    }
    if (edits.size() > kMaxEditsPerFile) {
        throw ApiError(ErrorCode::PayloadTooLarge, "Too many edits in one file");
    }
    for (const auto& item : edits) {
        if (!item.is_object() || !item.contains("range") || !item.contains("newText") ||
            !item["newText"].is_string()) {
            throw ApiError(ErrorCode::InvalidParams, "Malformed rename edit");
        }
        const auto& range = item["range"];
        if (!range.is_object() || !range.contains("start") || !range.contains("end")) {
            throw ApiError(ErrorCode::InvalidParams, "Malformed rename range");
        }
        auto position = [](const Json& value, int* line, int* character) {
            if (!value.is_object() || !value.contains("line") ||
                !value.contains("character") || !value["line"].is_number_integer() ||
                !value["character"].is_number_integer()) {
                throw ApiError(ErrorCode::InvalidParams, "Malformed rename position");
            }
            *line = value["line"].get<int>();
            *character = value["character"].get<int>();
        };
        TextEdit edit;
        position(range["start"], &edit.start_line, &edit.start_character);
        position(range["end"], &edit.end_line, &edit.end_character);
        edit.new_text = item["newText"].get<std::string>();
        parsed.push_back(std::move(edit));
    }
    preview.edit_count = static_cast<int>(parsed.size());

    Document document = split_lines(original);
    const std::string updated = render(original, parsed);
    Document after = split_lines(updated);
    // The preview lists only the lines the rename actually changed, plus the
    // line the change landed on, so a 37-edit rename stays readable.
    std::size_t limit = std::max(document.lines.size(), after.lines.size());
    for (std::size_t index = 0; index < limit; ++index) {
        const std::string before =
            index < document.lines.size() ? document.lines[index] : std::string();
        const std::string after_line =
            index < after.lines.size() ? after.lines[index] : std::string();
        if (before == after_line) continue;
        preview.lines.push_back(PreviewLine{static_cast<int>(index) + 1, before, after_line});
        if (preview.lines.size() >= 400) break;
    }
    preview.edits = std::move(parsed);
    return preview;
}

}  // namespace

std::vector<FilePreview> preview(const Workspace& workspace, const Json& changes) {
    if (!workspace.is_open()) {
        throw ApiError(ErrorCode::WorkspaceNotOpen, "No workspace is open");
    }
    if (!changes.is_array() || changes.size() > kMaxFiles) {
        throw ApiError(ErrorCode::InvalidParams, "Malformed workspace edit");
    }
    std::vector<FilePreview> previews;
    previews.reserve(changes.size());
    for (const auto& change : changes) {
        if (!change.is_object() || !change.contains("path") ||
            !change["path"].is_string() || !change.contains("edits")) {
            throw ApiError(ErrorCode::InvalidParams, "Malformed workspace edit entry");
        }
        previews.push_back(
            build_preview(workspace, change["path"].get<std::string>(), change["edits"]));
    }
    return previews;
}

std::vector<FileEdit> parse_files(const Json& params) {
    if (!params.is_object() || !params.contains("files") || !params["files"].is_array()) {
        throw ApiError(ErrorCode::InvalidParams, "files must be an array");
    }
    const Json& files = params["files"];
    if (files.size() > kMaxFiles) {
        throw ApiError(ErrorCode::PayloadTooLarge, "Too many files in one rename");
    }
    std::vector<FileEdit> parsed;
    parsed.reserve(files.size());
    for (const auto& item : files) {
        if (!item.is_object() || !item.contains("path") || !item["path"].is_string() ||
            !item.contains("expectedMtime") || !item["expectedMtime"].is_number_integer() ||
            !item.contains("edits")) {
            throw ApiError(ErrorCode::InvalidParams, "Malformed file edit");
        }
        FileEdit file;
        file.path = item["path"].get<std::string>();
        file.expected_mtime_ms = item["expectedMtime"].get<std::int64_t>();
        const Json& edits = item["edits"];
        if (!edits.is_array() || edits.size() > kMaxEditsPerFile) {
            throw ApiError(ErrorCode::InvalidParams, "Malformed edits array");
        }
        for (const auto& entry : edits) {
            if (!entry.is_object() || !entry.contains("startLine") ||
                !entry.contains("startCharacter") || !entry.contains("endLine") ||
                !entry.contains("endCharacter") || !entry.contains("newText") ||
                !entry["newText"].is_string()) {
                throw ApiError(ErrorCode::InvalidParams, "Malformed edit");
            }
            TextEdit edit;
            edit.start_line = entry["startLine"].get<int>();
            edit.start_character = entry["startCharacter"].get<int>();
            edit.end_line = entry["endLine"].get<int>();
            edit.end_character = entry["endCharacter"].get<int>();
            edit.new_text = entry["newText"].get<std::string>();
            file.edits.push_back(std::move(edit));
        }
        if (file.edits.empty()) {
            throw ApiError(ErrorCode::InvalidParams, "A file edit needs at least one edit");
        }
        parsed.push_back(std::move(file));
    }
    return parsed;
}

Json apply(const Workspace& workspace, const std::vector<FileEdit>& files) {
    if (!workspace.is_open()) {
        throw ApiError(ErrorCode::WorkspaceNotOpen, "No workspace is open");
    }
    if (files.empty()) {
        throw ApiError(ErrorCode::InvalidParams, "Nothing to rename");
    }

    struct Pending {
        std::string path;
        std::int64_t mtime = 0;
        std::string text;
    };
    std::vector<Pending> pending;
    pending.reserve(files.size());

    // Phase 1: validate and render everything. Nothing is written until every
    // file is known to be writable, so a stale file cannot half-apply a rename.
    for (const auto& file : files) {
        const auto absolute = workspace.resolve(file.path);
        const auto stat = fsutil::stat_path(absolute);
        if (stat.mtime_ms != file.expected_mtime_ms) {
            throw ApiError(ErrorCode::Conflict,
                           "The file changed on disk since the rename preview: " +
                               file.path);
        }
        const std::string original = fsutil::read_text_file(absolute, kMaxFileBytes);
        pending.push_back(Pending{file.path, file.expected_mtime_ms,
                                  render(original, file.edits)});
    }

    // Phase 2: write, atomically, with the mtime check repeated so a writer
    // that raced past phase 1 is still caught.
    Json written = Json::array();
    for (const auto& item : pending) {
        const auto absolute = workspace.resolve(item.path);
        try {
            fsutil::write_text_file_atomic(absolute, item.text, item.mtime);
        } catch (const ApiError& error) {
            throw ApiError(error.code(),
                           std::string(error.what()) + " (written before the failure: " +
                               std::to_string(written.size()) + ")");
        }
        written.push_back(item.path);
        logging::security_event("lsp.rename.write", Json{{"path", item.path}});
    }
    return Json{{"written", std::move(written)}};
}

}  // namespace anvil::workspace_edit
