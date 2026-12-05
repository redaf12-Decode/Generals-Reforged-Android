#!/usr/bin/env bash
#       Copyright 2026 İlyas Akın
#       Additional terms under GNU GPL section 7 apply: see LICENSE.md.
#
#       This program is free software: you can redistribute it and/or modify
#       it under the terms of the GNU General Public License as published by
#       the Free Software Foundation, either version 3 of the License, or
#       (at your option) any later version.
#
#       This program is distributed in the hope that it will be useful,
#       but WITHOUT ANY WARRANTY; without even the implied warranty of
#       MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
#       GNU General Public License for more details.
#
#       You should have received a copy of the GNU General Public License
#       along with this program.  If not, see <http://www.gnu.org/licenses/>.
#
# Deletes accumulated GitHub Actions storage: caches, artifacts and, optionally, completed runs.
#
#   REPO=owner/name MAX_AGE_DAYS=14 .github/scripts/cleanup-actions-storage.sh
#
# Environment:
#   GITHUB_REPOSITORY        owner/name (set by Actions)
#   MAX_AGE_DAYS             delete entries older than this (default 14)
#   KEEP_LATEST_CACHES       always keep this many newest caches (default 20)
#   DELETE_CACHES            true/false (default true)
#   DELETE_ARTIFACTS         true/false (default true)
#   DELETE_OLD_RUNS          true/false; deleting a run deletes its artifacts (default false)
#   FULL_CLEANUP             true deletes every cache and artifact, ignoring age and keep-latest
#   CONFIRM_FULL_CLEANUP     must equal DELETE-ALL when FULL_CLEANUP=true
#   DRY_RUN                  true prints what would be deleted and changes nothing (default false)
#   GITHUB_TOKEN             token with actions: write (provided by Actions)
#
# The API is paginated and every deletion is independent, so one 404 does not stop the sweep.

set -euo pipefail

REPO="${GITHUB_REPOSITORY:?GITHUB_REPOSITORY is not set}"
MAX_AGE_DAYS="${MAX_AGE_DAYS:-14}"
KEEP_LATEST_CACHES="${KEEP_LATEST_CACHES:-20}"
DELETE_CACHES="${DELETE_CACHES:-true}"
DELETE_ARTIFACTS="${DELETE_ARTIFACTS:-true}"
DELETE_OLD_RUNS="${DELETE_OLD_RUNS:-false}"
FULL_CLEANUP="${FULL_CLEANUP:-false}"
CONFIRM_FULL_CLEANUP="${CONFIRM_FULL_CLEANUP:-}"
DRY_RUN="${DRY_RUN:-false}"

if [[ "${FULL_CLEANUP}" == "true" && "${CONFIRM_FULL_CLEANUP}" != "DELETE-ALL" ]]; then
    printf '%s\n' "ERROR: full_cleanup requires confirm_full_cleanup=DELETE-ALL" >&2
    exit 2
fi

CUTOFF="$(date -u -d "${MAX_AGE_DAYS} days ago" +%s)"
DELETED=0
FAILED=0

log() { printf '%s\n' "$*"; }

delete_url() {
    local url="$1" label="$2"
    if [[ "${DRY_RUN}" == "true" ]]; then
        log "DRY-RUN would delete ${label}"
        return 0
    fi
    if gh api -X DELETE "${url}" >/dev/null 2>&1; then
        log "deleted ${label}"
        DELETED=$((DELETED + 1))
    else
        log "WARN could not delete ${label}" >&2
        FAILED=$((FAILED + 1))
    fi
}

# A timestamp that GitHub returned as ISO-8601, or 0 when it cannot be parsed.
epoch_of() {
    date -u -d "$1" +%s 2>/dev/null || echo 0
}

