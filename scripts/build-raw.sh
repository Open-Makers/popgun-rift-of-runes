#!/bin/bash
set -euo pipefail

# Build raw macOS Rift of Runes (MobaArena) Shipping bundle locally on macOS,
# upload to this repo's prerelease `build-cache`, and write build-cache.json.
# Usage: ./scripts/build-raw.sh [--ue-root <dir>] [--allow-dirty] [--no-upload]

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
readonly SCRIPT_DIR
REPO_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"
readonly REPO_ROOT

CLEANUP_WORK_DIR=""
cleanup() {
  if [[ -n "${CLEANUP_WORK_DIR}" && -d "${CLEANUP_WORK_DIR}" ]]; then
    rm -rf "${CLEANUP_WORK_DIR}"
  fi
}

sha256_file() {
  if command -v shasum >/dev/null 2>&1; then
    shasum -a 256 "$1" | awk '{print $1}'
  elif command -v sha256sum >/dev/null 2>&1; then
    sha256sum "$1" | awk '{print $1}'
  else
    printf 'error: neither shasum nor sha256sum found\n' >&2
    return 1
  fi
}

assert_universal_macho() {
  local bin_path="$1"
  local archs
  archs=" $(lipo -archs "${bin_path}") "
  if [[ "${archs}" != *" x86_64 "* || "${archs}" != *" arm64 "* ]]; then
    printf 'error: %s is not universal (x86_64 + arm64); got:%s\n' "${bin_path}" "${archs}" >&2
    exit 1
  fi
}

