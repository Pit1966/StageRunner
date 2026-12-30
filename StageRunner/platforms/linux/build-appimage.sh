#!/usr/bin/env bash
set -euo pipefail

src=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)
build=$(realpath -- "${1:-$src/../build-Desktop-Release}")
output=$(realpath -m -- "${2:-$build/appimage}")
qmake=${QMAKE:-qmake6}
qt_plugins=$("$qmake" -query QT_INSTALL_PLUGINS)
qt_version=$("$qmake" -query QT_VERSION)
version=$(sed -n 's/^#[[:blank:]]*define APPVERSION "V\([^"]*\)"/\1/p' "$build/main/configrev.h")
arch=x86_64
if [[ -z $version || $(uname -m) != "$arch" || $qt_version != 6.* ]]; then
    echo "Expected an x86-64 StageRunner build and its matching Qt 6 installation." >&2
    exit 1
fi

work=$(mktemp -d)
staging=
trap 'rm -rf -- "$work" "${staging:-$work}"' EXIT
appdir=$work/StageRunner.AppDir
mkdir -p "$output" "$appdir/usr/"{bin,lib,plugins,qtplugins} \
    "$appdir/usr/share/"{applications,icons/hicolor/64x64/apps}

if [[ -n ${APPIMAGETOOL:-} ]]; then
    packer=$(command -v "$APPIMAGETOOL")
elif command -v appimagetool >/dev/null; then
    packer=$(command -v appimagetool)
else
    deployqt=$(command -v linuxdeployqt)
    (cd "$work" && "$deployqt" --appimage-extract >/dev/null)
    packer=$work/squashfs-root/usr/bin/appimagetool
    export PATH="$work/squashfs-root/usr/lib/appimagekit:$PATH"
fi

