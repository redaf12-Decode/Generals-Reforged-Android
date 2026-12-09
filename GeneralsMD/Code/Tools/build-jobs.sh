#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Additional terms under GNU GPL section 7 apply: see LICENSE.md.
# Sourced by the POSIX builder and FFmpeg helper; no work occurs when loaded.

zh_jobs_integer() {
  local value=$1
  case "$value" in ''|*[!0-9]*) return 1 ;; esac
  while [ "${value#0}" != "$value" ]; do value=${value#0}; done
  [ -n "$value" ] && [ "${#value}" -le 10 ] || return 1
  [ "$value" -le 2147483647 ] || return 1
  printf '%s\n' "$value"
}

zh_auto_build_jobs() {
  local cpus memory_kib= memory_jobs=2 limit
  cpus=$(getconf _NPROCESSORS_ONLN 2>/dev/null || true)
  cpus=$(zh_jobs_integer "$cpus") || cpus=2
  [ "$cpus" -le 8 ] || cpus=8
  case "$(uname -s)" in
    Darwin)
      memory_kib=$(sysctl -n hw.memsize 2>/dev/null | awk '/^[0-9]+$/ {printf "%.0f\n", $1/1024}' || true)
      ;;
    Linux)
      memory_kib=$(awk '/^MemTotal:/ {print $2; exit}' /proc/meminfo 2>/dev/null || true)
      # A container may expose host memory while imposing a much smaller limit.
      for limit in /sys/fs/cgroup/memory.max /sys/fs/cgroup/memory/memory.limit_in_bytes; do
        if [ -r "$limit" ]; then
          memory_kib=$(awk -v available="$memory_kib" '
            /^[0-9]+$/ {value=$1/1024; if (available=="" || value<available) available=value}
            END {if (available!="") printf "%.0f\n", available}' "$limit")
        fi
      done
      ;;
  esac
  case "$memory_kib" in ''|*[!0-9]*) ;;
    *)
      # Allow roughly 2 GiB per compiler after leaving 2 GiB for the OS. Unknown
      # memory uses at most two workers; explicit settings remain under user control.
      memory_jobs=$(awk -v kib="$memory_kib" 'BEGIN {
        jobs=int((kib-2097152)/2097152); if(jobs<1)jobs=1; if(jobs>8)jobs=8; print jobs}')
      ;;
  esac
  [ "$cpus" -le "$memory_jobs" ] || cpus=$memory_jobs
  printf '%s\n' "$cpus"
}

zh_resolve_build_jobs() {
  local value=$1 result
  if [ "$value" = auto ]; then zh_auto_build_jobs; return; fi
  result=$(zh_jobs_integer "$value") || {
    echo '[build] ZH_BUILD_JOBS/CMAKE_BUILD_PARALLEL_LEVEL must be auto or a positive integer (at most 2147483647).' >&2
    return 2
  }
  printf '%s\n' "$result"
}

zh_resolve_test_jobs() {
  local value=$1 build_jobs=$2 result
  if [ "$value" = auto ]; then
    [ "$build_jobs" -le 4 ] || build_jobs=4
    printf '%s\n' "$build_jobs"
    return
  fi
  result=$(zh_jobs_integer "$value") || {
    echo '[build] ZH_TEST_JOBS/CTEST_PARALLEL_LEVEL must be auto or a positive integer (at most 2147483647).' >&2
    return 2
  }
  printf '%s\n' "$result"
}

# --- CI-oriented adaptive parallelism -------------------------------------------------------
#
# The functions above are the POSIX builders' contract and are left unchanged.  The functions
# below are used by CI, where the runner's memory is often a cgroup limit smaller than
# /proc/meminfo: a fixed "-parallel 4" underuses a large runner and a hand-picked large value can
# be OOM-killed on a small one.  The calculation is pure (cpus, memory, cap) so it can be tested
# without touching the host, and zh_ci_build_jobs adds detection, override validation and logging.

# Normalize a positive integer: rejects empty, non-digits, zero, negatives and values beyond
# 2^31-1.  Prints the normalized value (leading zeroes removed) on success.
zh_positive_integer() {
  local value=$1
  case "$value" in ''|*[!0-9]*) return 1 ;; esac
  while [ "${value#0}" != "$value" ]; do value=${value#0}; done
  [ -n "$value" ] || return 1
  [ "${#value}" -le 10 ] || return 1
  [ "$value" -le 2147483647 ] || return 1
  printf '%s\n' "$value"
}

# Parse one cgroup memory file (bytes) into KiB.  Returns 1 for a missing/unreadable file, the
# cgroup v2 "max" sentinel, or the cgroup v1 "unlimited" value (~2^63).
zh_memory_file_kib() {
  local file=$1 value
  [ -r "$file" ] || return 1
  value=$(head -n 1 "$file" 2>/dev/null || true)
  case "$value" in ''|max|*[!0-9]*) return 1 ;; esac
  [ "$value" -gt 0 ] || return 1
  # 1 PiB; anything above it is the "unlimited" sentinel rather than a real budget.
  [ "$value" -lt 1125899906842624 ] || return 1
  printf '%s\n' $((value / 1024))
}

