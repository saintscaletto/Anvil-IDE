#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "anvil/error.hpp"
#include "anvil/workspace/workspace.hpp"

namespace anvil::symbols {

// A workspace-wide symbol index for "Go to Symbol in Workspace".
//
// clangd answers documentSymbol for one *open* document; asking it about every
// file in a project would mean opening each one, which is minutes of parsing on
// a real codebase. This index therefore reads declarations lexically: it is
// fast, bounded, needs no compiler, behaves identically on every supported
// system, and never executes project content. File-local navigation (outline,
// Go to Symbol in File, go-to-definition) still goes through clangd.
struct Symbol {
    std::string name;
    std::string kind;  // "class", "struct", "function", "namespace", "macro", "enum", "type"
    std::string path;  // workspace-relative
    int line = 1;      // 1-based
    int column = 1;    // 1-based
};

struct IndexLimits {
    std::size_t max_files = 4000;
    std::size_t max_file_bytes = 1024U * 1024U;
    std::size_t max_symbols = 20000;
};

// Builds the index for the workspace. `query` filters case-insensitively on a
// substring; an empty query returns the first `limit` symbols in path order.
std::vector<Symbol> search(const Workspace& workspace, const std::string& query,
                           int limit, const IndexLimits& limits = {});

}  // namespace anvil::symbols
