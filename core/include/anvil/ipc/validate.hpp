#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "anvil/error.hpp"

namespace anvil::ipc::validate {

inline constexpr std::size_t kMaxPathBytes = 1024;
inline constexpr std::size_t kMaxTextBytes = 16U * 1024U * 1024U;
inline constexpr std::size_t kMaxReadBytes = 8U * 1024U * 1024U;
inline constexpr int kMaxLineOrColumn = 10'000'000;

struct NoParams {};

struct WorkspaceOpen {
    std::string path;
};

struct WorkspaceSaveState {
    std::vector<std::string> tabs;
    std::string active;
};

struct FsRead {
    std::string path;
    std::size_t max_bytes = kMaxReadBytes;
};

struct FsWrite {
    std::string path;
    std::string content;
    std::optional<std::int64_t> expected_mtime_ms;
    bool force = false;
};

struct FsList {
    std::string path;
};

struct FsCreate {
    std::string path;
    bool directory = false;
};

struct FsRename {
    std::string from;
    std::string to;
};

struct FsDelete {
    std::string path;
    bool recursive = false;
};

struct FsSearch {
    std::string query;
    int limit = 200;
};

struct SettingsSet {
    std::string key;
    Json value;
};

struct LspEnsure {
    std::string path;
    std::string language_id;
};

struct LspDidOpen {
    std::string path;
    std::string language_id;
    std::string text;
    int version = 1;
};

struct Position {
    int line = 0;
    int character = 0;
};

struct Range {
    Position start;
    Position end;
};

struct TextChange {
    std::optional<Range> range;
    std::string text;
};

struct LspDidChange {
    std::string path;
    int version = 1;
    std::vector<TextChange> changes;
    std::string full_text;
    bool has_full_text = false;
};

struct LspPath {
    std::string path;
};

struct LspPosition {
    std::string path;
    Position position;
};

struct LspCompletion {
    std::string path;
    Position position;
    std::optional<std::string> trigger_character;
};

struct LspReferences {
    std::string path;
    Position position;
    bool include_declaration = false;
};

struct LspRename {
    std::string path;
    Position position;
    std::string new_name;
};

struct LspFormat {
    std::string path;
    int tab_size = 4;
    bool insert_spaces = true;
};

struct LspRestart {
    std::string language_id;
};

struct GitDiff {
    std::string path;
    bool staged = false;
};

struct GitPaths {
    std::vector<std::string> paths;
};

struct GitCommit {
    std::string message;
};

struct GitSwitch {
    std::string name;
    bool create = false;
};

struct GitBranchDelete {
    std::string name;
    bool force = false;
};

struct GitFileContentParams {
    std::string path;
    std::string side;
};

struct GitApplySelection {
    std::string path;
    std::string hash;
    bool staged = false;
    std::vector<int> line_ids;
};

struct GitDiscard {
    std::vector<std::string> paths;
    bool untracked = false;
};

struct GitLog {
    std::string path;
    int limit = 50;
};

struct GitShow {
    std::string hash;
};

struct GitPath {
    std::string path;
};

struct GitStashPush {
    std::string message;
};

struct GitStashIndex {
    int index = 0;
    bool pop = false;
};

struct GitBranchRef {
    std::string branch;
};

struct GitOperation {
    std::string operation;
};

struct GitRemoteAdd {
    std::string name;
    std::string url;
};

struct GitRemoteRename {
    std::string from;
    std::string to;
};

struct GitRemoteName {
    std::string name;
};

struct GitFetch {
    std::string remote;
    std::string refspec;
};

struct GitPush {
    std::string remote;
    std::string refspec;
    bool force = false;
};

struct GitPull {
    std::string remote;
    std::string branch;
};

struct GitClone {
    std::string url;
    std::string destination;
};

struct GitCredentialStore {
    std::string protocol;
    std::string host;
    std::string username;
    std::string token;
};

struct GitCredentialTarget {
    std::string protocol;
    std::string host;
};

struct Cancel {
    Json target_id;
};

void reject_unknown(const Json& object, std::initializer_list<std::string_view> allowed);
std::string string_field(const Json& object, std::string_view key, std::size_t min_length,
                         std::size_t max_length);
std::optional<std::string> optional_string_field(const Json& object, std::string_view key,
                                                 std::size_t max_length);
bool bool_field(const Json& object, std::string_view key, bool default_value);
std::int64_t integer_field(const Json& object, std::string_view key, std::int64_t min_value,
                           std::int64_t max_value);
std::optional<std::int64_t> optional_integer_field(const Json& object, std::string_view key,
                                                   std::int64_t min_value,
                                                   std::int64_t max_value);
Json array_field(const Json& object, std::string_view key, std::size_t min_items,
                 std::size_t max_items, bool required);

// Paths in IPC messages are always workspace-relative POSIX paths. Absolute
// paths, "..", empty components, backslashes and control characters are
// rejected here, before they reach the filesystem layer.
std::string relative_path(const Json& object, std::string_view key, bool allow_root = false);
std::string absolute_path(const Json& object, std::string_view key);

NoParams parse_no_params(const Json& params);
WorkspaceOpen parse_workspace_open(const Json& params);
WorkspaceSaveState parse_workspace_save_state(const Json& params);
FsRead parse_fs_read(const Json& params);
FsWrite parse_fs_write(const Json& params);
FsList parse_fs_list(const Json& params);
FsCreate parse_fs_create(const Json& params);
FsRename parse_fs_rename(const Json& params);
FsDelete parse_fs_delete(const Json& params);
FsSearch parse_fs_search(const Json& params);
SettingsSet parse_settings_set(const Json& params);
LspEnsure parse_lsp_ensure(const Json& params);
LspDidOpen parse_lsp_did_open(const Json& params);
LspDidChange parse_lsp_did_change(const Json& params);
LspPath parse_lsp_path(const Json& params);
LspPosition parse_lsp_position(const Json& params);
LspCompletion parse_lsp_completion(const Json& params);
LspReferences parse_lsp_references(const Json& params);
LspRename parse_lsp_rename(const Json& params);
LspFormat parse_lsp_format(const Json& params);
LspRestart parse_lsp_restart(const Json& params);

GitDiff parse_git_diff(const Json& params);
GitPaths parse_git_paths(const Json& params);
GitCommit parse_git_commit(const Json& params);
GitSwitch parse_git_switch(const Json& params);
GitBranchDelete parse_git_branch_delete(const Json& params);
GitFileContentParams parse_git_file_content(const Json& params);
GitApplySelection parse_git_apply_selection(const Json& params);
GitDiscard parse_git_discard(const Json& params);
GitLog parse_git_log(const Json& params);
GitShow parse_git_show(const Json& params);
GitPath parse_git_path_only(const Json& params);
GitStashPush parse_git_stash_push(const Json& params);
GitStashIndex parse_git_stash_index(const Json& params);
GitBranchRef parse_git_branch_ref(const Json& params);
GitOperation parse_git_operation(const Json& params);
GitRemoteAdd parse_git_remote_add(const Json& params);
GitRemoteRename parse_git_remote_rename(const Json& params);
GitRemoteName parse_git_remote_name(const Json& params);
GitFetch parse_git_fetch(const Json& params);
GitPush parse_git_push(const Json& params);
GitPull parse_git_pull(const Json& params);
GitClone parse_git_clone(const Json& params);
GitCredentialStore parse_git_credential_store(const Json& params);
GitCredentialTarget parse_git_credential_target(const Json& params);
Cancel parse_cancel(const Json& params);

}  // namespace anvil::ipc::validate
