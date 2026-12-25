#include "../../../sdk/kryon_wasm.h"

// KryonAV Security - Animated WAMR (.wasm) Antivirus & Malware Scanner
// Scans /sd/apps, /sd/, and user-picked files/folders (zero OS changes)

#define C_BG        0x0821
#define C_PANEL     0x10A2
#define C_CARD      0x18E4
#define C_BORDER    0x2965
#define C_WHITE     0xFFFF
#define C_MUTED     0x94B2
#define C_CYAN      0x07FF
#define C_BLUE      0x1B3F
#define C_GREEN     0x07E0
#define C_DKGREEN   0x03E0
#define C_AMBER     0xFD20
#define C_RED       0xF800
#define C_DKRED     0x8800

enum ScreenState {
    SCR_HOME = 0,
    SCR_SCAN = 1,
    SCR_RESULTS = 2,
    SCR_QUARANTINE = 3
};

enum Severity {
    SEV_MED = 1,
    SEV_HIGH = 2
};

#define MAX_THREATS   24
#define MAX_DIR_STACK 24
#define MAX_QUAR      24
#define PATH_LEN      160
#define REASON_LEN    64

typedef struct {
    char path[PATH_LEN];
    char reason[REASON_LEN];
    uint8_t severity;
    uint8_t handled; // 0=active, 1=quarantined, 2=deleted, 3=ignored
} ThreatItem;

static int32_t SW = 320;
static int32_t SH = 240;
static int32_t g_useSprite = 0;

static ThreatItem g_threats[MAX_THREATS];
static int32_t g_threatCount = 0;
static int32_t g_selThreat = 0;
static int32_t g_scrollThreat = 0;

static char g_quarList[MAX_QUAR][64];
static int32_t g_quarCount = 0;
static int32_t g_selQuar = 0;

static char g_dirStack[MAX_DIR_STACK][PATH_LEN];
static char g_listBuf[2048];
static char g_textBuf[8192];
static uint8_t g_binBuf[4096];

static uint32_t g_filesScanned = 0;
static uint32_t g_lastScanMs = 0;
static int32_t g_hasScanned = 0;
static int32_t g_scanCancelled = 0;
static char g_curFile[PATH_LEN];

// Built-in known-bad MD5 signatures (example EICAR + custom test hashes)
// Standard EICAR test string MD5: 44d88612fea8a8f36de82e1278abb02f
typedef struct {
    const char* md5;
    const char* name;
} SigEntry;

static const SigEntry BUILTIN_SIGS[] = {
    { "44d88612fea8a8f36de82e1278abb02f", "EICAR-Test-Signature" },
    { "d41d8cd98f00b204e9800998ecf8427e", 0 } // placeholder sentinel, never matched
};
#define BUILTIN_SIG_COUNT 1

static char g_customSigs[16][34];
static int32_t g_customSigCount = 0;

// ============================================================================
// Minimal stdlib helpers (-nostdlib safe)
// ============================================================================
static int s_len(const char* s) {
    int n = 0;
    if (!s) return 0;
    while (s[n]) n++;
    return n;
}

static void s_copy(char* dst, const char* src, int maxLen) {
    if (!dst || maxLen <= 0) return;
    int i = 0;
    if (src) {
        while (src[i] && i < maxLen - 1) {
            dst[i] = src[i];
            i++;
        }
    }
    dst[i] = '\0';
}

static void s_cat(char* dst, const char* src, int maxLen) {
    int i = s_len(dst);
    int j = 0;
    if (!src) return;
    while (src[j] && i < maxLen - 1) {
        dst[i++] = src[j++];
    }
    dst[i] = '\0';
}

static char to_lower_c(char c) {
    if (c >= 'A' && c <= 'Z') return (char)(c + 32);
    return c;
}

static int s_icmp(const char* a, const char* b) {
    int i = 0;
    while (a[i] && b[i]) {
        char ca = to_lower_c(a[i]);
        char cb = to_lower_c(b[i]);
        if (ca != cb) return (int)ca - (int)cb;
        i++;
    }
    return (int)to_lower_c(a[i]) - (int)to_lower_c(b[i]);
}

static int s_ends_with_ci(const char* s, const char* suffix) {
    int ls = s_len(s), lf = s_len(suffix);
    if (ls < lf) return 0;
    return s_icmp(s + ls - lf, suffix) == 0;
}

static int s_contains(const char* hay, const char* needle) {
    if (!hay || !needle || !needle[0]) return 0;
    for (int i = 0; hay[i]; i++) {
        int j = 0;
        while (needle[j] && hay[i + j] == needle[j]) j++;
        if (!needle[j]) return 1;
    }
    return 0;
}

