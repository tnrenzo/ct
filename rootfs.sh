#!/usr/bin/env bash
set -e -o pipefail -x

URL="https://dl-cdn.alpinelinux.org/alpine/v3.25/releases/x86_64/alpine-minirootfs-3.25.1-x86_64.tar.gz"
OUT="./alpine-rootfs.tar.gz"

if command -v curl >/dev/null 2>&1; then
    curl -fL -o "$OUT" "$URL"
elif command -v wget >/dev/null 2>&1; then
    wget -O "$OUT" "$URL"
else
    echo "Install curl or wget"
    exit 1
fi

if command -v tar >/dev/null 2>&1; then
    mkdir ./alpine-rootfs/
    tar -xvf alpine-rootfs.tar.gz -C ./alpine-rootfs/
else
    echo "Install tar"
    exit 1
fi
