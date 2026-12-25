# 3D Cube (AOT) — `com.kryonos.cube3d.aot`

## 1. Compile `main.c` → `main.wasm`
```bash
clang --target=wasm32-wasip1 -O2 -nostdlib \
  -Wl,--no-entry -Wl,--export=main -Wl,--allow-undefined \
  -I../../../sdk main.c -o main.wasm
```

## 2. Compile `main.wasm` → `main.aot` (Xtensa AOT)
Using `wamrc` built with LLVM Xtensa support:
```bash
wamrc --target=xtensa -o main.aot main.wasm
```
Then place `app.json` + `main.aot` on your KryonOS device and launch it via **App Installer** or **Launcher**.