static void u32_to_str(uint32_t v, char* out) {
    if (v == 0) { out[0] = '0'; out[1] = '\0'; return; }
    char tmp[12];
    int n = 0;
    while (v > 0 && n < 11) {
        tmp[n++] = (char)('0' + (v % 10));
        v /= 10;
    }
    int p = 0;
    while (n > 0) out[p++] = tmp[--n];
    out[p] = '\0';
}

static const char* base_name(const char* path) {
    const char* last = path;
    for (int i = 0; path[i]; i++) {
        if (path[i] == '/') last = path + i + 1;
    }
    return last;
}

static int hit(int32_t tx, int32_t ty, int32_t x, int32_t y, int32_t w, int32_t h) {
    return (tx >= x && tx <= x + w && ty >= y && ty <= y + h);
}

// ============================================================================
// UI Primitives
// ============================================================================
static void beginFrame(void) {
    if (g_useSprite) kryon_bindSprite(1);
    kryon_fillScreen(C_BG);
}

static void endFrame(void) {
    if (g_useSprite) {
        kryon_bindSprite(0);
        kryon_pushSprite(0, 0);
    }
}

static void drawHeader(const char* title, uint16_t accent) {
    kryon_fillRect(0, 0, SW, 28, C_PANEL);
    kryon_drawFastHLine(0, 28, SW, accent);
    kryon_setTextColor(C_WHITE, C_PANEL);
    kryon_drawString(title, 10, 6, 2);
    kryon_fillRoundRect(SW - 34, 3, 28, 22, 4, C_RED);
    kryon_setTextColor(C_WHITE, C_RED);
    kryon_drawString("X", SW - 24, 6, 2);
}

static void drawBtn(int32_t x, int32_t y, int32_t w, int32_t h, const char* lbl, uint16_t bg, uint16_t border) {
    kryon_fillRoundRect(x, y, w, h, 6, bg);
    kryon_drawRoundRect(x, y, w, h, 6, border);
    kryon_setTextColor(C_WHITE, bg);
    kryon_drawString(lbl, x + 8, y + ((h - 14) >> 1), 2);
}

static void drawSmallBtn(int32_t x, int32_t y, int32_t w, int32_t h, const char* lbl, uint16_t bg, uint16_t border) {
    kryon_fillRoundRect(x, y, w, h, 4, bg);
    kryon_drawRoundRect(x, y, w, h, 4, border);
    kryon_setTextColor(C_WHITE, bg);
    kryon_drawString(lbl, x + 6, y + ((h - 8) >> 1), 1);
}

static void drawAnimatedShield(int32_t cx, int32_t cy, float phase, uint16_t col, int32_t alert) {
    // Concentric pulsing sonar rings
    float p1 = phase - (float)((int)(phase));
    float p2 = p1 + 0.5f;
    if (p2 >= 1.0f) p2 -= 1.0f;

    int32_t r1 = 16 + (int32_t)(p1 * 22.0f);
    int32_t r2 = 16 + (int32_t)(p2 * 22.0f);
    kryon_drawCircle(cx, cy, r1, C_BORDER);
    kryon_drawCircle(cx, cy, r2, C_PANEL);

    // Shield body
    kryon_fillCircle(cx, cy, 18, C_PANEL);
    kryon_drawCircle(cx, cy, 18, col);
    kryon_drawCircle(cx, cy, 17, col);

    // Rotating radar sweep line inside shield
    float ang = phase * 6.2831853f;
    int32_t sx = cx + (int32_t)(kryon_mathCos(ang) * 14.0f);
    int32_t sy = cy + (int32_t)(kryon_mathSin(ang) * 14.0f);
    kryon_drawLine(cx, cy, sx, sy, col);

    // 3 orbiting security nodes
    for (int i = 0; i < 3; i++) {
        float na = ang + (float)i * 2.0944f;
        int32_t nx = cx + (int32_t)(kryon_mathCos(na) * 26.0f);
        int32_t ny = cy + (int32_t)(kryon_mathSin(na) * 26.0f);
        kryon_fillCircle(nx, ny, 2, alert ? C_RED : C_CYAN);
    }

    // Center glyph
    kryon_setTextColor(col, C_PANEL);
    kryon_drawString(alert ? "!" : "AV", alert ? (cx - 4) : (cx - 10), cy - 7, 2);
}

// ============================================================================
// Signature Loading & Threat Recording
// ============================================================================
static void loadCustomSignatures(void) {
    g_customSigCount = 0;
    if (!kryon_fsExists("/sd/av_sigs.txt")) return;
    int32_t n = kryon_fsReadText("/sd/av_sigs.txt", g_textBuf, sizeof(g_textBuf));
    if (n <= 0) return;

    int pos = 0;
    while (g_textBuf[pos] && g_customSigCount < 16) {
        char line[40];
        int li = 0;
        while (g_textBuf[pos] && g_textBuf[pos] != '\n' && g_textBuf[pos] != '\r') {
            if (li < 38) line[li++] = g_textBuf[pos];
            pos++;
        }
        line[li] = '\0';
        while (g_textBuf[pos] == '\n' || g_textBuf[pos] == '\r') pos++;
        if (li == 32) {
            s_copy(g_customSigs[g_customSigCount++], line, 34);
        }
    }
}

