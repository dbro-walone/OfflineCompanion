#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")" && pwd)"
VERSION="${1:-1.1.0}"
ARCH="$(dpkg --print-architecture)"
PKG_DIR="$(mktemp -d)"
trap 'rm -rf "$PKG_DIR"' EXIT

if [ ! -x "$ROOT/kurocat" ]; then
    "$ROOT/build.sh"
fi

mkdir -p \
    "$PKG_DIR/DEBIAN" \
    "$PKG_DIR/usr/bin" \
    "$PKG_DIR/usr/lib/udev/rules.d" \
    "$PKG_DIR/usr/share/applications" \
    "$PKG_DIR/usr/share/icons/hicolor/scalable/apps"

cp "$ROOT/kurocat" "$PKG_DIR/usr/bin/kurocat"
chmod 755 "$PKG_DIR/usr/bin/kurocat"
cp "$ROOT/99-kurocat-input-uaccess.rules" "$PKG_DIR/usr/lib/udev/rules.d/99-kurocat-input-uaccess.rules"
chmod 644 "$PKG_DIR/usr/lib/udev/rules.d/99-kurocat-input-uaccess.rules"
cp "$ROOT/kurocat.desktop" "$PKG_DIR/usr/share/applications/kurocat.desktop"
cp "$ROOT/kurocat.svg" "$PKG_DIR/usr/share/icons/hicolor/scalable/apps/kurocat.svg"

INSTALLED_KB="$(du -sk "$PKG_DIR/usr" | cut -f1)"

# Kylin's / UOS's package installers are stricter than dpkg: use a real e-mail in Maintainer,
# accept the Ubuntu 24.04+/Debian 13 "t64" GTK package name, and state the glibc floor so an
# incompatible system gets a clear dependency message instead of a silently broken install.
cat > "$PKG_DIR/DEBIAN/control" <<EOF
Package: kurocat
Version: ${VERSION}
Section: utils
Priority: optional
Architecture: ${ARCH}
Installed-Size: ${INSTALLED_KB}
Depends: libc6 (>= 2.28), libgtk-3-0 (>= 3.22) | libgtk-3-0t64, libcairo2, libx11-6, libxi6, udev | systemd
Maintainer: chanke17 <chanke17@users.noreply.github.com>
Homepage: https://github.com/chanke17/KuroCat
Description: KuroCat native desktop keyboard & mouse cat pet
 Lightweight 60fps transparent desktop pet supporting full-state keyboard and
 mouse capture for typing and gaming (XInput2 + evdev), 2.5D head tracking,
 hunting dilated eyes, petting interactions, and Black/Siamese skins.
 Compatible with Ubuntu, Debian, Deepin, UnionTech UOS, and Kylin OS.
EOF

cat > "$PKG_DIR/DEBIAN/postinst" <<'EOF'
#!/bin/sh
set -e
if command -v udevadm >/dev/null 2>&1; then
    udevadm control --reload-rules || true
    udevadm trigger --subsystem-match=input || true
fi
exit 0
EOF

cat > "$PKG_DIR/DEBIAN/postrm" <<'EOF'
#!/bin/sh
set -e
if command -v udevadm >/dev/null 2>&1; then
    udevadm control --reload-rules || true
    udevadm trigger --subsystem-match=input || true
fi
exit 0
EOF

# mktemp -d creates a 0700 directory; dpkg-deb rejects that under a strict umask.
chmod -R u=rwX,go=rX "$PKG_DIR"
chmod 755 "$PKG_DIR/usr/bin/kurocat" "$PKG_DIR/DEBIAN/postinst" "$PKG_DIR/DEBIAN/postrm"
chmod 644 "$PKG_DIR/usr/lib/udev/rules.d/99-kurocat-input-uaccess.rules"

OUT_DEB="$ROOT/KuroCat-Linux-${ARCH}.deb"
dpkg-deb --build --root-owner-group "$PKG_DIR" "$OUT_DEB"
dpkg-deb -c "$OUT_DEB" | grep -E '^-rw-r--r--[[:space:]]+root/root[[:space:]].*usr/lib/udev/rules\.d/99-kurocat-input-uaccess\.rules$'
echo "Depends: $(dpkg-deb -f "$OUT_DEB" Depends)"
echo "==> Packaged Debian/UOS installer: $OUT_DEB ($(du -h "$OUT_DEB" | cut -f1))"
