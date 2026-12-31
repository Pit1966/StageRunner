#!/usr/bin/env bash
set -euo pipefail

[[ $(getconf GNU_LIBC_VERSION) == "glibc 2.31" ]] || {
    echo 'Run this script in the Debian 11 build container.' >&2
    exit 1
}
jobs=${BUILD_JOBS:-4}
qt_version=6.11.3
ffmpeg_version=7.1.5
ffmpeg_sha256=de668509caf9e35e3cd162473441fdb29538c6d96ed080292b3cf9e6fc5d558f
qt=/opt/qt-$qt_version
ffmpeg=/opt/ffmpeg-$ffmpeg_version
src=/src/StageRunner
sources=/build/sources
mkdir -p "$sources"

setup() {
    export DEBIAN_FRONTEND=noninteractive
    cat > /etc/apt/sources.list <<'SOURCES'
deb https://deb.debian.org/debian bullseye main
deb [check-valid-until=no] https://archive.debian.org/debian-security bullseye-security main
SOURCES
    # fontconfig's maintainer script otherwise tries to chown this to an unmapped group.
    mkdir -p /usr/local/share/fonts
    apt-get -o APT::Sandbox::User=root update
    apt-get -o APT::Sandbox::User=root install -y --no-install-recommends \
        ca-certificates curl g++ git make ninja-build nasm pkg-config perl python3-venv \
        xz-utils ripgrep file desktop-file-utils squashfs-tools \
        libasound2-dev libpulse-dev libsdl2-dev libsdl2-mixer-dev libusb-1.0-0-dev \
        libudev-dev libftdi1-dev libdbus-1-dev libfontconfig1-dev libfreetype-dev \
        libegl1-mesa-dev libgl1-mesa-dev libglib2.0-dev libssl-dev libsqlite3-dev \
        libjpeg-dev libtiff-dev libwebp-dev \
        libwayland-dev wayland-protocols libxkbcommon-dev libxkbcommon-x11-dev libx11-xcb-dev \
        libxcb-cursor-dev libxcb-glx0-dev libxcb-icccm4-dev libxcb-image0-dev \
        libxcb-keysyms1-dev libxcb-randr0-dev libxcb-render-util0-dev libxcb-shape0-dev \
        libxcb-shm0-dev libxcb-sync-dev libxcb-util-dev libxcb-xfixes0-dev libxcb-xinerama0-dev \
        libxcb-xinput-dev libxcb-xkb-dev libxrender-dev libxext-dev libxi-dev libxrandr-dev
    python3 -m venv /opt/build-tools
    /opt/build-tools/bin/pip install --disable-pip-version-check 'cmake==3.31.6'
}

fetch() {
    local url=$1 archive=${1##*/}
    if [[ ! -f $sources/$archive ]]; then
        curl --fail --location --retry 3 "$url" -o "$sources/$archive.part"
        mv "$sources/$archive.part" "$sources/$archive"
    fi
}

build_ffmpeg() (
    cd "$sources"
    archive=ffmpeg-$ffmpeg_version.tar.xz
    fetch "https://ffmpeg.org/releases/$archive"
    printf '%s  %s\n' "$ffmpeg_sha256" "$archive" | sha256sum --check
    [[ -x ffmpeg-$ffmpeg_version/configure ]] || tar --no-same-owner -xf "$archive"
    mkdir -p /build/ffmpeg
    cd /build/ffmpeg
    "$sources/ffmpeg-$ffmpeg_version/configure" --prefix="$ffmpeg" \
        --enable-shared --disable-static --disable-doc --disable-debug --disable-ffplay --disable-autodetect --enable-nonfree
    make -j"$jobs"
    make install
    printf '%s\n' "$ffmpeg/lib" > /etc/ld.so.conf.d/stagerunner-ffmpeg.conf
    ldconfig
)

build_qt_module() (
    local module=$1 archive=$1-everywhere-src-$qt_version.tar.xz checksum
    local url=https://download.qt.io/official_releases/qt/6.11/$qt_version/submodules
    shift
    cd "$sources"
    fetch "$url/$archive"
    fetch "$url/$archive.sha256"
    read -r checksum _ < "$archive.sha256"
    printf '%s  %s\n' "$checksum" "$archive" | sha256sum --check
    [[ -x $module-everywhere-src-$qt_version/configure ]] || tar --no-same-owner -xf "$archive"
    local source=$sources/$module-everywhere-src-$qt_version
    local build=/build/qt/$module
    mkdir -p "$build"
    cd "$build"
    if [[ $module == qtbase ]]; then
        "$source/configure" -prefix "$qt" -release -opensource -confirm-license \
            -nomake examples -nomake tests -xcb -openssl-runtime
    else
        "$qt/bin/qt-configure-module" "$source" -- -DQT_BUILD_EXAMPLES=OFF -DQT_BUILD_TESTS=OFF "$@"
    fi
    cmake --build . --parallel "$jobs"
    cmake --install .
    touch "$build/.installed"
)

build_dependencies() {
    export PATH="/opt/build-tools/bin:$PATH"
    [[ -x $ffmpeg/bin/ffprobe ]] || build_ffmpeg
    local module
    for module in qtbase qtsvg qtimageformats qtshadertools qtserialport qtmultimedia; do
        if [[ ! -f /build/qt/$module/.installed ]]; then
            if [[ $module == qtmultimedia ]]; then
                build_qt_module "$module" -DFFMPEG_DIR="$ffmpeg"
            else
                build_qt_module "$module"
            fi
        fi
    done
    printf '%s\n' "$qt/lib" > /etc/ld.so.conf.d/stagerunner-qt.conf
    ldconfig
}

build_appimage() {
    export PATH="$ffmpeg/bin:$qt/bin:$PATH"
    local build=/build/stagerunner output=/build/appimage
    mkdir -p "$build" "$output"
    cd "$build"
    "$qt/bin/qmake" "$src/StageRunner.pro" CONFIG-=debug CONFIG+=release
    make -j"$jobs"
    QMAKE="$qt/bin/qmake" MAX_GLIBC_VERSION=2.31 "$src/platforms/linux/build-appimage.sh" "$build" "$output"
}

case ${1:-all} in
    setup) setup ;;
    dependencies) build_dependencies ;;
    appimage) build_appimage ;;
    all) setup; build_dependencies; build_appimage ;;
    *) echo "Usage: $0 [setup|dependencies|appimage|all]" >&2; exit 2 ;;
esac