# Effective memory limit in KiB from the cgroup, or nothing when neither controller exposes a
# usable finite limit.
zh_cgroup_memory_kib() {
  local file
  for file in /sys/fs/cgroup/memory.max /sys/fs/cgroup/memory/memory.limit_in_bytes; do
    [ -r "$file" ] || continue
    zh_memory_file_kib "$file" && return 0
  done
  return 1
}

zh_proc_memory_kib() {
  awk '/^MemTotal:/ { print $2; exit }' /proc/meminfo 2>/dev/null || true
}

# zh_compute_build_jobs <cpus> <memory_kib|empty> <max>
#
# Leaves ~2 GiB for the OS and allows ~2 GiB per compiler.  An empty/unknown memory value uses at
# most two workers.  The result is always in [1, max].  No division by zero, no empty output.
zh_compute_build_jobs() {
  local cpus=${1:-} mem_kib=${2:-} max=${3:-} jobs
  cpus=$(zh_positive_integer "$cpus" 2>/dev/null) || cpus=2
  max=$(zh_positive_integer "$max" 2>/dev/null) || max=16
  case "$mem_kib" in
    ''|*[!0-9]*) jobs=2 ;;
    *)
      jobs=$(awk -v kib="$mem_kib" 'BEGIN {
        jobs = int((kib - 2097152) / 2097152)
        if (jobs < 1) jobs = 1
        print jobs
      }')
      ;;
  esac
  [ "$jobs" -le "$cpus" ] || jobs=$cpus
  [ "$jobs" -le "$max" ] || jobs=$max
  [ "$jobs" -ge 1 ] || jobs=1
  printf '%s\n' "$jobs"
}

# zh_ci_build_jobs
#
# ZH_BUILD_JOBS=auto (default) detects CPU count and effective memory and computes a safe job
# count.  An explicit positive integer is accepted up to ZH_BUILD_JOBS_MAX (default 16); malformed,
# zero and negative values are rejected with status 2 rather than silently producing a value.  All
# detection details are logged to stderr; stdout is only the number, so callers can capture it.
zh_ci_build_jobs() {
  # No ':' on purpose: unset means auto, an explicitly empty value is malformed and rejected.
  local override=${ZH_BUILD_JOBS-auto} max_raw=${ZH_BUILD_JOBS_MAX:-16} max cpus mem_kib='' mem_source=unavailable jobs value

  max=$(zh_positive_integer "$max_raw") || {
    echo "[build-jobs] ERROR: ZH_BUILD_JOBS_MAX must be a positive integer, got '${max_raw}'" >&2
    return 2
  }

  if [ "$override" != auto ]; then
    value=$(zh_positive_integer "$override") || {
      echo "[build-jobs] ERROR: ZH_BUILD_JOBS must be 'auto' or a positive integer, got '${override}'" >&2
      return 2
    }
    if [ "$value" -gt "$max" ]; then
      echo "[build-jobs] WARNING: ZH_BUILD_JOBS=${value} exceeds the safe maximum ${max}; using ${max}" >&2
      value=$max
    fi
    echo "[build-jobs] jobs=${value} override=${override} max=${max}" >&2
    printf '%s\n' "$value"
    return 0
  fi

  cpus=$(getconf _NPROCESSORS_ONLN 2>/dev/null || true)
  cpus=$(zh_positive_integer "$cpus" 2>/dev/null) || cpus=$(nproc 2>/dev/null || true)
  cpus=$(zh_positive_integer "$cpus" 2>/dev/null) || cpus=2

  case "$(uname -s 2>/dev/null)" in
    Linux)
      if mem_kib=$(zh_cgroup_memory_kib); then
        mem_source=cgroup
      elif mem_kib=$(zh_proc_memory_kib) && [ -n "$mem_kib" ]; then
        mem_source=/proc/meminfo
      else
        mem_kib=''
        mem_source=unavailable
      fi
      ;;
    Darwin)
      mem_kib=$(sysctl -n hw.memsize 2>/dev/null | awk '/^[0-9]+$/ { printf "%.0f\n", $1 / 1024 }' || true)
      if [ -n "$mem_kib" ]; then mem_source=hw.memsize; else mem_kib=''; mem_source=unavailable; fi
      ;;
  esac

  jobs=$(zh_compute_build_jobs "$cpus" "$mem_kib" "$max")
  echo "[build-jobs] cpus=${cpus}" >&2
  echo "[build-jobs] memory_kib=${mem_kib:-unknown} source=${mem_source}" >&2
  echo "[build-jobs] max=${max} jobs=${jobs} override=none" >&2
  printf '%s\n' "$jobs"
}
