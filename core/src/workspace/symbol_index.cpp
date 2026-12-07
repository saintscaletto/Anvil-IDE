#include "anvil/workspace/symbol_index.hpp"

#include <algorithm>
#include <filesystem>
#include <set>
#include <string_view>

#include "anvil/util/fs_util.hpp"
#include "anvil/util/strings.hpp"

namespace anvil::symbols {
namespace {

namespace fs = std::filesystem;

// Directories that never hold project sources. The walk is bounded anyway, but
// skipping them keeps the index meaningful in a tree with a build directory.
const std::set<std::string>& skipped_directories() {
    static const std::set<std::string> skipped{
        ".git", ".hg", ".svn", "node_modules", "build", "dist", ".cache",
        ".ccache", "__pycache__", ".venv", "venv", "target", "out",
    };
    return skipped;
}

bool is_source_file(const fs::path& path) {
    static const std::set<std::string> extensions{
        ".c",   ".cc",  ".cpp", ".cxx", ".c++", ".h",   ".hh",  ".hpp",
        ".hxx", ".h++", ".inl", ".ipp", ".tpp", ".ipp", ".m",   ".mm",
        ".py",  ".rs",  ".js",  ".ts",  ".tsx", ".go",  ".java",
    };
    return extensions.count(path.extension().string()) != 0;
}

bool is_identifier_start(char character) {
    return (character >= 'a' && character <= 'z') ||
           (character >= 'A' && character <= 'Z') || character == '_';
}

bool is_identifier_char(char character) {
    return is_identifier_start(character) || (character >= '0' && character <= '9');
}

std::string_view next_word(std::string_view text, std::size_t* position) {
    while (*position < text.size() && (text[*position] == ' ' || text[*position] == '\t')) {
        ++*position;
    }
    const std::size_t start = *position;
    while (*position < text.size() && is_identifier_char(text[*position])) {
        ++*position;
    }
    return text.substr(start, *position - start);
}

// Classifies one line of a C-family or Python/Rust source. Only declarations
// that start at the beginning of a line (or after a keyword) are considered,
// which keeps comments and expressions out without a real parser.
void scan_line(std::string_view line, int line_number, const std::string& path,
               std::vector<Symbol>* out) {
    std::size_t begin = 0;
    while (begin < line.size() && (line[begin] == ' ' || line[begin] == '\t')) ++begin;
    if (begin >= line.size()) return;
    if (line[begin] == '#' && line.substr(begin, 1) == "#") {
        // Preprocessor: record object-like macros only.
        if (line.substr(begin, 7) == "#define") {
            std::size_t position = begin + 7;
            const std::string_view name = next_word(line, &position);
            if (!name.empty() && is_identifier_start(name[0])) {
                out->push_back(Symbol{std::string(name), "macro", path, line_number,
                                      static_cast<int>(position - name.size()) + 1});
            }
        }
        return;
    }
    if (line[begin] == '/' && begin + 1 < line.size() &&
        (line[begin + 1] == '/' || line[begin + 1] == '*')) {
        return;
    }
    if (line[begin] == '*' || line[begin] == '}' || line[begin] == '{' ||
        line[begin] == ')' || line[begin] == ';') {
        return;
    }

    std::size_t position = begin;
    std::string_view first = next_word(line, &position);
    if (first.empty()) return;

    auto record = [&](std::string_view keyword, const char* kind) {
        std::size_t cursor = position;
        std::string_view name = next_word(line, &cursor);
        // Skip "final"/"class-key" adornments such as "class alignas(16) X".
        int guard = 0;
        while (!name.empty() && (name == "final" || name == "alignas") && guard < 4) {
            name = next_word(line, &cursor);
            ++guard;
        }
        if (name.empty() || !is_identifier_start(name[0])) return false;
        const std::size_t column = line.find(name, begin);
        out->push_back(Symbol{std::string(name), kind, path, line_number,
                              static_cast<int>(column == std::string_view::npos
                                                   ? begin + 1
                                                   : column + 1)});
        (void)keyword;
        return true;
    };

    if (first == "namespace") {
        record(first, "namespace");
        return;
    }
    if (first == "class" || first == "struct" || first == "union") {
        record(first, first == "class" ? "class" : "struct");
        return;
    }
    if (first == "enum") {
        std::size_t cursor = position;
        std::string_view maybe = next_word(line, &cursor);
        if (maybe == "class" || maybe == "struct") position = cursor;
        record(first, "enum");
        return;
    }
    if (first == "typedef") {
        // "typedef struct {...} Name;" names the type after the closing brace,
        // so only the inline form "typedef ... Name;" is indexed.
        std::size_t cursor = position;
        std::string_view word = next_word(line, &cursor);
        std::string_view last = word;
        while (true) {
            std::size_t probe = cursor;
            const std::string_view next = next_word(line, &probe);
            if (next.empty()) break;
            last = next;
            cursor = probe;
        }
        if (!last.empty() && is_identifier_start(last[0]) && last != "struct" &&
            last != "class" && last != "enum") {
            const std::size_t column = line.rfind(last);
            out->push_back(Symbol{std::string(last), "type", path, line_number,
                                  static_cast<int>(column == std::string_view::npos
                                                       ? begin + 1
                                                       : column + 1)});
        }
        return;
    }
    if (first == "def" || first == "fn" || first == "func" || first == "function") {
        record(first, "function");
        return;
    }
    if (first == "template" || first == "static" || first == "inline" ||
        first == "constexpr" || first == "virtual" || first == "extern" ||
        first == "const" || first == "unsigned" || first == "signed") {
        // Fall through to the generic "return type name(" scan below, which
        // sees "static int foo(" and "inline void bar(".
    }

    // Generic "Type name(" declaration/definition. The word right before '(' is
    // the symbol; a call inside a function body would also match, so a leading
    // return type that is a known keyword-less identifier is required.
    const std::size_t paren = line.find('(', begin);
    if (paren == std::string_view::npos) return;
    if (line.find(';', begin) != std::string_view::npos &&
        line.find(';', begin) < paren) {
        return;
    }
    std::size_t cursor = paren;
    while (cursor > begin && (line[cursor - 1] == ' ' || line[cursor - 1] == '\t')) --cursor;
    const std::size_t name_end = cursor;
    while (cursor > begin && is_identifier_char(line[cursor - 1])) --cursor;
    if (cursor == name_end) return;
    const std::string_view name = line.substr(cursor, name_end - cursor);
    if (name.empty() || !is_identifier_start(name[0])) return;
    if (name == "if" || name == "for" || name == "while" || name == "switch" ||
        name == "return" || name == "sizeof" || name == "catch" || name == "defined") {
        return;
    }
    // A constructor/destructor or a definition with a leading type: require at
    // least one word before the name, or a leading '~'/'::' scope.
    std::size_t probe = cursor;
    while (probe > begin && (line[probe - 1] == ' ' || line[probe - 1] == '\t')) --probe;
    if (probe <= begin) return;
    out->push_back(Symbol{std::string(name), "function", path, line_number,
                          static_cast<int>(cursor) + 1});
}

void scan_file(const fs::path& absolute, const std::string& relative,
               std::size_t max_bytes, std::size_t max_symbols, std::vector<Symbol>* out) {
    std::string text;
    try {
        text = fsutil::read_text_file(absolute, max_bytes);
    } catch (const ApiError&) {
        // Unreadable, binary or oversized files are skipped: an index is a
        // convenience, and a single bad file must not fail the whole search.
        return;
    }
    std::size_t start = 0;
    int line_number = 1;
    while (start <= text.size() && out->size() < max_symbols) {
        const std::size_t end = text.find('\n', start);
        const std::string_view line(text.data() + start,
                                    (end == std::string::npos ? text.size() : end) - start);
        scan_line(line, line_number, relative, out);
        if (end == std::string::npos) break;
        start = end + 1;
        ++line_number;
    }
}

}  // namespace

std::vector<Symbol> search(const Workspace& workspace, const std::string& query, int limit,
                           const IndexLimits& limits) {
    if (!workspace.is_open()) {
        throw ApiError(ErrorCode::WorkspaceNotOpen, "No workspace is open");
    }
    const int bounded_limit = std::clamp(limit, 1, 1000);
    const std::string needle = strings::to_lower(query);
    const fs::path root = fs::path(workspace.root_string());

    std::vector<Symbol> symbols;
    std::size_t files = 0;
    std::error_code ec;
    fs::recursive_directory_iterator iterator(
        root, fs::directory_options::skip_permission_denied, ec);
    if (ec) return symbols;
    const fs::recursive_directory_iterator end;
    while (iterator != end) {
        if (files >= limits.max_files || symbols.size() >= limits.max_symbols) break;
        const fs::directory_entry& entry = *iterator;
        const std::string name = entry.path().filename().string();
        if (entry.is_directory(ec)) {
            if (skipped_directories().count(name) != 0 || name.empty() ||
                name.front() == '.') {
                iterator.disable_recursion_pending();
            }
            iterator.increment(ec);
            if (ec) break;
            continue;
        }
        if (!entry.is_regular_file(ec) || !is_source_file(entry.path())) {
            iterator.increment(ec);
            if (ec) break;
            continue;
        }
        const auto relative = fsutil::relative_to(root, entry.path());
        if (relative.has_value()) {
            ++files;
            scan_file(entry.path(), *relative, limits.max_file_bytes, limits.max_symbols,
                      &symbols);
        }
        iterator.increment(ec);
        if (ec) break;
    }

    if (!needle.empty()) {
        std::vector<Symbol> filtered;
        filtered.reserve(std::min<std::size_t>(symbols.size(), 256));
        for (auto& symbol : symbols) {
            if (strings::to_lower(symbol.name).find(needle) == std::string::npos) continue;
            filtered.push_back(std::move(symbol));
            if (filtered.size() >= static_cast<std::size_t>(bounded_limit)) break;
        }
        return filtered;
    }
    if (symbols.size() > static_cast<std::size_t>(bounded_limit)) {
        symbols.resize(static_cast<std::size_t>(bounded_limit));
    }
    return symbols;
}

}  // namespace anvil::symbols
