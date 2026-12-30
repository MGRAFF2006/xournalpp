import { defineConfig } from 'vite';
// The core (public/core/) comes from wasm/build-wasm.sh and is copied as it is.
export default defineConfig({ base: './', worker: { format: 'es' }, build: { target: 'es2022', assetsInlineLimit: 0 } });
