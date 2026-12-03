#!/usr/bin/env bash
# Build NUchat-<version>-x86_64.AppImage with linuxdeploy and its Qt plugin.
#
#   packaging/appimage/build-appimage.sh [output-dir]
#
# Needs: cmake, a C++ compiler, Qt 6 (qmake6 on PATH or QMAKE set) with the
# QML modules NUchat imports, curl. The linuxdeploy tools are downloaded to
# $NUCHAT_APPIMAGE_TOOLS (default ~/.cache/nuchat-appimage-tools). They run
# with --appimage-extract-and-run, so FUSE is not needed.
#
# Python scripting is left out: the embedded interpreter needs the standard
# library of the exact Python version it was built against, which other
# systems do not have, and a missing standard library stops NUchat at start.
# Lua and JavaScript scripts still work.
set -euo pipefail

src="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
out="$(mkdir -p "${1:-$src/dist-test}" && cd "${1:-$src/dist-test}" && pwd)"
build="${NUCHAT_APPIMAGE_BUILD:-$src/build-appimage}"
tools="${NUCHAT_APPIMAGE_TOOLS:-$HOME/.cache/nuchat-appimage-tools}"
arch="$(uname -m)"
jobs="$(nproc 2>/dev/null || echo 2)"

mkdir -p "$tools"
fetch() {
    local name="$1" url="$2"
    if [ ! -x "$tools/$name" ]; then
        echo "Downloading $name"
        curl -fsSL --retry 3 -o "$tools/$name.part" "$url"
        chmod 755 "$tools/$name.part"
        mv "$tools/$name.part" "$tools/$name"
    fi
}
fetch "linuxdeploy-$arch.AppImage" \
    "https://github.com/linuxdeploy/linuxdeploy/releases/download/continuous/linuxdeploy-$arch.AppImage"
fetch "linuxdeploy-plugin-qt-$arch.AppImage" \
    "https://github.com/linuxdeploy/linuxdeploy-plugin-qt/releases/download/continuous/linuxdeploy-plugin-qt-$arch.AppImage"

cmake -S "$src" -B "$build" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr \
    -DCMAKE_DISABLE_FIND_PACKAGE_Python3=ON \
    ${NUCHAT_APPIMAGE_CMAKE_ARGS:-}
cmake --build "$build" --parallel "$jobs"

appdir="$build/AppDir"
rm -rf "$appdir"
DESTDIR="$appdir" cmake --install "$build"

version="$(sed -n 's/^project(NUchat VERSION \([0-9.]*\).*/\1/p' "$src/CMakeLists.txt")"
export APPIMAGE_EXTRACT_AND_RUN=1
export QML_SOURCES_PATHS="$src/qml"
# xcb is always deployed. Wayland needs the qt6-wayland plugins on the build
# machine; offscreen lets the AppImage start headless (QT_QPA_PLATFORM=offscreen).
qt_plugin_dir="$("${QMAKE:-$(command -v qmake6 || command -v qmake)}" -query QT_INSTALL_PLUGINS)"
extra_platforms="libqoffscreen.so"
if [ -e "$qt_plugin_dir/platforms/libqwayland-generic.so" ]; then
    extra_platforms="$extra_platforms;libqwayland-generic.so"
elif [ -e "$qt_plugin_dir/platforms/libqwayland.so" ]; then
    extra_platforms="$extra_platforms;libqwayland.so"
else
    echo "warning: Qt Wayland platform plugin not found; the AppImage will use XWayland" >&2
fi
export EXTRA_PLATFORM_PLUGINS="$extra_platforms"
export QMAKE="${QMAKE:-$(command -v qmake6 || command -v qmake)}"
export LDAI_OUTPUT="NUchat-$version-$arch.AppImage"
export OUTPUT="$LDAI_OUTPUT"
export PATH="$tools:$PATH"

cd "$build"
rm -f "$LDAI_OUTPUT"
"$tools/linuxdeploy-$arch.AppImage" \
    --appdir "$appdir" \
    --executable "$appdir/usr/bin/nuchat" \
    --desktop-file "$appdir/usr/share/applications/nuchat.desktop" \
    --icon-file "$src/resources/icons/nuchat.svg" \
    --plugin qt \
    --output appimage

mv -f "$build/$LDAI_OUTPUT" "$out/$LDAI_OUTPUT"
echo "Built $out/$LDAI_OUTPUT"