static void addThreat(const char* path, const char* reason, uint8_t sev) {
    if (g_threatCount >= MAX_THREATS) return;
    ThreatItem* t = &g_threats[g_threatCount++];
    s_copy(t->path, path, PATH_LEN);
    s_copy(t->reason, reason, REASON_LEN);
    t->severity = sev;
    t->handled = 0;
}

// ============================================================================
// Multi-Engine File Scanners
// ============================================================================
static void scanJSFile(const char* path, int32_t size) {
    int32_t readLen = kryon_fsReadText(path, g_textBuf, sizeof(g_textBuf));
    if (readLen <= 0) return;
    (void)size;

    // 1. Path traversal / sandbox escape
    if (s_contains(g_textBuf, "../") || s_contains(g_textBuf, "..\\")) {
        addThreat(path, "JS: Path traversal '..' detected", SEV_HIGH);
        return;
    }
    // 2. Obfuscation / dynamic code eval
    if (s_contains(g_textBuf, "eval(") || s_contains(g_textBuf, "new Function(") ||
        s_contains(g_textBuf, "String.fromCharCode")) {
        addThreat(path, "JS: Dynamic eval / obfuscation", SEV_HIGH);
        return;
    }
    // 3. Destructive recursive delete / reboot loop
    if (s_contains(g_textBuf, "rmdir(") && s_contains(g_textBuf, "true")) {
        addThreat(path, "JS: Recursive fs.rmdir wipe call", SEV_HIGH);
        return;
    }
    if (s_contains(g_textBuf, "fs.delete(") &&
        (s_contains(g_textBuf, "HTTP.") || s_contains(g_textBuf, "http"))) {
        addThreat(path, "JS: Network + file deletion combo", SEV_HIGH);
        return;
    }
    // 4. Suspicious exfiltration combo
    if ((s_contains(g_textBuf, "fs.readText(") || s_contains(g_textBuf, "fs.readBinary(")) &&
        (s_contains(g_textBuf, "HTTP.post(") || s_contains(g_textBuf, "WebSocket"))) {
        addThreat(path, "JS: File read + network upload", SEV_MED);
        return;
    }
    // 5. System reboot / WiFi tampering
    if (s_contains(g_textBuf, "System.reboot(") || s_contains(g_textBuf, "WiFi.disconnect(")) {
        addThreat(path, "JS: System reboot / WiFi control", SEV_MED);
        return;
    }
}

static uint32_t read_leb128_u32(const uint8_t* buf, int32_t len, int32_t* pos) {
    uint32_t res = 0;
    int shift = 0;
    while (*pos < len && shift < 35) {
        uint8_t b = buf[(*pos)++];
        res |= (uint32_t)(b & 0x7F) << shift;
        if ((b & 0x80) == 0) break;
        shift += 7;
    }
    return res;
}

static void scanWasmImports(const char* path, int32_t binLen) {
    int32_t pos = 8; // skip magic + version
    int hasDelete = 0, hasRmdir = 0, hasNet = 0, hasRead = 0;

    while (pos < binLen) {
        uint8_t secId = g_binBuf[pos++];
        uint32_t secSize = read_leb128_u32(g_binBuf, binLen, &pos);
        if (secId == 2 && pos < binLen) {
            int32_t secEnd = pos + (int32_t)secSize;
            if (secEnd > binLen) secEnd = binLen;
            uint32_t count = read_leb128_u32(g_binBuf, secEnd, &pos);
            for (uint32_t i = 0; i < count && pos < secEnd; i++) {
                uint32_t modLen = read_leb128_u32(g_binBuf, secEnd, &pos);
                pos += (int32_t)modLen;
                if (pos >= secEnd) break;
                uint32_t nameLen = read_leb128_u32(g_binBuf, secEnd, &pos);
                if (pos + (int32_t)nameLen > secEnd) break;

                char imp[40];
                int copyN = (int)nameLen < 39 ? (int)nameLen : 39;
                for (int k = 0; k < copyN; k++) imp[k] = (char)g_binBuf[pos + k];
                imp[copyN] = '\0';
                pos += (int32_t)nameLen;
                if (pos >= secEnd) break;

                uint8_t kind = g_binBuf[pos++];
                if (kind == 0) read_leb128_u32(g_binBuf, secEnd, &pos);
                else if (kind == 1) { pos++; uint32_t fl = read_leb128_u32(g_binBuf, secEnd, &pos); read_leb128_u32(g_binBuf, secEnd, &pos); if (fl & 1) read_leb128_u32(g_binBuf, secEnd, &pos); }
                else if (kind == 2) { uint32_t fl = read_leb128_u32(g_binBuf, secEnd, &pos); read_leb128_u32(g_binBuf, secEnd, &pos); if (fl & 1) read_leb128_u32(g_binBuf, secEnd, &pos); }
                else if (kind == 3) { pos += 2; }

                if (s_icmp(imp, "fsDelete") == 0) hasDelete = 1;
                else if (s_icmp(imp, "fsRmdir") == 0) hasRmdir = 1;
                else if (s_icmp(imp, "netPost") == 0 || s_icmp(imp, "wsSend") == 0) hasNet = 1;
                else if (s_icmp(imp, "fsReadBinary") == 0 || s_icmp(imp, "fsReadText") == 0) hasRead = 1;
            }
            break;
        }
        pos += (int32_t)secSize;
    }

    // Avoid flagging KryonAV itself if scanned on SD
    if (s_contains(path, "com.kryonos.antivirus")) return;

    if (hasRmdir && hasDelete) {
        addThreat(path, "WASM: Destructive fsRmdir+fsDelete", SEV_MED);
    } else if (hasRead && hasNet && hasDelete) {
        addThreat(path, "WASM: Read+NetPost+Delete imports", SEV_HIGH);
    }
}