# --- Caches -----------------------------------------------------------------------------------
if [[ "${DELETE_CACHES}" == "true" ]]; then
    if [[ "${FULL_CLEANUP}" == "true" ]]; then
        log "== All caches (full cleanup; age and keep-latest ignored)"
    else
        log "== Caches older than ${MAX_AGE_DAYS} days (keeping the newest ${KEEP_LATEST_CACHES})"
    fi
    mapfile -t CACHE_ROWS < <(
        gh api --paginate "repos/${REPO}/actions/caches?per_page=100" \
            --jq '.actions_caches[] | [.id, .key, (.last_accessed_at // .created_at)] | @tsv' \
            2>/dev/null || true
    )
    INDEX=0
    # Newest first: the first KEEP_LATEST_CACHES are the safety net that keeps a cache a build is
    # about to use, even when its last access is old because it was saved and not read yet.
    while IFS=$'\t' read -r ID KEY WHEN; do
        [[ -n "${ID:-}" ]] || continue
        INDEX=$((INDEX + 1))
        if [[ "${FULL_CLEANUP}" == "true" ]]; then
            delete_url "repos/${REPO}/actions/caches/${ID}" "cache ${ID} ${KEY} (${WHEN})"
            continue
        fi
        if (( INDEX <= KEEP_LATEST_CACHES )); then
            log "keep   cache ${KEY} (${WHEN})"
            continue
        fi
        TS="$(epoch_of "${WHEN}")"
        if (( TS < CUTOFF )); then
            delete_url "repos/${REPO}/actions/caches/${ID}" "cache ${ID} ${KEY} (${WHEN})"
        else
            log "keep   cache ${KEY} (${WHEN})"
        fi
    done < <(printf '%s\n' "${CACHE_ROWS[@]}" | sort -t$'\t' -k3,3r)
fi

# --- Artifacts --------------------------------------------------------------------------------
if [[ "${DELETE_ARTIFACTS}" == "true" ]]; then
    if [[ "${FULL_CLEANUP}" == "true" ]]; then
        log "== All artifacts (full cleanup; age and expiry ignored)"
    else
        log "== Artifacts older than ${MAX_AGE_DAYS} days, or already expired"
    fi
    while IFS=$'\t' read -r ID NAME WHEN EXPIRED; do
        [[ -n "${ID:-}" ]] || continue
        TS="$(epoch_of "${WHEN}")"
        if [[ "${FULL_CLEANUP}" == "true" || "${EXPIRED}" == "true" ]] || (( TS < CUTOFF )); then
            delete_url "repos/${REPO}/actions/artifacts/${ID}" \
                "artifact ${ID} ${NAME} (${WHEN}, expired=${EXPIRED})"
        fi
    done < <(
        gh api --paginate "repos/${REPO}/actions/artifacts?per_page=100" \
            --jq '.artifacts[] | [.id, .name, .created_at, (.expired|tostring)] | @tsv' \
            2>/dev/null || true
    )
fi

# --- Completed runs ---------------------------------------------------------------------------
# Off by default: a run is history, and deleting it also deletes its artifacts and logs.  It is
# the only way to reclaim the storage a repository's own log retention has already released.
if [[ "${DELETE_OLD_RUNS}" == "true" ]]; then
    if [[ "${FULL_CLEANUP}" == "true" ]]; then
        log "== All completed workflow runs (full cleanup; current run excluded)"
    else
        log "== Completed workflow runs older than ${MAX_AGE_DAYS} days"
    fi
    while IFS=$'\t' read -r ID NAME WHEN STATUS EVENT; do
        [[ -n "${ID:-}" ]] || continue
        [[ "${STATUS}" == "completed" ]] || continue
        [[ "${ID}" != "${GITHUB_RUN_ID:-}" ]] || continue
        TS="$(epoch_of "${WHEN}")"
        if [[ "${FULL_CLEANUP}" == "true" ]] || (( TS < CUTOFF )); then
            delete_url "repos/${REPO}/actions/runs/${ID}" \
                "run ${ID} ${NAME} (${EVENT}, ${WHEN})"
        fi
    done < <(
        gh api --paginate "repos/${REPO}/actions/runs?per_page=100" \
            --jq '.workflow_runs[] | [.id, .name, .created_at, .status, .event] | @tsv' \
            2>/dev/null || true
    )
fi

log "== Done: deleted=${DELETED} failed=${FAILED} dry_run=${DRY_RUN}"

if [[ -n "${GITHUB_STEP_SUMMARY:-}" ]]; then
    {
        echo "### GitHub Actions storage cleanup"
        echo
        echo "| | |"
        echo "|---|---|"
        if [[ "${FULL_CLEANUP}" == "true" ]]; then
            echo "| Mode | full cleanup (all branches and workflows) |"
        else
            echo "| Mode | stale entries only |"
            echo "| Age threshold | ${MAX_AGE_DAYS} days |"
        fi
        echo "| Caches | ${DELETE_CACHES} |"
        echo "| Artifacts | ${DELETE_ARTIFACTS} |"
        echo "| Old runs | ${DELETE_OLD_RUNS} |"
        echo "| Dry run | ${DRY_RUN} |"
        echo "| Deleted | ${DELETED} |"
        echo "| Failed | ${FAILED} |"
    } >> "${GITHUB_STEP_SUMMARY}"
fi

if (( FAILED > 0 )); then
    exit 1
fi
