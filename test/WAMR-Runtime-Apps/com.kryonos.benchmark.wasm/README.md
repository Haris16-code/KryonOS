# KryonBench 3D (WAMR Non-AOT) — `com.kryonos.benchmark.wasm`

WebAssembly (`.wasm`) port of `com.kryonos.benchmark` for comparing **WAMR Fast Interpreter** against **Duktape JS** on:
1. **FastMath FPU** (50,000 `sin`/`cos`/`sqrt` iterations)
2. **2D Fill** (2,000 random `fillRect` calls)
3. **Kryon3D Engine** (150 frames of 9 spinning 3D cubes in a 160x160 buffer)

## Build `main.wasm`
```bash
clang --target=wasm32-wasip1 -O2 -mno-bulk-memory -mno-bulk-memory-opt -nostdlib \
  -Wl,--no-entry -Wl,--export=main -Wl,--allow-undefined \
  -I../../../sdk main.c -o main.wasm
```