static void scanBinaryFile(const char* path, int isAot) {
    int32_t n = kryon_fsReadBinary(path, g_binBuf, sizeof(g_binBuf));
    if (n < 8) {
        addThreat(path, "Binary: Truncated / corrupt header", SEV_MED);
        return;
    }
    if (!isAot) {
        if (!(g_binBuf[0] == 0x00 && g_binBuf[1] == 'a' && g_binBuf[2] == 's' && g_binBuf[3] == 'm')) {
            addThreat(path, "WASM: Invalid/spoofed magic header", SEV_HIGH);
            return;
        }
        scanWasmImports(path, n);
    } else {
        if (!(g_binBuf[0] == 0x00 && g_binBuf[1] == 'a' && g_binBuf[2] == 'o' && g_binBuf[3] == 't')) {
            addThreat(path, "AOT: Invalid/spoofed magic header", SEV_HIGH);
            return;
        }
    }
}

static void scanManifestFile(const char* path) {
    int32_t n = kryon_fsReadText(path, g_textBuf, sizeof(g_textBuf));
    if (n <= 0) return;
    if (s_contains(g_textBuf, "../") || s_contains(g_textBuf, "..\\")) {
        addThreat(path, "Manifest: Path traversal '..' in JSON", SEV_HIGH);
    }
}

static void scanSingleFile(const char* path) {
    g_filesScanned++;
    s_copy(g_curFile, path, PATH_LEN);

    // 1. MD5 Signature Check (skip tiny/huge only if needed; fast hardware MD5)
    int32_t fsize = kryon_fsGetFileSize(path);
    if (fsize > 0 && fsize < 2097152) {
        char md5[40];
        md5[0] = '\0';
        if (kryon_fsGetFileMD5(path, md5, sizeof(md5)) > 0) {
            for (int i = 0; i < BUILTIN_SIG_COUNT; i++) {
                if (s_icmp(md5, BUILTIN_SIGS[i].md5) == 0) {
                    addThreat(path, BUILTIN_SIGS[i].name, SEV_HIGH);
                    return;
                }
            }
            for (int i = 0; i < g_customSigCount; i++) {
                if (s_icmp(md5, g_customSigs[i]) == 0) {
                    addThreat(path, "MD5: Custom signature match", SEV_HIGH);
                    return;
                }
            }
        }
    }

    // 2. Type-specific heuristic/header scan
    if (s_ends_with_ci(path, ".js")) {
        scanJSFile(path, fsize);
    } else if (s_ends_with_ci(path, ".wasm")) {
        scanBinaryFile(path, 0);
    } else if (s_ends_with_ci(path, ".aot")) {
        scanBinaryFile(path, 1);
    } else if (s_ends_with_ci(path, "app.json")) {
        scanManifestFile(path);
    } else if (s_ends_with_ci(path, ".txt") || s_ends_with_ci(path, ".png") || s_ends_with_ci(path, ".bmp")) {
        int32_t n = kryon_fsReadBinary(path, g_binBuf, 8);
        if (n >= 4 && g_binBuf[0] == 0x00 && g_binBuf[1] == 'a' &&
            ((g_binBuf[2] == 's' && g_binBuf[3] == 'm') || (g_binBuf[2] == 'o' && g_binBuf[3] == 't'))) {
            addThreat(path, "Spoofed extension: WASM/AOT payload", SEV_HIGH);
        }
    }
}

