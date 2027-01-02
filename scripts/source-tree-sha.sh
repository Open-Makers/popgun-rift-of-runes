#!/bin/bash
set -euo pipefail

# Deterministic SHA-256 of tracked inputs affecting the cached raw Rift of Runes macOS build.
# Excludes ProjectVersion lines in Config/DefaultGame.ini so version bumps do not invalidate the cache.

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
readonly SCRIPT_DIR
REPO_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"
readonly REPO_ROOT

sha256_stdin() {
  if command -v shasum >/dev/null 2>&1; then
    shasum -a 256 | awk '{print $1}'
  elif command -v sha256sum >/dev/null 2>&1; then
    sha256sum | awk '{print $1}'
  else
    printf 'error: neither shasum nor sha256sum found\n' >&2
    return 1
  fi
}

main() {
  local check_clean=0
  while [[ $# -gt 0 ]]; do
    case "$1" in
      --check-clean) check_clean=1; shift ;;
      -h|--help)
        printf 'Usage: %s [--check-clean]\n' "${0##*/}" >&2
        exit 0
        ;;
      *)
        printf 'error: unknown argument: %s\n' "$1" >&2
        exit 2
        ;;
    esac
  done

  local -a paths=(
    "MobaArena.uproject"
    "Config"
    "Source"
    "CREDITS.txt"
    ".popgun-sdk-version"
  )

  if [[ "${check_clean}" -eq 1 ]]; then
    local dirty
    dirty="$(git -C "${REPO_ROOT}" status --porcelain -- "${paths[@]}")"
    if [[ -n "${dirty}" ]]; then
      printf 'error: tracked Rift of Runes inputs have uncommitted changes:\n%s\n' "${dirty}" >&2
      exit 1
    fi
  fi

  local file_list
  file_list="$(git -C "${REPO_ROOT}" ls-files -- "${paths[@]}" | LC_ALL=C sort)"
  if [[ -z "${file_list}" ]]; then
    printf 'error: no tracked Rift of Runes files found\n' >&2
    exit 1
  fi

  local rel blob_hash
  while IFS= read -r rel; do
    [[ -n "${rel}" ]] || continue
    if [[ "${rel}" == "Config/DefaultGame.ini" ]]; then
      blob_hash="$(grep -vE '^ProjectVersion=' "${REPO_ROOT}/${rel}" | sha256_stdin)"
    else
      blob_hash="$(sha256_stdin < "${REPO_ROOT}/${rel}")"
    fi
    printf '%s  %s\n' "${blob_hash}" "${rel}"
  done <<< "${file_list}" | sha256_stdin
}

main "$@"
