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
    // "none", "merge", "rebase", "cherry-pick", "revert" or "bisect".
    std::string operation;
    std::vector<GitChange> changes;
    std::string reason;
};

// Read-only status for the SCM panel. Never mutates the repository.
GitStatus read_git_status(const Workspace& workspace);
Json git_status_json(const GitStatus& status);

// Unified diff for one workspace-relative path. staged selects the index diff.
// External diff drivers and textconv are disabled, so repository config cannot
// start a process. Untracked files are rendered against /dev/null.
std::string read_git_diff(const Workspace& workspace, const std::string& path, bool staged);

// Structured diff for the diff editor: per-line operations with stable ids so
// the UI can ask for a subset to be staged or unstaged. `hash` fingerprints the
// underlying texts; a selection is rejected when it no longer matches.
struct GitDiffLine {
    char kind = ' ';  // ' ', '+' or '-'
    std::string text;
    int old_line = 0;  // 0 when the line does not exist on that side
    int new_line = 0;
    int id = 0;  // stable within one diff, 1-based
};
struct GitDiffHunk {
    int old_start = 0;
    int old_count = 0;
    int new_start = 0;
    int new_count = 0;
    std::string header;
    std::vector<GitDiffLine> lines;
};
struct GitFileDiff {
    std::string path;
    std::string hash;
    bool binary = false;
    bool untracked = false;
    bool staged = false;
    std::vector<GitDiffHunk> hunks;
};
GitFileDiff read_git_file_diff(const Workspace& workspace, const std::string& path,
                               bool staged);
Json git_file_diff_json(const GitFileDiff& diff);

// Text of one path on either side of a diff, so the UI can show a real
// side-by-side editor instead of a unified patch. `side` is "head" (the last
// commit) or "index" (the staged content). A missing side returns an empty
// string with `exists` false, which is what an added or untracked file looks
// like.
struct GitFileContent {
    std::string text;
    bool exists = false;
};
GitFileContent read_git_file_content(const Workspace& workspace, const std::string& path,
                                     const std::string& side);

// Applies the selected lines of a file diff to the index. `line_ids` are the
// 1-based ids assigned by git_file_diff_json; `hash` must match. When `staged`
// is true the selection is removed from the index instead of added to it.
// Only the index is touched; the worktree is never rewritten.
void git_apply_selection(const Workspace& workspace, const std::string& path,
                         const std::string& hash, bool staged,
                         const std::vector<int>& line_ids);

// Mutating operations. Everything is spawned with argv and a minimal
// environment; hooks, fsmonitor, external diff, and commit signing are
// disabled. Paths are workspace-relative and validated by the caller.
void git_stage(const Workspace& workspace, const std::vector<std::string>& paths);
void git_unstage(const Workspace& workspace, const std::vector<std::string>& paths);
std::string git_commit(const Workspace& workspace, const std::string& message);

// Discards worktree changes for the given paths (tracked) or removes untracked
// files. Destructive; the UI confirms the exact list first.
void git_discard(const Workspace& workspace, const std::vector<std::string>& paths,
                 bool untracked);

struct GitBranch {
    std::string name;
    bool current = false;
    std::string upstream;
    int ahead = 0;
    int behind = 0;
};

struct GitBranches {
    bool repository = false;
    std::string current;
    std::string head;
    bool detached = false;
    bool unborn = false;
    std::vector<GitBranch> branches;
    std::string reason;
};

GitBranches read_git_branches(const Workspace& workspace);
Json git_branches_json(const GitBranches& branches);

void git_switch_branch(const Workspace& workspace, const std::string& name, bool create);
void git_delete_branch(const Workspace& workspace, const std::string& name, bool force);

struct GitCommit {
    std::string hash;
    std::string short_hash;
    std::string author;
    std::string email;
    std::string date;
    std::string subject;
};

// limit is clamped to 1..1000; an empty path means the whole repository.
std::vector<GitCommit> read_git_log(const Workspace& workspace, const std::string& path,
                                    int limit);
Json git_log_json(const std::vector<GitCommit>& commits);

// Patch text for one commit, bounded. External diff and textconv are disabled.
std::string read_git_show(const Workspace& workspace, const std::string& hash);

struct GitBlameLine {
    int line = 0;
    std::string hash;
    std::string short_hash;
    std::string author;
    std::string date;
    std::string summary;
};

std::vector<GitBlameLine> read_git_blame(const Workspace& workspace, const std::string& path);
Json git_blame_json(const std::vector<GitBlameLine>& lines);

struct GitStashEntry {
    int index = 0;
    std::string branch;
    std::string message;
};

std::vector<GitStashEntry> read_git_stash(const Workspace& workspace);
Json git_stash_json(const std::vector<GitStashEntry>& entries);
void git_stash_push(const Workspace& workspace, const std::string& message);
void git_stash_apply(const Workspace& workspace, int index, bool pop);
void git_stash_drop(const Workspace& workspace, int index);

// Merge and rebase report conflicts instead of throwing: a conflicted merge is
// a valid outcome the UI must present, not an internal error.
struct GitOperationResult {
    bool ok = false;
    std::vector<std::string> conflicts;
    std::string message;
};
GitOperationResult git_merge(const Workspace& workspace, const std::string& branch);
GitOperationResult git_rebase(const Workspace& workspace, const std::string& onto);
void git_abort(const Workspace& workspace, const std::string& operation);
void git_continue(const Workspace& workspace, const std::string& operation);

// Remotes and network operations. Every one of these requires an explicit,
// foreground user action; nothing here fetches in the background.
struct GitRemote {
    std::string name;
    std::string url;
};

std::vector<GitRemote> read_git_remotes(const Workspace& workspace);
Json git_remotes_json(const std::vector<GitRemote>& remotes);
void git_remote_add(const Workspace& workspace, const std::string& name,
                    const std::string& url);
void git_remote_remove(const Workspace& workspace, const std::string& name);
void git_remote_rename(const Workspace& workspace, const std::string& from,
                       const std::string& to);

struct GitNetworkResult {
    std::string output;
    std::string message;
};

GitNetworkResult git_fetch(const Workspace& workspace, const std::string& remote,
                           const std::string& refspec,
                           const std::string& credential_helper = std::string());
GitNetworkResult git_pull(const Workspace& workspace, const std::string& remote,
                          const std::string& branch,
                          const std::string& credential_helper = std::string());
GitNetworkResult git_push(const Workspace& workspace, const std::string& remote,
                          const std::string& refspec, bool force,
                          const std::string& credential_helper = std::string());

// Clone runs outside the workspace: `destination` is an absolute path that the
// native shell chose. The repository is created there, never inside an open
// workspace, so the path jail is not bypassed.
struct GitCloneResult {
    std::string output;
};
GitCloneResult git_clone(const std::string& url, const std::string& destination,
                         const std::string& credential_helper);

// Credential mode: "helper" (Git's own helper), "libsecret" or "prompt".
// libsecret mode installs Anvil's credential helper, which only speaks the
// Git credential protocol; the secret never enters Anvil's JSON, logs or argv.
std::string git_credential_helper_path();
bool git_libsecret_available();

// Validation used by both the IPC layer and the Git layer. Exposed so tests can
// exercise the exact rules.
void validate_git_path(const std::string& path);
void validate_git_branch_name(const std::string& name);
void validate_git_remote_name(const std::string& name);
std::string validate_git_url(const std::string& url);
std::string validate_git_refspec(const std::string& refspec);

}  // namespace anvil