// ============================================================================
// Animated Scan Runner
// ============================================================================
static void renderScanFrame(float phase, float progress) {
    beginFrame();
    drawHeader("KryonAV Live Scan", C_CYAN);

    // Animated Radar
    drawAnimatedShield(46, 86, phase, (g_threatCount > 0) ? C_RED : C_GREEN, g_threatCount > 0);

    // Stats Card
    kryon_fillRoundRect(92, 42, SW - 102, 88, 6, C_PANEL);
    kryon_drawRoundRect(92, 42, SW - 102, 88, 6, C_BORDER);

    char line[48], num[16];
    kryon_setTextColor(C_CYAN, C_PANEL);
    s_copy(line, "Files Scanned: ", sizeof(line));
    u32_to_str(g_filesScanned, num);
    s_cat(line, num, sizeof(line));
    kryon_drawString(line, 102, 52, 2);

    kryon_setTextColor((g_threatCount > 0) ? C_RED : C_GREEN, C_PANEL);
    s_copy(line, "Threats Found: ", sizeof(line));
    u32_to_str((uint32_t)g_threatCount, num);
    s_cat(line, num, sizeof(line));
    kryon_drawString(line, 102, 76, 2);

    kryon_setTextColor(C_MUTED, C_PANEL);
    const char* bn = base_name(g_curFile);
    s_copy(line, "Scan: ", sizeof(line));
    s_cat(line, bn, sizeof(line));
    line[26] = '\0';
    kryon_drawString(line, 102, 104, 1);

    // Progress Bar with moving shimmer
    int32_t bx = 14, by = 144, bw = SW - 28, bh = 18;
    kryon_fillRoundRect(bx, by, bw, bh, 5, C_PANEL);
    kryon_drawRoundRect(bx, by, bw, bh, 5, C_BORDER);
    int32_t fillW = (int32_t)(progress * (float)(bw - 4));
    if (fillW < 8) fillW = 8;
    if (fillW > bw - 4) fillW = bw - 4;
    uint16_t barCol = (g_threatCount > 0) ? C_AMBER : C_GREEN;
    kryon_fillRoundRect(bx + 2, by + 2, fillW, bh - 4, 4, barCol);

    int32_t shimX = bx + 2 + ((int32_t)(phase * (float)fillW) % (fillW > 12 ? fillW : 12));
    if (shimX + 10 < bx + 2 + fillW) {
        kryon_fillRect(shimX, by + 3, 8, bh - 6, C_WHITE);
    }

    drawBtn(16, SH - 44, SW - 32, 30, "CANCEL SCAN", C_DKRED, C_RED);
    endFrame();
}

static int checkScanCancel(void) {
    int32_t tx = 0, ty = 0;
    if (kryon_getTouch(&tx, &ty)) {
        if (hit(tx, ty, 16, SH - 44, SW - 32, 30) || (tx >= SW - 36 && ty <= 30)) {
            g_scanCancelled = 1;
            return 1;
        }
    }
    if (kryon_kbHasKey()) {
        int32_t k = kryon_kbGetKey();
        if (k == 27 || k == 'q' || k == 'Q') {
            g_scanCancelled = 1;
            return 1;
        }
    }
    return 0;
}

static void runScanTarget(const char* rootPath) {
    g_threatCount = 0;
    g_filesScanned = 0;
    g_scanCancelled = 0;
    g_selThreat = 0;
    g_scrollThreat = 0;
    s_copy(g_curFile, rootPath, PATH_LEN);

    loadCustomSignatures();

    uint32_t startMs = kryon_millis();
    float phase = 0.0f;

    if (kryon_fsIsFile(rootPath)) {
        renderScanFrame(0.2f, 0.5f);
        scanSingleFile(rootPath);
        renderScanFrame(0.8f, 1.0f);
        kryon_delay(180);
    } else {
        int32_t sp = 0;
        s_copy(g_dirStack[sp++], rootPath, PATH_LEN);

        while (sp > 0 && !g_scanCancelled && !kryon_shouldExit()) {
            char curDir[PATH_LEN];
            s_copy(curDir, g_dirStack[--sp], PATH_LEN);

            // Skip our own quarantine folder
            if (s_contains(curDir, ".quarantine")) continue;

            g_listBuf[0] = '\0';
            int32_t cnt = kryon_fsListDir(curDir, g_listBuf, sizeof(g_listBuf));
            if (cnt <= 0) continue;

            int pos = 0;
            while (g_listBuf[pos] && !g_scanCancelled) {
                char entry[128];
                int ei = 0;
                while (g_listBuf[pos] && g_listBuf[pos] != '\n' && g_listBuf[pos] != '\r') {
                    if (ei < 127) entry[ei++] = g_listBuf[pos];
                    pos++;
                }
                entry[ei] = '\0';
                while (g_listBuf[pos] == '\n' || g_listBuf[pos] == '\r') pos++;
                if (ei == 0) continue;

                char fullPath[PATH_LEN];
                if (entry[0] == '/') {
                    s_copy(fullPath, entry, PATH_LEN);
                } else {
                    s_copy(fullPath, curDir, PATH_LEN);
                    if (fullPath[s_len(fullPath) - 1] != '/') s_cat(fullPath, "/", PATH_LEN);
                    s_cat(fullPath, entry, PATH_LEN);
                }

                if (kryon_fsIsDirectory(fullPath)) {
                    if (sp < MAX_DIR_STACK && !s_contains(fullPath, ".quarantine")) {
                        s_copy(g_dirStack[sp++], fullPath, PATH_LEN);
                    }
                } else {
                    scanSingleFile(fullPath);
                }

                phase += 0.08f;
                float prog = 0.15f + 0.80f * (1.0f - (1.0f / (1.0f + (float)g_filesScanned * 0.05f)));
                renderScanFrame(phase, prog);
                if (checkScanCancel()) break;
                kryon_delay(0);
            }
        }
    }

    g_lastScanMs = kryon_millis() - startMs;
    g_hasScanned = 1;

    // Smooth completion burst
    for (int f = 0; f < 10 && !g_scanCancelled; f++) {
        phase += 0.10f;
        renderScanFrame(phase, 1.0f);
        kryon_delay(16);
    }
}

