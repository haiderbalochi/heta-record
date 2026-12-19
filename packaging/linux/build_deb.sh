#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
BUILD_DIR="${ROOT_DIR}/build-linux-release"
PKG_ROOT="$(mktemp -d /tmp/hetarecord-deb.XXXXXX)"
OUT_DEB="${ROOT_DIR}/HetaRecord-1.0.1-amd64.deb"

trap 'rm -rf "${PKG_ROOT}"' EXIT

echo "==> Configuring Release build..."
cmake -S "${ROOT_DIR}" -B "${BUILD_DIR}" -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX=/usr \
  -DHETA_BUILD_TESTS=OFF

echo "==> Building Heta Record..."
cmake --build "${BUILD_DIR}" -j"$(nproc)"

echo "==> Staging Debian package filesystem..."
rm -rf "${PKG_ROOT}"
DESTDIR="${PKG_ROOT}" cmake --install "${BUILD_DIR}"
strip --strip-unneeded "${PKG_ROOT}/usr/bin/heta-record"

mkdir -p "${PKG_ROOT}/DEBIAN"
mkdir -p "${PKG_ROOT}/debian"

# Dummy minimal debian/control so dpkg-shlibdeps resolves exact runtime package dependencies
cat > "${PKG_ROOT}/debian/control" <<'EOF'
Source: hetarecord
Section: video
Priority: optional
Maintainer: Heta Record Team <support@hetarecord.org>

Package: hetarecord
Architecture: amd64
EOF

SHLIBS_DEPS=$(cd "${PKG_ROOT}" && dpkg-shlibdeps -O usr/bin/heta-record | sed 's/^shlibs:Depends=//')
rm -rf "${PKG_ROOT}/debian"

INSTALLED_KB=$(du -sk "${PKG_ROOT}/usr" | awk '{print $1}')

cat > "${PKG_ROOT}/DEBIAN/control" <<EOF
Package: hetarecord
Version: 1.0.1
Section: video
Priority: optional
Architecture: amd64
Installed-Size: ${INSTALLED_KB}
Maintainer: Heta Record Team <support@hetarecord.org>
Depends: ${SHLIBS_DEPS}, ffmpeg, qt6-qpa-plugins
Recommends: pipewire, pipewire-pulse, xdg-desktop-portal
Description: Lightweight professional desktop screen recorder
 Heta Record is a native C++17 / Qt 6 / FFmpeg desktop screen and window
 recorder optimized for low-resource PCs (4 GB RAM, dual-core CPUs, and
 integrated graphics). Supports window/display capture, independent desktop
 and per-application audio capture, and post-recording Lanczos upscaling.
EOF

chmod 0755 "${PKG_ROOT}/DEBIAN"
chmod 0644 "${PKG_ROOT}/DEBIAN/control"

echo "==> Building ${OUT_DEB}..."
dpkg-deb --root-owner-group --build "${PKG_ROOT}" "${OUT_DEB}"

echo "==> Package created: ${OUT_DEB}"
dpkg-deb --info "${OUT_DEB}"
dpkg-deb --contents "${OUT_DEB}"
