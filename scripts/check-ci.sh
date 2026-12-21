#!/usr/bin/env bash
# Report GitHub Actions for this repository.
#
# Prints every run that is queued, waiting, pending, requested, or in
# progress, with each job and the step that job is on. Then prints the
# last completed CI run and its three jobs (fedora, macos-core,
# windows-core), plus the few CI runs before that.
#
# Needs gh and jq. Exit 0 when the last completed CI run succeeded.
# Exit 1 when that run failed or was cancelled. Exit 2 when the query
# itself failed.
set -euo pipefail

root=$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)
cd "$root"

if ! command -v gh >/dev/null 2>&1; then
  printf 'gh is not installed\n' >&2
  exit 2
fi
if ! command -v jq >/dev/null 2>&1; then
  printf 'jq is not installed\n' >&2
  exit 2
fi

repo=$(gh repo view --json nameWithOwner --jq .nameWithOwner)
fields='databaseId,displayTitle,workflowName,headBranch,headSha,event,status,conclusion,createdAt,updatedAt,url'

short_sha() {
  printf '%s' "${1:0:7}"
}

local_time() {
  local stamp=$1
  if [[ -z $stamp || $stamp == null ]]; then
    printf '%s' '-'
    return
  fi
  if date -d "$stamp" '+%Y-%m-%d %H:%M' >/dev/null 2>&1; then
    date -d "$stamp" '+%Y-%m-%d %H:%M'
  else
    printf '%s' "$stamp"
  fi
}

elapsed() {
  local start=$1 end=${2:-}
  local start_s end_s sec
  if [[ -z $start || $start == null ]]; then
    printf '%s' '-'
    return
  fi
  start_s=$(date -d "$start" '+%s' 2>/dev/null || true)
  if [[ -z $start_s ]]; then
    printf '%s' '-'
    return
  fi
  if [[ -n $end && $end != null ]]; then
    end_s=$(date -d "$end" '+%s' 2>/dev/null || true)
  else
    end_s=$(date '+%s')
  fi
  if [[ -z ${end_s:-} ]]; then
    printf '%s' '-'
    return
  fi
  sec=$((end_s - start_s))
  if ((sec < 0)); then
    sec=0
  fi
  printf '%dm%02ds' $((sec / 60)) $((sec % 60))
}

print_run_line() {
  local json=$1
  local id workflow status conclusion sha branch title url created
  id=$(jq -r '.databaseId' <<<"$json")
  workflow=$(jq -r '.workflowName' <<<"$json")
  status=$(jq -r '.status' <<<"$json")
  conclusion=$(jq -r '.conclusion // empty' <<<"$json")
  sha=$(jq -r '.headSha' <<<"$json")
  branch=$(jq -r '.headBranch' <<<"$json")
  title=$(jq -r '.displayTitle' <<<"$json")
  url=$(jq -r '.url' <<<"$json")
  created=$(jq -r '.createdAt' <<<"$json")
  printf '  %s  %s  %s' "$workflow" "$(short_sha "$sha")" "$branch"
  if [[ -n $conclusion ]]; then
    printf '  %s/%s' "$status" "$conclusion"
  else
    printf '  %s' "$status"
  fi
  printf '  %s  %s\n' "$(local_time "$created")" "$title"
  printf '    run %s  %s\n' "$id" "$url"
}

print_jobs() {
  local id=$1
  local jobs job name status conclusion started completed step
  jobs=$(gh run view "$id" --json jobs --jq '.jobs')
  while IFS= read -r job; do
    [[ -n $job ]] || continue
    name=$(jq -r '.name' <<<"$job")
    status=$(jq -r '.status' <<<"$job")
    conclusion=$(jq -r '.conclusion // empty' <<<"$job")
    started=$(jq -r '.startedAt // empty' <<<"$job")
    completed=$(jq -r '.completedAt // empty' <<<"$job")
    step=$(jq -r '
      . as $job
      | [$job.steps[]? | select(.status == "in_progress" or .status == "queued" or .status == "pending")] as $active
      | if ($active | length) > 0 then $active[0].name
        else (
          [$job.steps[]? | select(.conclusion == "failure")] as $failed
          | if ($failed | length) > 0 then "failed: " + $failed[-1].name else empty end
        )
        end
    ' <<<"$job")
    printf '    %-14s' "$name"
    if [[ -n $conclusion ]]; then
      printf '  %s/%s' "$status" "$conclusion"
    else
      printf '  %s' "$status"
    fi
    if [[ -n $started ]]; then
      printf '  %s' "$(elapsed "$started" "$completed")"
    fi
    if [[ -n $step ]]; then
      printf '  %s' "$step"
    fi
    printf '\n'
  done < <(jq -c '.[]' <<<"$jobs")
}

active='[]'
for state in in_progress queued pending waiting requested; do
  chunk=$(gh run list --status "$state" --limit 20 --json "$fields")
  active=$(jq -s 'add | unique_by(.databaseId) | sort_by(.createdAt)' <<<"$active"$'\n'"$chunk")
done

printf 'Repository  %s\n' "$repo"
if git rev-parse --is-inside-work-tree >/dev/null 2>&1; then
  head=$(git rev-parse HEAD)
  printf 'Local HEAD  %s' "$(short_sha "$head")"
  if [[ -n $(git status --porcelain) ]]; then
    printf '  (uncommitted changes)'
  fi
  printf '\n'
  if upstream=$(git rev-parse --abbrev-ref --symbolic-full-name '@{upstream}' 2>/dev/null); then
    remote=$(git rev-parse "$upstream")
    if [[ $remote != "$head" ]]; then
      printf 'Upstream    %s  %s\n' "$upstream" "$(short_sha "$remote")"
    fi
  fi
fi
printf '\n'

active_count=$(jq 'length' <<<"$active")
if ((active_count == 0)); then
  printf 'Active runs  none queued, pending, or in progress\n'
else
  printf 'Active runs  %s\n' "$active_count"
  while IFS= read -r run; do
    print_run_line "$run"
    print_jobs "$(jq -r '.databaseId' <<<"$run")"
  done < <(jq -c '.[]' <<<"$active")
fi
printf '\n'

last=$(gh run list --workflow CI --status completed --limit 1 --json "$fields")
if [[ $(jq 'length' <<<"$last") -eq 0 ]]; then
  printf 'Last CI  none completed\n' >&2
  exit 1
fi

last_run=$(jq -c '.[0]' <<<"$last")
last_id=$(jq -r '.databaseId' <<<"$last_run")
last_sha=$(jq -r '.headSha' <<<"$last_run")
last_conclusion=$(jq -r '.conclusion' <<<"$last_run")

printf 'Last CI\n'
print_run_line "$last_run"
print_jobs "$last_id"
if git rev-parse --is-inside-work-tree >/dev/null 2>&1; then
  head=$(git rev-parse HEAD)
  if [[ $head != "$last_sha" ]]; then
    printf '  Last CI is for %s; local HEAD is %s\n' "$(short_sha "$last_sha")" "$(short_sha "$head")"
  fi
fi
printf '\n'

printf 'Recent CI\n'
recent=$(gh run list --workflow CI --limit 5 --json "$fields")
while IFS= read -r run; do
  print_run_line "$run"
done < <(jq -c '.[]' <<<"$recent")

if [[ $last_conclusion == success ]]; then
  exit 0
fi
exit 1