// ============================================================================
// Quarantine Helpers
// ============================================================================
static void refreshQuarantine(void) {
    g_quarCount = 0;
    g_selQuar = 0;
    if (!kryon_fsIsSDMounted()) return;
    if (!kryon_fsExists("/sd/.quarantine")) return;
    g_listBuf[0] = '\0';
    int32_t cnt = kryon_fsListDir("/sd/.quarantine", g_listBuf, sizeof(g_listBuf));
    if (cnt <= 0) return;

    int pos = 0;
    while (g_listBuf[pos] && g_quarCount < MAX_QUAR) {
        char entry[64];
        int ei = 0;
        while (g_listBuf[pos] && g_listBuf[pos] != '\n' && g_listBuf[pos] != '\r') {
            if (ei < 63) entry[ei++] = g_listBuf[pos];
            pos++;
        }
        entry[ei] = '\0';
        while (g_listBuf[pos] == '\n' || g_listBuf[pos] == '\r') pos++;
        if (ei > 0) s_copy(g_quarList[g_quarCount++], entry, 64);
    }
}

static void quarantineThreat(int idx) {
    if (idx < 0 || idx >= g_threatCount) return;
    ThreatItem* t = &g_threats[idx];
    if (t->handled) return;

    if (!kryon_fsIsSDMounted()) kryon_fsMountSD();
    if (!kryon_fsExists("/sd/.quarantine")) kryon_fsMkdir("/sd/.quarantine");

    char dst[PATH_LEN];
    s_copy(dst, "/sd/.quarantine/", PATH_LEN);
    s_cat(dst, base_name(t->path), PATH_LEN);
    s_cat(dst, ".quar", PATH_LEN);

    if (kryon_fsRenameFile(t->path, dst) == 0 ||
        (kryon_fsCopyFile(t->path, dst) == 0 && kryon_fsDelete(t->path) == 0)) {
        t->handled = 1;
    }
}

static void deleteThreat(int idx) {
    if (idx < 0 || idx >= g_threatCount) return;
    ThreatItem* t = &g_threats[idx];
    if (t->handled) return;
    if (kryon_fsDelete(t->path) == 0) {
        t->handled = 2;
    }
}

// ============================================================================
// Screen Renderers
// ============================================================================
static void drawHomeScreen(float phase) {
    beginFrame();
    drawHeader("KryonAV Security", C_CYAN);

    int32_t sdOk = kryon_fsIsSDMounted();
    uint16_t shieldCol = (!sdOk) ? C_AMBER : (g_hasScanned && g_threatCount > 0) ? C_RED : C_GREEN;
    drawAnimatedShield(44, 68, phase, shieldCol, g_hasScanned && g_threatCount > 0);

    // Status Card
    kryon_fillRoundRect(86, 36, SW - 96, 62, 6, C_PANEL);
    kryon_drawRoundRect(86, 36, SW - 96, 62, 6, C_BORDER);
    kryon_setTextColor(shieldCol, C_PANEL);
    if (!sdOk) kryon_drawString("SD Card Not Mounted", 94, 42, 2);
    else if (!g_hasScanned) kryon_drawString("System Ready", 94, 42, 2);
    else if (g_threatCount == 0) kryon_drawString("Device Protected", 94, 42, 2);
    else kryon_drawString("Threats Detected!", 94, 42, 2);

    char sub[48], num[16];
    kryon_setTextColor(C_MUTED, C_PANEL);
    if (g_hasScanned) {
        s_copy(sub, "Last: ", sizeof(sub));
        u32_to_str(g_filesScanned, num); s_cat(sub, num, sizeof(sub));
        s_cat(sub, " files, ", sizeof(sub));
        u32_to_str((uint32_t)g_threatCount, num); s_cat(sub, num, sizeof(sub));
        s_cat(sub, " hits", sizeof(sub));
    } else {
        s_copy(sub, "JS + WASM + AOT + MD5 Engine", sizeof(sub));
    }
    kryon_drawString(sub, 94, 64, 1);
    kryon_drawString(sdOk ? "SD: Mounted (/sd)" : "Tap Quick Scan to mount SD", 94, 80, 1);

    // Action Buttons
    int32_t bw = SW - 24;
    drawBtn(12, 108, bw, 28, "1. Quick Scan (/sd/apps)",   C_DKGREEN, C_GREEN);
    drawBtn(12, 140, bw, 28, "2. Full SD Scan (/sd)",       C_CARD,    C_CYAN);
    drawBtn(12, 172, bw, 28, "3. Scan File / Folder...",    C_CARD,    C_BLUE);
    drawBtn(12, 204, bw, 28, "4. Quarantine Vault",         C_PANEL,   C_AMBER);

    endFrame();
}

