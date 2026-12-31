# Xournal++ in the browser

The interface for tablets and the web. `app/` is written in TypeScript without a framework. The document itself, drawing,
tools, undo, files and PDFs are Xournal++'s own C++ code, built as WebAssembly (`../wasm`) and running in a worker.

    main thread                                worker (src/worker.ts)
    src/app.ts     tools, files, selection     asks the core, sends back finished parts of pages
    src/ink.ts     pen, touch and live line    wasm/core.h   the C interface of the core
    src/strip.ts   pages below each other      src/core      Xournal++
    src/select.ts  frame around a selection
    src/pages.ts   list of small pages, to move and delete them
    src/text.ts    typing, with an invisible text field
    src/form.ts    smooth lines and shapes; loads wasm/tools.h, a small module that runs here to follow the pen without delay
    src/curve.ts   curves through places that are tapped
    src/guide.ts   setsquare and compass to draw along
    src/drafts.ts  unsaved work (IndexedDB)

## Build

    # the core, see ../wasm/README.md; then
    mkdir -p app/public/core && cp WORKDIR/web/xournalpp-* app/public/core/
    cd app && npm ci
    node scripts/samples.mjs [SCAN.pdf]     # samples for the start page
    npm run build
    npm test -- --project chromium
    node ../serve.mjs                       # http://127.0.0.1:8790/

Threads need shared memory, which browsers give only to pages served over https (or from this machine) with the headers
`Cross-Origin-Opener-Policy: same-origin` and `Cross-Origin-Embedder-Policy: require-corp`. `serve.mjs` sends them. Without
them, or in a browser that is too old, the start page says so.

## Missing so far

Adding pictures, searching. Pictures that a file contains are shown and kept.
