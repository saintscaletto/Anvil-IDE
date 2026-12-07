#!/usr/bin/env bash
# Read GitHub Actions results without leaving the terminal.
#
# The `gh` CLI is authenticated with the `repo` and `workflow` scopes, so an
# agent or a developer can inspect a run, list failed jobs and pull the exact
# log lines that failed. `gh run view --log` prints nothing for a job that has
# uploaded its logs through the API redirect, which is why this script fetches
# them with `gh api ... /logs` instead.
#
# Usage:
#   scripts/ci-status.sh                    # last 10 runs
#   scripts/ci-status.sh --watch            # last run for this branch, jobs
#   scripts/ci-status.sh --failed           # failing jobs of the last run + log tail
#   scripts/ci-status.sh --failed 47702557789
#   scripts/ci-status.sh --log <job-id>     # full log of one job
#
# Requires `gh auth status` to be healthy. Exit codes: 0 = all inspected jobs
# passed, 1 = a failure was found, 2 = cannot inspect.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
REPO="${ANVIL_CI_REPO:-saintscaletto/Anvil-IDE}"

command -v gh >/dev/null 2>&1 || {
    echo "error: gh is not installed (apt install gh)" >&2
    exit 2
}
gh auth status >/dev/null 2>&1 || {
    echo "error: gh is not authenticated; run 'gh auth login'" >&2
    exit 2
}

usage() { sed -n '2,20p' "$0"; }

# Full log for one job, through the API (follows the redirect).
job_log() {
    local job="$1"
    gh api "repos/$REPO/actions/jobs/$job/logs" 2>/dev/null |
        sed -E 's/^[0-9]{4}-[0-9]{2}-[0-9]{2}T[0-9:.]+Z //'
}

mode="list"
run_id=""
job_id=""
while [ "$#" -gt 0 ]; do
    case "$1" in
        --watch) mode="watch"; shift ;;
        --failed) mode="failed"; shift; [ "${1:-}" != "" ] && [ "${1#-}" = "$1" ] && { run_id="$1"; shift; } ;;
        --log) mode="log"; job_id="${2:?--log needs a job id}"; shift 2 ;;
        -h|--help) usage; exit 0 ;;
        *) echo "error: unknown argument $1" >&2; exit 2 ;;
    esac
done

case "$mode" in
    list)
        gh run list --repo "$REPO" --limit 10
        ;;
    watch)
        # The most recent run for the current branch.
        run_id="$(gh run list --repo "$REPO" --branch "$(git -C "$ROOT" rev-parse --abbrev-ref HEAD)" \
            --limit 1 --json databaseId --jq '.[0].databaseId')"
        [ -n "$run_id" ] || { echo "error: no runs for this branch" >&2; exit 2; }
        gh run view "$run_id" --repo "$REPO"
        ;;
    failed)
        if [ -z "$run_id" ]; then
            run_id="$(gh run list --repo "$REPO" \
                --branch "$(git -C "$ROOT" rev-parse --abbrev-ref HEAD)" \
                --limit 1 --json databaseId --jq '.[0].databaseId')"
        fi
        [ -n "$run_id" ] || { echo "error: no runs found" >&2; exit 2; }
        gh run view "$run_id" --repo "$REPO"
        echo
        echo "== failing jobs =="
        failed=0
        for job in $(gh run view "$run_id" --repo "$REPO" --json jobs \
            --jq '.jobs[] | select(.conclusion == "failure") | .databaseId'); do
            failed=1
            echo
            echo "---- job $job ----"
            # Only lines that indicate a failure, not package names that
            # happen to contain "error" (liberror-perl, libgpg-error, …).
            job_log "$job" |
                grep -nE '##\[error\]|command not found|: error:|^error:|\[FAIL\]|No such file|Process completed with exit code|Cannot |E: ' |
                tail -n 25 || true
        done
        exit "$failed"
        ;;
    log)
        job_log "$job_id"
        ;;
esac