static void drawResultsScreen(float phase) {
    beginFrame();
    drawHeader("Scan Results", (g_threatCount > 0) ? C_RED : C_GREEN);

    if (g_threatCount == 0) {
        drawAnimatedShield(SW / 2, 92, phase, C_GREEN, 0);
        kryon_setTextColor(C_GREEN, C_BG);
        kryon_drawString("ALL CLEAR - NO THREATS", 36, 134, 2);

        char info[48], num[16];
        s_copy(info, "Scanned ", sizeof(info));
        u32_to_str(g_filesScanned, num); s_cat(info, num, sizeof(info));
        s_cat(info, " files in ", sizeof(info));
        u32_to_str(g_lastScanMs, num); s_cat(info, num, sizeof(info));
        s_cat(info, " ms", sizeof(info));
        kryon_setTextColor(C_MUTED, C_BG);
        kryon_drawString(info, 62, 160, 1);

        drawBtn(16, SH - 40, SW - 32, 28, "BACK TO HOME", C_BLUE, C_CYAN);
        endFrame();
        return;
    }

    // Threat List (3 visible rows)
    for (int r = 0; r < 3; r++) {
        int idx = g_scrollThreat + r;
        if (idx >= g_threatCount) break;
        ThreatItem* t = &g_threats[idx];
        int32_t ry = 34 + r * 48;
        uint16_t bg = (idx == g_selThreat) ? C_CARD : C_PANEL;
        uint16_t bd = (t->handled) ? C_BORDER : ((t->severity == SEV_HIGH) ? C_RED : C_AMBER);
        kryon_fillRoundRect(10, ry, SW - 20, 44, 5, bg);
        kryon_drawRoundRect(10, ry, SW - 20, 44, 5, bd);

        const char* tag = t->handled == 1 ? "QUAR" : t->handled == 2 ? "DEL" : (t->severity == SEV_HIGH ? "HIGH" : "MED");
        uint16_t tagBg = t->handled ? C_BORDER : (t->severity == SEV_HIGH ? C_RED : C_AMBER);
        kryon_fillRoundRect(16, ry + 6, 36, 14, 3, tagBg);
        kryon_setTextColor(C_WHITE, tagBg);
        kryon_drawString(tag, 20, ry + 9, 1);

        kryon_setTextColor(C_WHITE, bg);
        char fn[32];
        s_copy(fn, base_name(t->path), sizeof(fn));
        kryon_drawString(fn, 58, ry + 6, 2);

        kryon_setTextColor(C_MUTED, bg);
        char rsn[42];
        s_copy(rsn, t->reason, sizeof(rsn));
        kryon_drawString(rsn, 16, ry + 28, 1);
    }

    // Bottom Actions
    drawSmallBtn(10,  182, 76, 24, "Quarantine", C_DKGREEN, C_GREEN);
    drawSmallBtn(92,  182, 60, 24, "Delete",     C_DKRED,   C_RED);
    drawSmallBtn(158, 182, 42, 24, "Up",         C_PANEL,   C_BORDER);
    drawSmallBtn(206, 182, 42, 24, "Dn",         C_PANEL,   C_BORDER);
    drawSmallBtn(254, 182, 56, 24, "Home",       C_BLUE,    C_CYAN);

    kryon_setTextColor(C_MUTED, C_BG);
    kryon_drawString("Tap a threat row, then choose action", 12, 214, 1);

    endFrame();
}

