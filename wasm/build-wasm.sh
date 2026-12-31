#!/usr/bin/env bash
# usage (inside the image of ./Dockerfile): build-wasm.sh WORKDIR
set -euo pipefail
here=$(cd -- "$(dirname -- "$0")" && pwd)
work=$(mkdir -p -- "$1" && cd -- "$1" && pwd)
"$here/build-deps.sh" "$work"

fonts=$work/fonts
if [ ! -e "$fonts/DejaVuSans.ttf" ]; then
    mkdir -p "$fonts"
    curl -fsSL https://github.com/dejavu-fonts/dejavu-fonts/releases/download/version_2_37/dejavu-fonts-ttf-2.37.tar.bz2 |
        tar xj -C "$fonts" --strip-components=2 --wildcards '*/ttf/DejaVuSans.ttf' '*/ttf/DejaVuSans-Bold.ttf' \
            '*/ttf/DejaVuSerif.ttf' '*/ttf/DejaVuSansMono.ttf'
fi
PKG_CONFIG=$work/pkg-config emcmake cmake -S "$here" -B "$work/core" -G Ninja -DCMAKE_BUILD_TYPE=Release -DFONT_DIR="$fonts" -DFONT_CONFIG="$work/prefix/etc/fonts/fonts.conf" \
    -DCMAKE_FIND_ROOT_PATH="$work/prefix" -DCORE_LINK_FLAGS="${CORE_LINK_FLAGS:-}"
cmake --build "$work/core" -- -k 0
mkdir -p "$work/web"
cp "$work"/core/xournalpp-{core,tools}.{js,wasm} "$work/web/"
ls -l "$work/web"
gzip -9 -c "$work/web/xournalpp-core.wasm" | wc -c
