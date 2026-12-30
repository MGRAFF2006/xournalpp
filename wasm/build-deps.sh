#!/usr/bin/env bash
# Builds cairo, pango, poppler and what they need as static WebAssembly libraries.
# usage (inside the image of ./Dockerfile): build-deps.sh WORKDIR
# Finished libraries are skipped, so a failed run can simply be started again.
set -euo pipefail

here=$(cd -- "$(dirname -- "$0")" && pwd)
work=$(mkdir -p -- "$1" && cd -- "$1" && pwd)
prefix=$work/prefix
mkdir -p "$prefix/done" "$work/src"

# Long pages of ink are drawn by several threads, hence -pthread.
flags="-O3 -pthread -fwasm-exceptions -msimd128 -DWASM_SIMD_COMPAT_SLOW"
export CFLAGS=$flags CXXFLAGS=$flags LDFLAGS="-pthread -fwasm-exceptions -L$prefix/lib"
export CPATH=$prefix/include
export PKG_CONFIG_LIBDIR=$prefix/lib/pkgconfig EM_PKG_CONFIG_PATH=$prefix/lib/pkgconfig
# Emscripten's CMake files replace these variables, so CMake gets a pkg-config that sets them itself
printf '#!/bin/sh\nPKG_CONFIG_LIBDIR=%s exec pkg-config "$@"\n' "$prefix/lib/pkgconfig" > "$work/pkg-config"
chmod +x "$work/pkg-config"
export MAKEFLAGS=-j${JOBS:-$(nproc)}
chost=wasm32-unknown-linux

# lib NAME URL: unpacks into $work/src/NAME and enters it. Fails if NAME is already built.
lib() {
    [ ! -e "$prefix/done/$1" ] || return 1
    echo "=== $1"
    rm -rf "$work/src/$1"
    mkdir "$work/src/$1"
    curl -fsSL --retry 3 -o "$work/src/$1.archive" "$2"
    tar xaf "$work/src/$1.archive" -C "$work/src/$1" --strip-components=1 2>/dev/null ||
        tar xf "$work/src/$1.archive" -C "$work/src/$1" --strip-components=1
    cd "$work/src/$1"
}
built() { touch "$prefix/done/$1"; }
with_meson() {
    meson setup _build --prefix="$prefix" --libdir=lib --cross-file="$here/cross.ini" --default-library=static \
        --buildtype=release --wrap-mode=nofallback "$@"
    meson install -C _build
}
with_cmake() {
    PKG_CONFIG=$work/pkg-config emcmake cmake -S . -B _build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$prefix" \
        -DCMAKE_INSTALL_LIBDIR=lib -DCMAKE_FIND_ROOT_PATH="$prefix" -DBUILD_SHARED_LIBS=OFF "$@"
    cmake --build _build
    cmake --install _build
}

if lib zlib https://github.com/madler/zlib/releases/download/v1.3.1/zlib-1.3.1.tar.gz; then
    emconfigure ./configure --static --prefix="$prefix"
    make install
    built zlib
fi
if lib png https://github.com/pnggroup/libpng/archive/refs/tags/v1.6.59.tar.gz; then
    with_cmake -DPNG_SHARED=OFF -DPNG_TESTS=OFF -DPNG_TOOLS=OFF
    built png
fi
if lib jpeg https://github.com/libjpeg-turbo/libjpeg-turbo/releases/download/3.1.4.1/libjpeg-turbo-3.1.4.1.tar.gz; then
    with_cmake -DENABLE_SHARED=OFF -DWITH_SIMD=OFF -DWITH_TURBOJPEG=OFF -DWITH_TOOLS=OFF -DWITH_TESTS=OFF
    built jpeg
fi
if lib expat https://github.com/libexpat/libexpat/releases/download/R_2_7_1/expat-2.7.1.tar.xz; then
    with_cmake -DEXPAT_BUILD_TOOLS=OFF -DEXPAT_BUILD_EXAMPLES=OFF -DEXPAT_BUILD_TESTS=OFF -DEXPAT_BUILD_DOCS=OFF
    built expat
fi
if lib ffi https://github.com/libffi/libffi/releases/download/v3.8.3/libffi-3.8.3.tar.gz; then
    sed -i 's/ -fexceptions//g' configure
    emconfigure ./configure --host=$chost --prefix="$prefix" --enable-static --disable-shared \
        --disable-dependency-tracking --disable-builddir --disable-multi-os-directory --disable-raw-api \
        --disable-structs --disable-docs
    make install
    built ffi