static void drawQuarantineScreen(void) {
    beginFrame();
    drawHeader("Quarantine Vault", C_AMBER);

    if (g_quarCount == 0) {
        kryon_setTextColor(C_MUTED, C_BG);
        kryon_drawString("Quarantine Vault is empty", 50, 108, 2);
    } else {
        for (int i = 0; i < 4 && i < g_quarCount; i++) {
            int32_t ry = 36 + i * 36;
            uint16_t bg = (i == g_selQuar) ? C_CARD : C_PANEL;
            kryon_fillRoundRect(10, ry, SW - 20, 32, 5, bg);
            kryon_drawRoundRect(10, ry, SW - 20, 32, 5, (i == g_selQuar) ? C_AMBER : C_BORDER);
            kryon_setTextColor(C_WHITE, bg);
            kryon_drawString(g_quarList[i], 18, ry + 8, 2);
        }
    }

    drawBtn(12,  SH - 40, 140, 28, "DELETE FILE", C_DKRED, C_RED);
    drawBtn(168, SH - 40, 140, 28, "BACK",        C_BLUE,  C_CYAN);
    endFrame();
}

// ============================================================================
// Main Loop
// ============================================================================
int main(void) {
    SW = kryon_screenWidth();
    SH = kryon_screenHeight();
    if (SW <= 0) SW = 320;
    if (SH <= 0) SH = 240;

    g_useSprite = kryon_createSprite(SW, SH);

    int32_t scr = SCR_HOME;
    int32_t wasTouched = 0;
    float phase = 0.0f;

    while (!kryon_shouldExit()) {
        phase += 0.03f;
        if (phase >= 1.0f) phase -= 1.0f;

        if (scr == SCR_HOME) drawHomeScreen(phase);
        else if (scr == SCR_RESULTS) drawResultsScreen(phase);
        else if (scr == SCR_QUARANTINE) drawQuarantineScreen();

        int32_t tx = 0, ty = 0;
        int32_t touched = kryon_getTouch(&tx, &ty);
        int32_t tap = (touched && !wasTouched);
        wasTouched = touched;

        if (kryon_kbHasKey()) {
            int32_t k = kryon_kbGetKey();
            if (k == 'q' || k == 'Q' || k == 27) break;
        }

        if (tap) {
            if (tx >= SW - 36 && ty <= 30) break;

            if (scr == SCR_HOME) {
                int32_t bw = SW - 24;
                if (hit(tx, ty, 12, 108, bw, 28)) {
                    if (!kryon_fsIsSDMounted()) kryon_fsMountSD();
                    runScanTarget("/sd/apps");
                    scr = SCR_RESULTS;
                } else if (hit(tx, ty, 12, 140, bw, 28)) {
                    if (!kryon_fsIsSDMounted()) kryon_fsMountSD();
                    runScanTarget("/sd");
                    scr = SCR_RESULTS;
                } else if (hit(tx, ty, 12, 172, bw, 28)) {
                    char picked[PATH_LEN];
                    picked[0] = '\0';
                    if (kryon_fsPick("Pick File or Folder", 0, picked, sizeof(picked)) > 0 && picked[0]) {
                        runScanTarget(picked);
                        scr = SCR_RESULTS;
                    }
                } else if (hit(tx, ty, 12, 204, bw, 28)) {
                    refreshQuarantine();
                    scr = SCR_QUARANTINE;
                }
            } else if (scr == SCR_RESULTS) {
                if (g_threatCount == 0) {
                    if (hit(tx, ty, 16, SH - 40, SW - 32, 28)) scr = SCR_HOME;
                } else {
                    for (int r = 0; r < 3; r++) {
                        int idx = g_scrollThreat + r;
                        if (idx < g_threatCount && hit(tx, ty, 10, 34 + r * 48, SW - 20, 44)) {
                            g_selThreat = idx;
                        }
                    }
                    if (hit(tx, ty, 10, 182, 76, 24)) quarantineThreat(g_selThreat);
                    else if (hit(tx, ty, 92, 182, 60, 24)) deleteThreat(g_selThreat);
                    else if (hit(tx, ty, 158, 182, 42, 24)) {
                        if (g_scrollThreat > 0) g_scrollThreat--;
                    } else if (hit(tx, ty, 206, 182, 42, 24)) {
                        if (g_scrollThreat + 3 < g_threatCount) g_scrollThreat++;
                    } else if (hit(tx, ty, 254, 182, 56, 24)) scr = SCR_HOME;
                }
            } else if (scr == SCR_QUARANTINE) {
                for (int i = 0; i < 4 && i < g_quarCount; i++) {
                    if (hit(tx, ty, 10, 36 + i * 36, SW - 20, 32)) g_selQuar = i;
                }
                if (hit(tx, ty, 12, SH - 40, 140, 28) && g_selQuar < g_quarCount) {
                    char qp[PATH_LEN];
                    s_copy(qp, "/sd/.quarantine/", PATH_LEN);
                    s_cat(qp, g_quarList[g_selQuar], PATH_LEN);
                    kryon_fsDelete(qp);
                    refreshQuarantine();
                } else if (hit(tx, ty, 168, SH - 40, 140, 28)) {
                    scr = SCR_HOME;
                }
            }
        }
        kryon_delay(20);
    }

    if (g_useSprite) kryon_deleteSprite();
    return 0;
}
