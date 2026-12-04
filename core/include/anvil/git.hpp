#pragma once

#include <string>
#include <vector>

#include "anvil/error.hpp"
#include "anvil/workspace/workspace.hpp"

namespace anvil {

struct GitChange {
    std::string path;
    std::string original_path;
    char index_status = ' ';
    char worktree_status = ' ';
};

struct GitStatus {
    bool repository = false;
    std::string branch;
    bool detached = false;
    bool unborn = false;
    int ahead = 0;
    int behind = 0;
    std::vector<GitChange> changes;
    std::string reason;
};

// Read-only status for the SCM panel. Never mutates the repository.
GitStatus read_git_status(const Workspace& workspace);
Json git_status_json(const GitStatus& status);

// Unified diff for one workspace-relative path. staged selects the index diff.
// External diff drivers and textconv are disabled, so repository config cannot
// start a process.
std::string read_git_diff(const Workspace& workspace, const std::string& path, bool staged);

// Mutating operations. Everything is spawned with argv and a minimal
// environment; hooks, fsmonitor, external diff, and commit signing are
// disabled. Paths are workspace-relative and validated by the caller.
void git_stage(const Workspace& workspace, const std::vector<std::string>& paths);
void git_unstage(const Workspace& workspace, const std::vector<std::string>& paths);
std::string git_commit(const Workspace& workspace, const std::string& message);

}  // namespace anvil