fi
if lib pcre2 https://github.com/PCRE2Project/pcre2/releases/download/pcre2-10.45/pcre2-10.45.tar.gz; then
    with_cmake -DPCRE2_BUILD_TESTS=OFF -DPCRE2_BUILD_PCRE2GREP=OFF
    built pcre2
fi
if lib glib https://download.gnome.org/sources/glib/2.91/glib-2.91.0.tar.xz; then
    # The WebAssembly patches of wasm-vips. https://gitlab.gnome.org/GNOME/glib/-/issues/3596
    curl -fsSL "https://github.com/GNOME/glib/compare/2.91.0...kleisauke:wasm-vips-2.91.0.patch" | patch -p1
    meson setup _build --prefix="$prefix" --libdir=lib --cross-file="$here/cross.ini" --default-library=static \
        --buildtype=release --force-fallback-for=gvdb -Dintrospection=disabled -Dselinux=disabled -Dxattr=false \
        -Dlibmount=disabled -Dsysprof=disabled -Dnls=disabled -Dglib_debug=disabled -Dtests=false \
        -Dglib_assert=false -Dglib_checks=false
    meson install -C _build --tag devel
    built glib
fi
# These run during the build, so they come from the build machine
mkdir -p "$prefix/bin"
for tool in glib-mkenums glib-genmarshal glib-compile-resources glib-compile-schemas gdbus-codegen; do
    if path=$(command -v "$tool"); then ln -sf "$path" "$prefix/bin/$tool"; fi
done
if lib freetype https://download.savannah.gnu.org/releases/freetype/freetype-2.13.3.tar.xz; then
    with_meson -Dharfbuzz=disabled -Dbrotli=disabled -Dbzip2=disabled -Dpng=enabled -Dzlib=system
    built freetype
fi
if lib fontconfig https://gitlab.freedesktop.org/fontconfig/fontconfig/-/archive/2.18.4/fontconfig-2.18.4.tar.gz; then
    with_meson -Ddoc=disabled -Dtests=disabled -Dtools=disabled -Dcache-build=disabled -Dnls=disabled
    built fontconfig
fi
if lib pixman https://cairographics.org/releases/pixman-0.46.4.tar.xz; then
    with_meson -Dtests=disabled -Ddemos=disabled -Dopenmp=disabled
    built pixman
fi
if lib cairo https://cairographics.org/releases/cairo-1.18.4.tar.xz; then
    with_meson -Dtests=disabled -Dxlib=disabled -Dxcb=disabled -Dfreetype=enabled -Dfontconfig=enabled \
        -Dpng=enabled -Dzlib=enabled -Dglib=enabled
    built cairo
fi
if lib harfbuzz https://github.com/harfbuzz/harfbuzz/releases/download/11.5.1/harfbuzz-11.5.1.tar.xz; then
    with_meson -Dglib=enabled -Dfreetype=enabled -Dcairo=disabled -Dicu=disabled -Dtests=disabled -Ddocs=disabled \
        -Dutilities=disabled
    built harfbuzz
fi
if lib fribidi https://github.com/fribidi/fribidi/releases/download/v1.0.16/fribidi-1.0.16.tar.xz; then
    with_meson -Dtests=false -Ddocs=false -Dbin=false
    built fribidi
fi
if lib pango https://download.gnome.org/sources/pango/1.56/pango-1.56.4.tar.xz; then
    sed -i -E "/subdir\('(tests|utils|tools|examples)'\)/d" meson.build
    # Newer fontconfig no longer brings this header along
    sed -i 's|#include <hb-ft.h>|&\n#include <fontconfig/fcfreetype.h>|' pango/pangofc-fontmap.c
    # Look up fonts at once instead of on a second thread, which would need files from the first one while that waits
    # for it. Now and then both waited forever.
    sed -i -E -e 's/g_async_queue_push \(.*(thread_data_new \(FC_MATCH, pats\))\);/match_in_thread (\1);/' \
        -e 's/g_async_queue_push \(.*(thread_data_new \(FC_SORT, pats\))\);/sort_in_thread (\1);/' \
        -e '/g_async_queue_push \(.*FC_(INIT|END)/d' -e '/g_thread_new \("\[pango\] fontconfig"/d' -e '/g_thread_unref \(thread\)/d' \
        -e 's/fc_initialized = DEFAULT_CONFIG_INITIALIZING;/FcInit (); fc_initialized = DEFAULT_CONFIG_INITIALIZED;/' pango/pangofc-fontmap.c
    with_meson -Dintrospection=disabled -Dfontconfig=enabled -Dfreetype=enabled -Dcairo=enabled -Dbuild-testsuite=false \
        -Dbuild-examples=false -Dman-pages=false -Ddocumentation=false
    built pango
