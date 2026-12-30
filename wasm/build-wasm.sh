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
export PKG_CONFIG_LIBDIR=$work/prefix/lib/pkgconfig EM_PKG_CONFIG_PATH=$work/prefix/lib/pkgconfig
emcmake cmake -S "$here" -B "$work/core" -G Ninja -DCMAKE_BUILD_TYPE=Release -DFONT_DIR="$fonts" \
    -DCMAKE_FIND_ROOT_PATH="$work/prefix"
cmake --build "$work/core"
mkdir -p "$work/web"
cp "$work"/core/xournalpp-core.* "$here/index.html" "$work/web/"
ls -l "$work/web"
gzip -9 -c "$work/web/xournalpp-core.wasm" | wc -c
