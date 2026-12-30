# Core test: can Xournal++'s own code run in a browser?

An experiment, not a product. It builds the part of Xournal++ that holds, reads, draws, edits and saves
documents (`core-sources.txt`: 114 files, 13,600 lines, unchanged) without GTK, natively and as WebAssembly.
`shim/` stands in for the few GTK types it mentions and for five classes of the desktop application.

Left out: the PDF outline, audio, LaTeX, selections, the text editor, PDF export, translations.

    # native
    cmake -S wasm -B build-core -G Ninja && cmake --build build-core
    build-core/core-bench test/files/benchmark/handwritten-text.xopp

    # WebAssembly
    docker build -t xournalpp-wasm wasm
    docker run --rm -u "$(id -u):$(id -g)" -e HOME=/tmp -e JOBS=6 --memory 10g \
        -v "$PWD:/src" -v WORKDIR:/work xournalpp-wasm /src/wasm/build-wasm.sh /work

`WORKDIR/web` then holds the test page. It needs the headers `Cross-Origin-Opener-Policy: same-origin` and
`Cross-Origin-Embedder-Policy: require-corp`, because Pango looks up fonts on a second thread.
