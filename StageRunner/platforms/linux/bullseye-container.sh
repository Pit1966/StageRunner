#!/usr/bin/env bash
set -euo pipefail

scripts=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
repo=$(cd -- "$scripts/../../.." && pwd)
work=$(realpath -m -- "${STAGERUNNER_BULLSEYE_DIR:-$repo/build-bullseye}")
root=$work/rootfs
mkdir -p "$work/data"

if [[ ! -x $root/bin/bash ]]; then
    if [[ -e $root ]]; then
        echo "Container root exists but is incomplete: $root" >&2
        exit 1
    fi
    python3 "$scripts/pull-bullseye.py" "$work"
    unpack=$(mktemp -d "$work/.rootfs.XXXXXX")
    trap 'rm -rf -- "$unpack"' EXIT
    tar -xzf "$work/bullseye-rootfs.tar.gz" --no-same-owner -C "$unpack"
    mv -T -- "$unpack" "$root"
    trap - EXIT
fi

# The slim image has no CA bundle until ca-certificates is installed.
if [[ ! -s $root/etc/ssl/certs/ca-certificates.crt ]]; then
    mkdir -p "$root/etc/ssl/certs"
    for ca in /etc/ssl/certs/ca-certificates.crt /etc/ssl/ca-bundle.pem /etc/pki/tls/certs/ca-bundle.crt; do
        if [[ -s $ca ]]; then
            cp -- "$ca" "$root/etc/ssl/certs/ca-certificates.crt"
            break
        fi
    done
fi

runner=(
    bwrap --unshare-user --uid 0 --gid 0 --unshare-pid --unshare-ipc --die-with-parent
    --clearenv --setenv HOME /root --setenv PATH /usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin
    --setenv LANG C.UTF-8 --setenv TERM "${TERM:-dumb}" --setenv BUILD_JOBS "${BUILD_JOBS:-$(nproc)}"
    --bind "$root" / --dev /dev --proc /proc --tmpfs /tmp
    --ro-bind /etc/resolv.conf /etc/resolv.conf
    --ro-bind "$repo/StageRunner" /src/StageRunner
    --ro-bind "$repo/.git" /src/.git
    --bind "$work/data" /build --chdir /build
)

# A local AppImage tool can be used without installing a package on the host.
if [[ -n ${APPIMAGETOOL:-} ]]; then
    runner+=(--ro-bind "$(realpath -- "$APPIMAGETOOL")" /usr/local/bin/appimagetool)
elif command -v linuxdeployqt >/dev/null; then
    runner+=(--ro-bind "$(realpath -- "$(command -v linuxdeployqt)")" /usr/local/bin/linuxdeployqt)
fi

if (( $# == 0 )); then
    set -- /bin/bash
fi
exec "${runner[@]}" -- "$@"