main() {
  local ue_root="${UE_ROOT:-/Users/Shared/Epic Games/UE_5.9}"
  local allow_dirty=0
  local no_upload=0
  local cache_repo="${POPGUN_GAME_REPO:-Open-Makers/popgun-rift-of-runes}"

  while [[ $# -gt 0 ]]; do
    case "$1" in
      --ue-root) ue_root="${2:-}"; shift 2 ;;
      --allow-dirty) allow_dirty=1; shift ;;
      --no-upload) no_upload=1; shift ;;
      -h|--help)
        printf 'Usage: %s [--ue-root <dir>] [--allow-dirty] [--no-upload]\n' "${0##*/}" >&2
        exit 0
        ;;
      *)
        printf 'error: unknown argument: %s\n' "$1" >&2
        exit 2
        ;;
    esac
  done

  if [[ "$(uname -s)" != "Darwin" ]]; then
    printf 'error: build-raw.sh must run on macOS\n' >&2
    exit 1
  fi
  if [[ "${no_upload}" -eq 0 && "${allow_dirty}" -eq 1 ]]; then
    printf 'error: --allow-dirty requires --no-upload\n' >&2
    exit 1
  fi

  local cmd
  for cmd in ditto python3 shasum lipo git; do
    command -v "${cmd}" >/dev/null 2>&1 || { printf 'error: required command not found: %s\n' "${cmd}" >&2; exit 1; }
  done
  if [[ "${no_upload}" -eq 0 ]]; then
    command -v gh >/dev/null 2>&1 || { printf 'error: required command not found: gh\n' >&2; exit 1; }
  fi

  local source_tree_sha256
  if [[ "${allow_dirty}" -eq 0 ]]; then
    source_tree_sha256="$("${SCRIPT_DIR}/source-tree-sha.sh" --check-clean)"
  else
    source_tree_sha256="$("${SCRIPT_DIR}/source-tree-sha.sh")"
  fi
  local short_hash="${source_tree_sha256:0:16}"
  printf 'Rift of Runes source_tree_sha256: %s\n' "${source_tree_sha256}"

  local run_uat="${ue_root}/Engine/Build/BatchFiles/RunUAT.sh"
  [[ -x "${run_uat}" ]] || { printf 'error: RunUAT.sh not executable: %s\n' "${run_uat}" >&2; exit 1; }

  local work_dir
  work_dir="$(mktemp -d)"
  CLEANUP_WORK_DIR="${work_dir}"
  trap cleanup EXIT

  "${SCRIPT_DIR}/install-sdk.sh"
  local ffi_src="${REPO_ROOT}/Plugins/PopgunSDK/Source/ThirdParty/popgun_ffi/lib/Mac/libpopgun_ffi.dylib"
  [[ -s "${ffi_src}" ]] || { printf 'error: missing %s\n' "${ffi_src}" >&2; exit 1; }
  assert_universal_macho "${ffi_src}"

  local uproject="${REPO_ROOT}/MobaArena.uproject"
  printf '==> Cooking, building & staging Rift of Runes Shipping (Mac)...\n'
  "${run_uat}" BuildCookRun \
    -project="${uproject}" \
    -noP4 \
    -targetplatform=Mac \
    -platform=Mac \
    -clientconfig=Shipping \
    -cook \
    -allmaps \
    -build \
    -stage \
    -pak \
    -utf8output

  local src_staged_app
  src_staged_app="$(find "${REPO_ROOT}/Saved/StagedBuilds/Mac" -maxdepth 1 -name '*.app' -type d | head -n 1)"
  [[ -n "${src_staged_app}" && -d "${src_staged_app}" ]] || { printf 'error: staged .app not found\n' >&2; exit 1; }

  local staged_app="${work_dir}/Rift of Runes.app"
  ditto "${src_staged_app}" "${staged_app}"

  local dylib_dst
  local dylib_count=0
  while IFS= read -r -d '' dylib_dst; do
    cp -f "${ffi_src}" "${dylib_dst}"
    chmod 0755 "${dylib_dst}"
    dylib_count=$((dylib_count + 1))
  done < <(find "${staged_app}/Contents" -name 'libpopgun_ffi.dylib' -type f -print0)
  if [[ "${dylib_count}" -eq 0 ]]; then
    mkdir -p "${staged_app}/Contents/MacOS"
    cp -f "${ffi_src}" "${staged_app}/Contents/MacOS/libpopgun_ffi.dylib"
    chmod 0755 "${staged_app}/Contents/MacOS/libpopgun_ffi.dylib"
  fi

  mkdir -p "${staged_app}/Contents/Resources"
  printf '%s\n' "${source_tree_sha256}" > "${staged_app}/Contents/Resources/.popgun-source-tree-sha"
  cp -f "${REPO_ROOT}/CREDITS.txt" "${staged_app}/Contents/Resources/CREDITS.txt"

  local macos_asset="rift-of-runes-macos-raw-${short_hash}.zip"
  local raw_zip="${work_dir}/${macos_asset}"
  ditto -c -k --sequesterRsrc --keepParent "${staged_app}" "${raw_zip}"
  local macos_sha
  macos_sha="$(sha256_file "${raw_zip}")"
  printf 'Built %s (sha256: %s)\n' "${macos_asset}" "${macos_sha}"

  if [[ "${no_upload}" -eq 1 ]]; then
    printf 'Skipping upload (--no-upload).\n'
    return 0
  fi

  local cache_tag="build-cache"
  if ! git -C "${REPO_ROOT}" ls-remote --tags origin "refs/tags/${cache_tag}" | grep -q "refs/tags/${cache_tag}$"; then
    local empty_tree orphan_commit
    empty_tree="$(git -C "${REPO_ROOT}" hash-object -t tree /dev/null)"
    orphan_commit="$(printf 'Rift of Runes raw build cache anchor\n' | git -C "${REPO_ROOT}" commit-tree "${empty_tree}")"
    git -C "${REPO_ROOT}" push origin "${orphan_commit}:refs/tags/${cache_tag}"
  fi

  if ! gh release view "${cache_tag}" --repo "${cache_repo}" >/dev/null 2>&1; then
    gh release create "${cache_tag}" \
      --repo "${cache_repo}" \
      --prerelease \
      --title "Raw Build Cache (Internal CI)" \
      --notes "Content-addressed raw Rift of Runes macOS Shipping bundles for GitHub-hosted CI packaging."
  fi

  local existing
  existing="$(gh api "repos/${cache_repo}/releases/tags/${cache_tag}" --jq ".assets[] | select(.name == \"${macos_asset}\") | .id" || true)"
  if [[ -n "${existing}" ]]; then
    printf 'Reusing existing immutable cache asset %s; verifying stored SHA-256...\n' "${macos_asset}"
    local remote_digest
    remote_digest="$(gh api "repos/${cache_repo}/releases/tags/${cache_tag}" --jq ".assets[] | select(.name == \"${macos_asset}\") | .digest // empty" || true)"
    if [[ "${remote_digest}" =~ ^sha256:([0-9a-fA-F]{64})$ ]]; then
      macos_sha="$(printf '%s' "${BASH_REMATCH[1]}" | tr '[:upper:]' '[:lower:]')"
    else
      local verify_dir="${work_dir}/verify"
      mkdir -p "${verify_dir}"
      gh release download "${cache_tag}" --repo "${cache_repo}" --pattern "${macos_asset}" --dir "${verify_dir}"
      macos_sha="$(sha256_file "${verify_dir}/${macos_asset}")"
    fi
  else
    gh release upload "${cache_tag}" "${raw_zip}" --repo "${cache_repo}"
  fi

  python3 - "${REPO_ROOT}/build-cache.json" "${source_tree_sha256}" "${cache_tag}" "${macos_asset}" "${macos_sha}" <<'PY'
import json, pathlib, sys
out, tree_sha, tag, asset, sha = sys.argv[1:6]
data = {
    "schema_version": 1,
    "source_tree_sha256": tree_sha,
    "cache_release_tag": tag,
    "assets": {
        "macos": {"name": asset, "sha256": sha},
    },
}
pathlib.Path(out).write_text(json.dumps(data, indent=2) + "\n", encoding="utf-8")
PY

  printf 'Updated build-cache.json. Commit and push it before tagging a release.\n'
}

main "$@"