install -m 755 "$build/main/stagerunner" "$appdir/usr/bin/"
# StageRunner searches for its I/O plugins in ../plugins.
install -m 755 "$build"/plugins/*.so "$appdir/usr/plugins/"
strip --strip-debug "$appdir/usr/bin/stagerunner" "$appdir"/usr/plugins/*.so

qt_modules=(
    platforms/libqxcb.so platforms/libqoffscreen.so
    multimedia/libffmpegmediaplugin.so sqldrivers/libqsqlite.so
)
optional_qt_modules=(
    platforms/libqwayland.so
    xcbglintegrations/libqxcb-egl-integration.so xcbglintegrations/libqxcb-glx-integration.so
    wayland-shell-integration/libxdg-shell.so
    wayland-decoration-client/libbradient.so
    wayland-graphics-integration-client/libqt-plugin-wayland-egl.so
    platforminputcontexts/libcomposeplatforminputcontextplugin.so
    platforminputcontexts/libibusplatforminputcontextplugin.so
    imageformats/libqjpeg.so imageformats/libqgif.so imageformats/libqsvg.so
    imageformats/libqtiff.so imageformats/libqwebp.so imageformats/libqico.so
    tls/libqcertonlybackend.so tls/libqopensslbackend.so
)
for plugin in "${optional_qt_modules[@]}"; do
    if [[ -f $qt_plugins/$plugin ]]; then
        qt_modules+=("$plugin")
    fi
done
for plugin in "${qt_modules[@]}"; do
    install -D -m 755 "$qt_plugins/$plugin" "$appdir/usr/qtplugins/$plugin"
done

# StageRunner reads only media.track[1].Duration from MediaInfo's JSON.
# FFprobe supplies this value even on systems without the mediainfo CLI.
install -m 755 "$(command -v ffprobe)" "$appdir/usr/bin/"
cat > "$appdir/usr/bin/mediainfo" <<'PROBE'
#!/usr/bin/env -S -u LD_LIBRARY_PATH /bin/sh
set -eu
[ "$#" -eq 2 ] && [ "$1" = --output=JSON ] || exit 2
# Keep the host shell's libraries separate from FFprobe's bundled libraries.
bin=${0%/*}
duration=$(LD_LIBRARY_PATH="$bin/../lib" "$bin/ffprobe" -v error -show_entries format=duration \
    -of default=noprint_wrappers=1:nokey=1 -i "$2")
case "$duration" in
    ''|*[!0-9.]*) exit 1 ;;
esac
printf '{"media":{"track":[{},{"Duration":"%s"}]}}\n' "$duration"
PROBE
chmod +x "$appdir/usr/bin/mediainfo"

# Resolve the recursive dependencies using generic system libraries.
export LC_ALL=C
unset LD_LIBRARY_PATH
elfs=("$appdir/usr/bin/stagerunner" "$appdir/usr/bin/ffprobe" "$appdir"/usr/plugins/*.so)
for plugin in "${qt_modules[@]}"; do
    elfs+=("$appdir/usr/qtplugins/$plugin")
done
ldd "${elfs[@]}" > "$work/deps"
if rg '=> not found' "$work/deps"; then
    exit 1
fi
awk '$2 == "=>" && $3 ~ /^\// { print $1, $3 }' "$work/deps" | sort -u > "$work/libraries"
while read -r name library; do
    case "$name" in
        # The target system supplies glibc and the graphics driver interface.
        ld-linux-*.so.*|libc.so.*|libm.so.*|libmvec.so.*|libdl.so.*|libpthread.so.*|librt.so.*|libresolv.so.*|libutil.so.*|libanl.so.*|libnss_*.so.*|libGL.so.*|libGLX.so.*|libEGL.so.*|libGLdispatch.so.*|libOpenGL.so.*|libdrm.so.*|libgbm.so.*|libvulkan.so.*)
            continue ;;
    esac
    # Leap may resolve libz to either zlib or its zlib-ng compatibility build.
    # Use the system default consistently for the single bundled SONAME.
    if [[ $name == libz.so.1 && $library == */zlib-ng-compat/* ]]; then
        library=${library%/zlib-ng-compat/*}/$name
    fi
    generic=${library%/glibc-hwcaps/*}
    if [[ $generic != "$library" && -f $generic/$name ]]; then
        library=$generic/$name
    fi
    if [[ -e $appdir/usr/lib/$name ]] && ! cmp -s "$library" "$appdir/usr/lib/$name"; then
        echo "Conflicting libraries for $name at $library" >&2
        exit 1
    fi
    cp -L -- "$library" "$appdir/usr/lib/$name"
done < "$work/libraries"

check_glibc_version() {
    local required
    required=$(readelf --version-info --wide "$@" |
        awk '/Version needs section/ { needed = 1; next }
             /^File:/ || /Version (definition|symbols) section/ { needed = 0 }
             needed { for (i = 1; i < NF; i++) if ($i == "Name:" && $(i+1) ~ /^GLIBC_[0-9]/) print substr($(i+1), 7) }' |
        sort -Vu | tail -n 1)
    if [[ -n $required && $(printf '%s\n' "$required" "$MAX_GLIBC_VERSION" | sort -V | tail -n 1) != "$MAX_GLIBC_VERSION" ]]; then
        echo "Package requires glibc $required, above the configured limit of $MAX_GLIBC_VERSION." >&2
        return 1
    fi
}

if [[ -n ${MAX_GLIBC_VERSION:-} ]]; then
    check_glibc_version "${elfs[@]}" "$appdir"/usr/lib/*
fi

cat > "$appdir/usr/bin/qt.conf" <<'CONF'
[Paths]
Prefix = ..
Plugins = qtplugins
CONF

cat > "$appdir/AppRun" <<'RUN'
#!/bin/sh
set -eu
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
export LD_LIBRARY_PATH="$here/usr/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
unset QT_PLUGIN_PATH QT_QPA_PLATFORM_PLUGIN_PATH
export PATH="$here/usr/bin:$PATH"
export QT_MEDIA_BACKEND=ffmpeg
exec "$here/usr/bin/stagerunner" "$@"
RUN
chmod +x "$appdir/AppRun"

cat > "$appdir/stagerunner.desktop" <<DESKTOP
[Desktop Entry]
Type=Application
Name=StageRunner
Comment=Audio, Video und Licht für die Bühne
Exec=stagerunner
Icon=stagerunner
Terminal=false
Categories=AudioVideo;
X-AppImage-Version=$version
DESKTOP
cp "$appdir/stagerunner.desktop" "$appdir/usr/share/applications/"
cp "$src/gfx/icon/appicon_stagerunner_64x64.png" "$appdir/stagerunner.png"
cp "$appdir/stagerunner.png" "$appdir/usr/share/icons/hicolor/64x64/apps/"
ln -s stagerunner.png "$appdir/.DirIcon"

if ! LD_LIBRARY_PATH="$appdir/usr/lib" ldd -r "${elfs[@]}" > "$work/bundled-deps" 2>&1 ||
    rg 'not found|undefined symbol' "$work/bundled-deps"; then
    tail -n 25 "$work/bundled-deps" >&2
    exit 1
fi
artifact=StageRunner-$version-$arch.AppImage
staging=$(mktemp -d "$output/.stagerunner.XXXXXX")
ARCH=$arch APPIMAGE_EXTRACT_AND_RUN=1 "$packer" -n "$appdir" "$staging/$artifact"
if [[ -n ${MAX_GLIBC_VERSION:-} ]]; then
    check_glibc_version "$staging/$artifact"
fi
mv -f -- "$staging/$artifact" "$output/$artifact"
printf '%s\n' "$output/$artifact"
