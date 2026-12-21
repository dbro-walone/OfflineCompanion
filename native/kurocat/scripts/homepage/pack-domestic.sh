#!/usr/bin/env bash
# Package the static KuroCat homepage (homepage/) into a clean deployment tarball
# for the Beijing Alibaba Cloud Linux 4 Nginx origin.
# Excludes GitHub-Pages-only CNAME and disables macOS extended attributes /
# AppleDouble metadata export (avoids LIBARCHIVE.xattr.com.apple.provenance warnings on Linux).
#
# Usage:
#   bash scripts/homepage/pack-domestic.sh [stamp] [out_dir]

set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/../.." && pwd)"
STAMP="${1:-$(date +%Y%m%d)}"
OUT_DIR="${2:-${ROOT_DIR}/dist}"
ARCHIVE_NAME="kurocat-homepage-domestic-${STAMP}.tar.gz"
ARCHIVE_PATH="${OUT_DIR}/${ARCHIVE_NAME}"
SHA_PATH="${ARCHIVE_PATH}.sha256"

mkdir -p "${OUT_DIR}"

TAR_META_FLAGS=()
if tar --version 2>/dev/null | grep -qi 'bsdtar'; then
  TAR_META_FLAGS=(--no-xattrs --no-mac-metadata --no-acls --no-fflags)
elif tar --version 2>/dev/null | grep -qi 'gnu tar'; then
  TAR_META_FLAGS=(--no-xattrs --no-acls)
fi

COPYFILE_DISABLE=1 tar \
  "${TAR_META_FLAGS[@]}" \
  --exclude='CNAME' \
  --exclude='.DS_Store' \
  --exclude='._*' \
  -czf "${ARCHIVE_PATH}" \
  -C "${ROOT_DIR}/homepage" \
  .

if command -v shasum >/dev/null 2>&1; then
  (cd "${OUT_DIR}" && shasum -a 256 "${ARCHIVE_NAME}" > "${SHA_PATH}")
else
  (cd "${OUT_DIR}" && sha256sum "${ARCHIVE_NAME}" > "${SHA_PATH}")
fi

echo "Created: ${ARCHIVE_PATH}"
cat "${SHA_PATH}"
