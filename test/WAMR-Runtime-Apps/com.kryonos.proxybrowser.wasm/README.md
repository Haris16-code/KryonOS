# KryonBrowser Cloud Renderer (`com.kryonos.proxybrowser.wasm`)

Ultra-fast `<25 KB` WAMR Web Browser powered by a **Node.js + Playwright** rendering proxy (`KTILE/1` protocol): renders real HTML5/CSS3/JS websites at `320 px` width into crisp baseline JPEG tiles with exact DOM link & input hitboxes.

## 1. Run the Node.js Proxy
```bash
cd test/WAMR-Runtime-Apps/com.kryonos.proxybrowser.wasm/proxy-node
npm install
npx playwright install chromium
node server.js
```

Find your PC's local IP (e.g. `192.168.1.50`), open **KryonBrowser Lite** on KryonOS, tap **`Px`** (or **Set Proxy** on the Start Page), and enter:
```
http://192.168.1.50:8080
```
Tap **Test Proxy** to verify it replies `OK|KryonNodeProxy/1.0`.

## 2. Build `main.wasm`
```bash
clang --target=wasm32-wasip1 -O2 -mno-bulk-memory -mno-bulk-memory-opt -nostdlib \
  -Wl,--no-entry -Wl,--export=main -Wl,--allow-undefined \
  -I../../../sdk main.c -o main.wasm
```
