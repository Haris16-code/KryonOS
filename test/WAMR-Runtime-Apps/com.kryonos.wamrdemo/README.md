# KryonOS WAMR Demo (`com.kryonos.wamrdemo`)

Sample WebAssembly app for KryonOS using `sdk/kryon_wasm.h` and WAMR.

## Build `main.wasm` (Non-AOT Fast Interpreter)

Using `clang` (LLVM / `wasi-sdk`):

```bash
clang --target=wasm32-wasip1 -O2 -nostdlib \
  -Wl,--no-entry -Wl,--export=main -Wl,--allow-undefined \
  -I../../../sdk main.c -o main.wasm
```

## Optional: Build `main.aot` (Xtensa AOT)

```bash
wamrc --target=xtensa -o main.aot main.wasm
```
*(If using `main.aot`, update `"main": "main.aot"` in `app.json`.)*

## Install & Run on KryonOS

Copy the `com.kryonos.wamrdemo/` folder (containing `app.json` and `main.wasm`) to `/local/apps/` or `/sd/apps/`, or install it directly using the **App Installer** on KryonOS.