fi
if lib pixbuf https://download.gnome.org/sources/gdk-pixbuf/2.42/gdk-pixbuf-2.42.12.tar.xz; then
    sed -i -E "/subdir\('(tests|thumbnailer|docs)'\)/d" meson.build
    # PNG and JPEG are built in, so there is no list of loadable formats to read
    sed -i 's|^ *channel = g_io_channel_new_file|        if (TRUE) { g_string_free (tmp_buf, TRUE); return TRUE; }\n&|' gdk-pixbuf/gdk-pixbuf-io.c
    # Its command line tools are never run, so they may lack functions. The library itself is complete.
    LDFLAGS="$LDFLAGS -sERROR_ON_UNDEFINED_SYMBOLS=0" with_meson -Dpng=enabled -Djpeg=enabled -Dtiff=disabled -Dgif=disabled -Dothers=disabled -Dbuiltin_loaders=all \
        -Dintrospection=disabled -Dman=false -Dgtk_doc=false -Dtests=false -Dinstalled_tests=false \
        -Drelocatable=false -Dgio_sniffing=false
    built pixbuf
fi
if lib zip https://github.com/nih-at/libzip/releases/download/v1.11.4/libzip-1.11.4.tar.xz; then
    with_cmake -DENABLE_COMMONCRYPTO=OFF -DENABLE_GNUTLS=OFF -DENABLE_MBEDTLS=OFF -DENABLE_OPENSSL=OFF -DENABLE_BZIP2=OFF \
        -DENABLE_LZMA=OFF -DENABLE_ZSTD=OFF -DBUILD_TOOLS=OFF -DBUILD_REGRESS=OFF -DBUILD_OSSFUZZ=OFF \
        -DBUILD_EXAMPLES=OFF -DBUILD_DOC=OFF
    built zip
fi
if lib openjpeg https://github.com/uclouvain/openjpeg/archive/refs/tags/v2.5.3.tar.gz; then
    with_cmake -DBUILD_CODEC=OFF -DBUILD_TESTING=OFF
    built openjpeg
fi
if lib poppler https://poppler.freedesktop.org/poppler-26.11.0.tar.xz; then
    # Fixed the same way after 26.12: LLVM's library needs the whole class when it is passed by value
    sed -i 's|explicit Object(std::unique_ptr<Array> arrayA)|explicit Object(std::unique_ptr<Array> \&\&arrayA)|' poppler/Object.h
    # Colour profiles are left out of this test build.
    with_cmake -DENABLE_GLIB=ON -DENABLE_CPP=OFF -DENABLE_QT5=OFF -DENABLE_QT6=OFF -DENABLE_UTILS=OFF -DENABLE_BOOST=OFF \
        -DENABLE_LIBOPENJPEG=ON -DENABLE_BROTLI=OFF -DENABLE_HARFBUZZ=OFF -DENABLE_LCMS=OFF -DENABLE_LIBTIFF=OFF -DENABLE_NSS3=OFF -DENABLE_GPGME=OFF \
        -DENABLE_LIBCURL=OFF -DENABLE_GOBJECT_INTROSPECTION=OFF -DENABLE_GTK_DOC=OFF -DBUILD_GTK_TESTS=OFF \
        -DBUILD_QT5_TESTS=OFF -DBUILD_QT6_TESTS=OFF -DBUILD_CPP_TESTS=OFF -DBUILD_MANUAL_TESTS=OFF \
        -DRUN_GPERF_IF_PRESENT=OFF -DINSTALL_GLIB_DEMO=OFF
    test -e "$prefix/lib/libpoppler-glib.a" # It is left out without an error if GLib is not found
    built poppler
fi
echo "all libraries are in $prefix"
