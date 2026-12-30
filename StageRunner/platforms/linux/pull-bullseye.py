#!/usr/bin/env python3
"""Download the pinned official Docker Library Debian 11 amd64 root filesystem."""

import hashlib
import json
from pathlib import Path
import sys
import urllib.request

REGISTRY = "https://registry-1.docker.io/v2/library/debian"
TOKEN_URL = "https://auth.docker.io/token?service=registry.docker.io&scope=repository:library/debian:pull"
MANIFEST = "sha256:70509c95d1857a3704c0a5d92ee2e0adac95f612a9386889d70760bfd7c1ebba"


def download_rootfs(directory: Path) -> None:
    with urllib.request.urlopen(TOKEN_URL, timeout=30) as response:
        token = json.load(response)["token"]

    def fetch(path, accept=None):
        headers = {"Authorization": f"Bearer {token}"}
        if accept:
            headers["Accept"] = accept
        request = urllib.request.Request(REGISTRY + path, headers=headers)
        return urllib.request.urlopen(request, timeout=90)

    with fetch("/manifests/" + MANIFEST, "application/vnd.oci.image.manifest.v1+json") as response:
        manifest = response.read()
    if "sha256:" + hashlib.sha256(manifest).hexdigest() != MANIFEST:
        raise ValueError("Unexpected Debian manifest checksum")

    layers = json.loads(manifest)["layers"]
    if len(layers) != 1:
        raise ValueError("Expected a single layer for the official Debian slim image")
    expected = layers[0]["digest"]
    archive = directory / "bullseye-rootfs.tar.gz"
    partial = archive.with_suffix(".part")
    checksum = hashlib.sha256()
    try:
        with fetch("/blobs/" + expected) as response, partial.open("wb") as target:
            while chunk := response.read(1024 * 1024):
                checksum.update(chunk)
                target.write(chunk)
        if "sha256:" + checksum.hexdigest() != expected:
            raise ValueError("Unexpected Debian filesystem checksum")
        partial.replace(archive)
    finally:
        partial.unlink(missing_ok=True)


if __name__ == "__main__":
    download_rootfs(Path(sys.argv[1]))
