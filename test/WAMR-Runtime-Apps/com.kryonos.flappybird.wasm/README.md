# Flappy Bird (WAMR Non-AOT) — `com.kryonos.flappybird.wasm`

WebAssembly (`.wasm`) port of KryonOS Flappy Bird running on WAMR's Fast Interpreter.

## Build `main.wasm`
```bash
clang --target=wasm32-wasip1 -O2 -mno-bulk-memory -mno-bulk-memory-opt -nostdlib \
  -Wl,--no-entry -Wl,--export=main -Wl,--allow-undefined \
  -I../../../sdk main.c -o main.wasm
```

## Controls
- **Touch / Space / W / Enter:** Flap
- **Q / ESC / Top-Right `X`:** Exit
