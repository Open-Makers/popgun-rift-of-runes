#!/bin/bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"
PIN_FILE="${ROOT_DIR}/.popgun-sdk-version"

SDK_REPO=""
SDK_VERSION=""
SDK_ZIP=""
SDK_SHA256=""

while IFS= read -r line || [[ -n "${line}" ]]; do
  line="${line%$'\r'}"
  [[ -z "${line}" || "${line}" =~ ^[[:space:]]*# ]] && continue
  if [[ ! "${line}" =~ ^([A-Z0-9_]+)=\"?([^\"[:space:]]+)\"?$ ]]; then
    printf 'error: invalid line in .popgun-sdk-version: %s\n' "${line}" >&2
    exit 1
  fi
  key="${BASH_REMATCH[1]}"
  val="${BASH_REMATCH[2]}"
  case "${key}" in
    SDK_REPO) SDK_REPO="${val}" ;;
    SDK_VERSION) SDK_VERSION="${val}" ;;
    SDK_ZIP) SDK_ZIP="${val}" ;;
    SDK_SHA256) SDK_SHA256="${val}" ;;
    *)
      printf 'error: unknown key in .popgun-sdk-version: %s\n' "${key}" >&2
      exit 1
      ;;
  esac
done < "${PIN_FILE}"

[[ "${SDK_REPO}" == "Open-Makers/popgun-unreal-sdk" ]] || { printf 'error: unexpected SDK_REPO: %s\n' "${SDK_REPO}" >&2; exit 1; }
[[ "${SDK_VERSION}" =~ ^v[0-9]+\.[0-9]+\.[0-9]+([-.][A-Za-z0-9._-]+)?$ ]] || { printf 'error: invalid SDK_VERSION\n' >&2; exit 1; }
[[ "${SDK_ZIP}" =~ ^[A-Za-z0-9._-]+\.zip$ ]] || { printf 'error: invalid SDK_ZIP\n' >&2; exit 1; }
[[ "${SDK_SHA256}" =~ ^[0-9a-fA-F]{64}$ ]] || { printf 'error: invalid SDK_SHA256\n' >&2; exit 1; }

tmp_dir="$(mktemp -d)"
trap 'rm -rf "${tmp_dir}"' EXIT

url="https://github.com/${SDK_REPO}/releases/download/${SDK_VERSION}/${SDK_ZIP}"
archive="${tmp_dir}/${SDK_ZIP}"

printf 'Downloading %s (%s)...\n' "${SDK_ZIP}" "${SDK_VERSION}"
curl -fsSL --proto '=https' --tlsv1.2 --retry 3 --retry-delay 2 "${url}" -o "${archive}"

if command -v sha256sum >/dev/null 2>&1; then
  actual_sha="$(sha256sum "${archive}" | awk '{print $1}')"
else
  actual_sha="$(shasum -a 256 "${archive}" | awk '{print $1}')"
fi

actual_lc="$(printf '%s' "${actual_sha}" | tr '[:upper:]' '[:lower:]')"
expected_lc="$(printf '%s' "${SDK_SHA256}" | tr '[:upper:]' '[:lower:]')"
if [[ "${actual_lc}" != "${expected_lc}" ]]; then
  printf 'error: SHA256 mismatch for %s\n  expected: %s\n  actual:   %s\n' \
    "${SDK_ZIP}" "${SDK_SHA256}" "${actual_sha}" >&2
  exit 1
fi

python3 - "${archive}" "${tmp_dir}/extract" <<'PY'
import os, pathlib, stat, sys, zipfile
archive_path, out_dir = sys.argv[1], pathlib.Path(sys.argv[2]).resolve()
out_dir.mkdir(parents=True, exist_ok=True)
with zipfile.ZipFile(archive_path) as zf:
    for info in zf.infolist():
        name = info.filename
        if name.startswith("/") or name.startswith("\\") or ".." in pathlib.PurePosixPath(name).parts:
            raise SystemExit(f"error: zip-slip path rejected: {name}")
        if stat.S_ISLNK(info.external_attr >> 16):
            raise SystemExit(f"error: symlink entry rejected: {name}")
        dest = (out_dir / name).resolve()
        if out_dir not in dest.parents and dest != out_dir:
            raise SystemExit(f"error: path escapes extract root: {name}")
        if info.is_dir():
            dest.mkdir(parents=True, exist_ok=True)
        else:
            dest.parent.mkdir(parents=True, exist_ok=True)
            with zf.open(info) as src, open(dest, "wb") as dst:
                dst.write(src.read())
            mode = (info.external_attr >> 16) & 0o777
            if mode:
                os.chmod(dest, mode)
PY

rm -rf "${ROOT_DIR}/Plugins/PopgunSDK"
mkdir -p "${ROOT_DIR}/Plugins"
mv "${tmp_dir}/extract/PopgunSDK" "${ROOT_DIR}/Plugins/PopgunSDK"
printf 'Installed PopGun Unreal SDK %s into Plugins/PopgunSDK/\n' "${SDK_VERSION}"
