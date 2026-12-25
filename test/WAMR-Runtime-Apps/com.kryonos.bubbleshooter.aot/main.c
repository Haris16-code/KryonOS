/**
 * KryonOS Bubble Shooter (Responsive, Sliced Buffer, 2D/3D & Multi-Input)
 * WAMR Xtensa AOT Edition
 */

#include "../../../sdk/kryon_wasm.h"

// ============================================================
// 1. Standard RGB565 Color Constants
// ============================================================
#define BLACK      0x0000
#define NAVY       0x000F
#define DARKGREEN  0x03E0
#define DARKNAVY   0x10A2
#define MODAL_BG   0x18C3
#define DARKGREY   0x7BEF
#define LIGHTGREY  0xC618
#define BLUE       0x001F
#define GREEN      0x07E0
#define CYAN       0x07FF
#define RED        0xF800
#define MAGENTA    0xF81F
#define YELLOW     0xFFE0
#define WHITE      0xFFFF
#define ORANGE     0xFD20

#define COLOR_BG     BLACK
#define COLOR_BORDER DARKGREY
#define COLOR_DANGER RED

#define NUM_COLORS 6
static const uint16_t BUBBLE_COLORS[NUM_COLORS] = { RED, GREEN, 0x239F, YELLOW, MAGENTA, CYAN };
static const uint16_t BUBBLE_DARK[NUM_COLORS]   = { 0x8800, 0x03E0, 0x0190, 0x8400, 0x8010, 0x03EF };
static const uint16_t BUBBLE_LIGHT[NUM_COLORS]  = { 0xFB6D, 0x7FF0, 0x7D9F, 0xFFF0, 0xFCBF, 0x9FFF };

// ============================================================
// 2. Display & Responsive Layout Configuration
// ============================================================
static int32_t SCREEN_W = 320;
static int32_t SCREEN_H = 240;
#define SLICE_H 30

static int32_t TOP_Y = 26;
static int32_t BUBBLE_RADIUS = 8;
static int32_t BUBBLE_DIAMETER = 16;
static int32_t ROW_HEIGHT = 14;
static int32_t EVEN_COLS = 15;
static int32_t LEFT_WALL = 40;
static int32_t RIGHT_WALL = 280;
static int32_t SHOOTER_X = 160;
static int32_t SHOOTER_Y = 212;
static int32_t DANGER_Y = 178;
static int32_t GRID_ROWS = 12;

#define MAX_GRID_ROWS 20
#define MAX_GRID_COLS 20
#define MAX_CELLS     (MAX_GRID_ROWS * MAX_GRID_COLS)

static void compute_responsive_grid(void) {
    int32_t compact = (SCREEN_H < 170);
    TOP_Y = compact ? 20 : 26;
    BUBBLE_RADIUS = compact ? 5 : ((SCREEN_W > SCREEN_H) ? 8 : 10);
    BUBBLE_DIAMETER = BUBBLE_RADIUS * 2;
    ROW_HEIGHT = (int32_t)((float)BUBBLE_RADIUS * 1.732f + 0.5f);
    if (ROW_HEIGHT < 8) ROW_HEIGHT = 8;

    int32_t maxColsFit = (SCREEN_W - 16) / BUBBLE_DIAMETER;
    int32_t cap = (SCREEN_W > SCREEN_H) ? 15 : 19;
    EVEN_COLS = maxColsFit;
    if (EVEN_COLS > cap) EVEN_COLS = cap;
    if (EVEN_COLS < 9) EVEN_COLS = 9;
    if ((EVEN_COLS % 2) == 0) EVEN_COLS--;

    int32_t playW = EVEN_COLS * BUBBLE_DIAMETER;
    LEFT_WALL = (SCREEN_W - playW) >> 1;
    RIGHT_WALL = LEFT_WALL + playW;

    SHOOTER_X = SCREEN_W >> 1;
    SHOOTER_Y = SCREEN_H - (compact ? 14 : 28);
    DANGER_Y = SHOOTER_Y - (compact ? 18 : 34);
    GRID_ROWS = ((DANGER_Y - TOP_Y - BUBBLE_RADIUS) / ROW_HEIGHT) + 1;
    if (GRID_ROWS < 7) GRID_ROWS = 7;
    if (GRID_ROWS > MAX_GRID_ROWS) GRID_ROWS = MAX_GRID_ROWS;
}

// ============================================================
// 3. Sliced Double-Buffering & Persistence
// ============================================================
static int32_t g_useBuffer = 0;
static int32_t g_curSliceY = 0;
static int32_t g_curSliceH = SLICE_H;

#define BEST_FILE "bubble_best.txt"
static int32_t g_highScore = 0;

static int s_len(const char* s) { int n = 0; while (s && s[n]) n++; return n; }

static void int_to_str(int32_t v, char* out) {
    char tmp[16];
    int n = 0, pos = 0;
    if (v == 0) { out[0] = '0'; out[1] = '\0'; return; }
    if (v < 0) { out[pos++] = '-'; v = -v; }
    while (v > 0 && n < 15) { tmp[n++] = (char)('0' + (v % 10)); v /= 10; }
    while (n > 0) out[pos++] = tmp[--n];
    out[pos] = '\0';
}

static void fmt_label_int(const char* prefix, int32_t val, char* out) {
    int p = 0;
    while (prefix[p]) { out[p] = prefix[p]; p++; }
    int_to_str(val, out + p);
}

static void load_high_score(void) {
    if (!kryon_fsExists(BEST_FILE)) return;
    char buf[32] = {0};
    if (kryon_fsReadText(BEST_FILE, buf, sizeof(buf)) <= 0) return;
    int32_t v = 0;
    for (int i = 0; buf[i] >= '0' && buf[i] <= '9'; i++) {
        v = v * 10 + (buf[i] - '0');
    }
    if (v >= 0) g_highScore = v;
}

static void save_high_score(void) {
    char buf[16];
    int_to_str(g_highScore, buf);
    kryon_fsWriteText(BEST_FILE, buf);
}

static int32_t g_soundEnabled = 1;

static void play_tone(int32_t freq, int32_t dur) {
    if (!g_soundEnabled) return;
    kryon_speakerPlayTone((uint32_t)freq, (uint32_t)dur, 60);
}

// Slice-aware drawing wrappers
static void g_fill_rect(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t c) {
    if (w <= 0 || h <= 0) return;
    if (y + h <= g_curSliceY || y >= g_curSliceY + g_curSliceH) return;
    kryon_fillRect(x, y - g_curSliceY, w, h, c);
}

static void g_draw_fast_hline(int32_t x, int32_t y, int32_t w, uint16_t c) {
    int32_t iy = y - g_curSliceY;
    if (w <= 0 || iy < 0 || iy >= g_curSliceH) return;
    kryon_drawFastHLine(x, iy, w, c);
}

static void g_draw_fast_vline(int32_t x, int32_t y, int32_t h, uint16_t c) {
    if (h <= 0) return;
    if (y + h <= g_curSliceY || y >= g_curSliceY + g_curSliceH) return;
    kryon_drawFastVLine(x, y - g_curSliceY, h, c);
}

static void g_draw_line(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint16_t c) {
    int32_t minY = y0 < y1 ? y0 : y1;
    int32_t maxY = y0 > y1 ? y0 : y1;
    if (maxY < g_curSliceY || minY >= g_curSliceY + g_curSliceH) return;
    kryon_drawLine(x0, y0 - g_curSliceY, x1, y1 - g_curSliceY, c);
}

static void g_fill_round_rect(int32_t x, int32_t y, int32_t w, int32_t h, int32_t r, uint16_t c) {
    if (w <= 0 || h <= 0) return;
    if (y + h <= g_curSliceY || y >= g_curSliceY + g_curSliceH) return;
    kryon_fillRoundRect(x, y - g_curSliceY, w, h, r, c);
}

static void g_draw_round_rect(int32_t x, int32_t y, int32_t w, int32_t h, int32_t r, uint16_t c) {
    if (w <= 0 || h <= 0) return;
    if (y + h <= g_curSliceY || y >= g_curSliceY + g_curSliceH) return;
    kryon_drawRoundRect(x, y - g_curSliceY, w, h, r, c);
}

static void g_fill_circle(int32_t x, int32_t y, int32_t r, uint16_t c) {
    if (r <= 0) return;
    if (y + r < g_curSliceY || y - r >= g_curSliceY + g_curSliceH) return;
    kryon_fillCircle(x, y - g_curSliceY, r, c);
}

static void g_draw_circle(int32_t x, int32_t y, int32_t r, uint16_t c) {
    if (r <= 0) return;
    if (y + r < g_curSliceY || y - r >= g_curSliceY + g_curSliceH) return;
    kryon_drawCircle(x, y - g_curSliceY, r, c);
}

static void g_draw_text(const char* txt, int32_t x, int32_t y, uint16_t fg, int32_t bg, int32_t font) {
    int32_t ch = (font == 4) ? 26 : ((font == 2) ? 18 : 12);
    if (y + ch < g_curSliceY || y >= g_curSliceY + g_curSliceH) return;
    kryon_setTextColor(fg, bg >= 0 ? (uint32_t)bg : fg);
    kryon_drawString(txt, x, y - g_curSliceY, font);
}

static void g_draw_text_centered(const char* txt, int32_t cx, int32_t cy, uint16_t fg, int32_t bg, int32_t font) {
    int32_t cw = (font == 4) ? 14 : ((font == 2) ? 8 : 6);
    g_draw_text(txt, cx - ((s_len(txt) * cw) >> 1), cy, fg, bg, font);
}

// ============================================================
// 4. Game State & Animation Queues
// ============================================================
#define STATE_TITLE    0
#define STATE_PLAYING  1
#define STATE_PAUSED   2
#define STATE_GAMEOVER 3
#define STATE_VICTORY  4

static int32_t g_gameState = STATE_TITLE;
static int32_t g_shouldExit = 0;
static int32_t g_is3DMode = 1;
static int32_t g_showFps = 1;
static int32_t g_menuIdx = 0;
#define MENU_COUNT 6

static uint32_t g_fpsFrames = 0;
static uint32_t g_fpsLastMs = 0;
static int32_t  g_currentFps = 0;

static int32_t g_score = 0;
static int32_t g_shotsFired = 0;
static const int32_t g_missesUntilDrop = 5;
static int32_t g_currentMisses = 0;
static int32_t g_ceilingDropCount = 0;

static int8_t g_grid[MAX_GRID_ROWS][MAX_GRID_COLS];
static int32_t g_currentBubbleColor = 0;
static int32_t g_nextBubbleColor = 0;

static struct {
    int32_t active;
    float x, y, vx, vy;
    int32_t color;
} g_bullet;

static float g_cannonAngle = -1.5707963f;

#define MAX_POPS  24
#define MAX_FALLS 40
#define MAX_PARTS 12

typedef struct {
    int32_t active;
    float x, y, radius, maxRadius, alpha;
    uint16_t color;
    float sx[6], sy[6], svx[6], svy[6];
} PopAnim;

typedef struct {
    int32_t active;
    float x, y, vx, vy;
    int32_t colorIdx;
} FallAnim;

typedef struct {
    int32_t active;
    float x, y, alpha;
    uint16_t color;
    char text[16];
} ScorePopup;

static PopAnim    g_pops[MAX_POPS];
static FallAnim   g_falls[MAX_FALLS];
static ScorePopup g_parts[MAX_PARTS];

static int32_t g_isAimingTouch = 0;
static int32_t g_lastTouch = 0;
static int32_t g_tbClickDown = 0;

// ============================================================
// 5. Hex Grid & Gameplay Mechanics
// ============================================================
static int32_t get_cols(int32_t r) {
    return (((r + g_ceilingDropCount) & 1) == 0) ? EVEN_COLS : (EVEN_COLS - 1);
}

static int32_t rand_int(int32_t n) {
    int32_t v = (int32_t)(kryon_mathRandom() * (float)n);
    if (v < 0) v = 0;
    if (v >= n) v = n - 1;
    return v;
}

static void init_grid(int32_t startingRows) {
    g_ceilingDropCount = 0;
    for (int32_t r = 0; r < GRID_ROWS; r++) {
        int32_t cols = get_cols(r);
        for (int32_t c = 0; c < MAX_GRID_COLS; c++) {
            g_grid[r][c] = (r < startingRows && c < cols) ? (int8_t)rand_int(NUM_COLORS) : -1;
        }
    }
}

static void get_cell_pos(int32_t r, int32_t c, int32_t* outX, int32_t* outY) {
    int32_t isOdd = (((r + g_ceilingDropCount) & 1) != 0);
    int32_t startX = isOdd ? (LEFT_WALL + BUBBLE_RADIUS * 2) : (LEFT_WALL + BUBBLE_RADIUS);
    *outX = startX + c * BUBBLE_DIAMETER;
    *outY = TOP_Y + BUBBLE_RADIUS + r * ROW_HEIGHT;
}

static int32_t get_hex_neighbors(int32_t r, int32_t c, int32_t outR[6], int32_t outC[6]) {
    int32_t isOdd = (((r + g_ceilingDropCount) & 1) != 0);
    int32_t dr[6] = { 0, 0, -1, -1, 1, 1 };
    int32_t dcOdd[6]  = { -1, 1,  0, 1,  0, 1 };
    int32_t dcEven[6] = { -1, 1, -1, 0, -1, 0 };
    int32_t* dc = isOdd ? dcOdd : dcEven;

    int32_t cnt = 0;
    for (int i = 0; i < 6; i++) {
        int32_t nr = r + dr[i];
        int32_t nc = c + dc[i];
        if (nr >= 0 && nr < GRID_ROWS && nc >= 0 && nc < get_cols(nr)) {
            outR[cnt] = nr;
            outC[cnt] = nc;
            cnt++;
        }
    }
    return cnt;
}

static int32_t get_random_active_color(void) {
    int32_t avail[NUM_COLORS];
    int32_t present[NUM_COLORS] = {0};
    int32_t cnt = 0;
    for (int32_t r = 0; r < GRID_ROWS; r++) {
        int32_t cols = get_cols(r);
        for (int32_t c = 0; c < cols; c++) {
            int8_t clr = g_grid[r][c];
            if (clr >= 0 && clr < NUM_COLORS && !present[clr]) {
                present[clr] = 1;
                avail[cnt++] = clr;
            }
        }
    }
    if (cnt == 0) return rand_int(NUM_COLORS);
    return avail[rand_int(cnt)];
}

static void next_turn_bubble(void) {
    g_currentBubbleColor = g_nextBubbleColor;
    g_nextBubbleColor = get_random_active_color();
}

static void add_score(int32_t pts) {
    g_score += pts;
    if (g_score > g_highScore) {
        g_highScore = g_score;
        save_high_score();
    }
}

static void reset_game(void) {
    g_score = 0;
    g_shotsFired = 0;
    g_currentMisses = 0;
    for (int i = 0; i < MAX_POPS; i++)  g_pops[i].active = 0;
    for (int i = 0; i < MAX_FALLS; i++) g_falls[i].active = 0;
    for (int i = 0; i < MAX_PARTS; i++) g_parts[i].active = 0;
    g_bullet.active = 0;
    g_cannonAngle = -1.5707963f;

    int32_t startRows = (GRID_ROWS * 38) / 100;
    if (startRows > 4) startRows = 4;
    if (startRows < 2) startRows = 2;
    init_grid(startRows);

    g_nextBubbleColor = get_random_active_color();
    next_turn_bubble();
    g_gameState = STATE_PLAYING;
}

static void spawn_score_popup(float x, float y, const char* txt, uint16_t color) {
    int slot = 0;
    for (int i = 0; i < MAX_PARTS; i++) {
        if (!g_parts[i].active) { slot = i; break; }
    }
    g_parts[slot].active = 1;
    g_parts[slot].x = x;
    g_parts[slot].y = y;
    g_parts[slot].alpha = 24.0f;
    g_parts[slot].color = color;
    int k = 0;
    while (txt[k] && k < 15) { g_parts[slot].text[k] = txt[k]; k++; }
    g_parts[slot].text[k] = '\0';
}

static void trigger_bubble_pop(float x, float y, int32_t colorIdx) {
    static const float svx[6] = { -2.0f,  2.0f, -1.5f, 1.5f,  0.0f, 0.0f };
    static const float svy[6] = { -1.5f, -1.5f,  2.0f, 2.0f, -2.5f, 2.5f };
    for (int i = 0; i < MAX_POPS; i++) {
        if (!g_pops[i].active) {
            g_pops[i].active = 1;
            g_pops[i].x = x;
            g_pops[i].y = y;
            g_pops[i].color = BUBBLE_COLORS[colorIdx];
            g_pops[i].radius = (float)BUBBLE_RADIUS;
            g_pops[i].maxRadius = (float)(BUBBLE_RADIUS + 7);
            g_pops[i].alpha = 8.0f;
            for (int s = 0; s < 6; s++) {
                g_pops[i].sx[s] = x;
                g_pops[i].sy[s] = y;
                g_pops[i].svx[s] = svx[s];
                g_pops[i].svy[s] = svy[s];
            }
            break;
        }
    }
    play_tone(1200, 30);
}

static void trigger_bubble_fall(float x, float y, int32_t colorIdx) {
    for (int i = 0; i < MAX_FALLS; i++) {
        if (!g_falls[i].active) {
            g_falls[i].active = 1;
            g_falls[i].x = x;
            g_falls[i].y = y;
            g_falls[i].colorIdx = colorIdx;
            g_falls[i].vx = (kryon_mathRandom() - 0.5f) * 2.4f;
            g_falls[i].vy = -1.8f - kryon_mathRandom() * 1.4f;
            break;
        }
    }
}

static void update_animations(float stepScale) {
    for (int i = 0; i < MAX_POPS; i++) {
        if (!g_pops[i].active) continue;
        g_pops[i].radius += 0.8f * stepScale;
        g_pops[i].alpha -= stepScale;
        for (int s = 0; s < 6; s++) {
            g_pops[i].sx[s] += g_pops[i].svx[s] * stepScale;
            g_pops[i].sy[s] += g_pops[i].svy[s] * stepScale;
        }
        if (g_pops[i].alpha <= 0.0f || g_pops[i].radius >= g_pops[i].maxRadius) {
            g_pops[i].active = 0;
        }
    }

    for (int i = 0; i < MAX_FALLS; i++) {
        if (!g_falls[i].active) continue;
        g_falls[i].x += g_falls[i].vx * stepScale;
        g_falls[i].y += g_falls[i].vy * stepScale;
        g_falls[i].vy += 0.45f * stepScale;
        if (g_falls[i].y > (float)(SCREEN_H + 15)) {
            g_falls[i].active = 0;
            add_score(20);
        }
    }

    for (int i = 0; i < MAX_PARTS; i++) {
        if (!g_parts[i].active) continue;
        g_parts[i].y -= 0.9f * stepScale;
        g_parts[i].alpha -= stepScale;
        if (g_parts[i].alpha <= 0.0f) g_parts[i].active = 0;
    }
}

static uint8_t g_visited[MAX_GRID_ROWS][MAX_GRID_COLS];
static int16_t g_queueR[MAX_CELLS];
static int16_t g_queueC[MAX_CELLS];
static int16_t g_clusterR[MAX_CELLS];
static int16_t g_clusterC[MAX_CELLS];

static int32_t find_cluster(int32_t startR, int32_t startC, int32_t targetColor) {
    for (int r = 0; r < GRID_ROWS; r++)
        for (int c = 0; c < MAX_GRID_COLS; c++)
            g_visited[r][c] = 0;

    int32_t qHead = 0, qTail = 0, clLen = 0;
    g_visited[startR][startC] = 1;
    g_queueR[qTail] = (int16_t)startR;
    g_queueC[qTail] = (int16_t)startC;
    qTail++;

    while (qHead < qTail) {
        int32_t cr = g_queueR[qHead];
        int32_t cc = g_queueC[qHead];
        qHead++;

        g_clusterR[clLen] = (int16_t)cr;
        g_clusterC[clLen] = (int16_t)cc;
        clLen++;

        int32_t nr[6], nc[6];
        int32_t ncnt = get_hex_neighbors(cr, cc, nr, nc);
        for (int i = 0; i < ncnt; i++) {
            int32_t r2 = nr[i], c2 = nc[i];
            if (!g_visited[r2][c2] && g_grid[r2][c2] == targetColor) {
                g_visited[r2][c2] = 1;
                g_queueR[qTail] = (int16_t)r2;
                g_queueC[qTail] = (int16_t)c2;
                qTail++;
            }
        }
    }
    return clLen;
}

static void remove_floating_bubbles(void) {
    for (int r = 0; r < GRID_ROWS; r++)
        for (int c = 0; c < MAX_GRID_COLS; c++)
            g_visited[r][c] = 0;

    int32_t qHead = 0, qTail = 0;
    int32_t topCols = get_cols(0);
    for (int32_t c = 0; c < topCols; c++) {
        if (g_grid[0][c] >= 0) {
            g_visited[0][c] = 1;
            g_queueR[qTail] = 0;
            g_queueC[qTail] = (int16_t)c;
            qTail++;
        }
    }

    while (qHead < qTail) {
        int32_t cr = g_queueR[qHead];
        int32_t cc = g_queueC[qHead];
        qHead++;

        int32_t nr[6], nc[6];
        int32_t ncnt = get_hex_neighbors(cr, cc, nr, nc);
        for (int i = 0; i < ncnt; i++) {
            int32_t r2 = nr[i], c2 = nc[i];
            if (!g_visited[r2][c2] && g_grid[r2][c2] >= 0) {
                g_visited[r2][c2] = 1;
                g_queueR[qTail] = (int16_t)r2;
                g_queueC[qTail] = (int16_t)c2;
                qTail++;
            }
        }
    }

    int32_t dropped = 0;
    for (int32_t r = 0; r < GRID_ROWS; r++) {
        int32_t cols = get_cols(r);
        for (int32_t col = 0; col < cols; col++) {
            if (g_grid[r][col] >= 0 && !g_visited[r][col]) {
                int32_t px, py;
                get_cell_pos(r, col, &px, &py);
                trigger_bubble_fall((float)px, (float)py, g_grid[r][col]);
                g_grid[r][col] = -1;
                dropped++;
            }
        }
    }
    if (dropped > 0) {
        char buf[16];
        fmt_label_int("+", dropped * 20, buf);
        spawn_score_popup((float)SHOOTER_X, (float)(DANGER_Y - 24), buf, CYAN);
    }
}

static void check_game_over(void) {
    int32_t remaining = 0;
    for (int32_t r = 0; r < GRID_ROWS; r++) {
        int32_t cols = get_cols(r);
        for (int32_t c = 0; c < cols; c++) {
            if (g_grid[r][c] >= 0) {
                remaining++;
                int32_t px, py;
                get_cell_pos(r, c, &px, &py);
                if (r >= GRID_ROWS - 1 || (py + BUBBLE_RADIUS >= DANGER_Y)) {
                    g_gameState = STATE_GAMEOVER;
                    save_high_score();
                    play_tone(300, 200);
                    return;
                }
            }
        }
    }
    if (remaining == 0) {
        add_score(1000);
        g_gameState = STATE_VICTORY;
        play_tone(1500, 150);
    }
}

static void drop_ceiling(void) {
    g_ceilingDropCount++;
    for (int32_t r = GRID_ROWS - 1; r >= 1; r--) {
        int32_t cols = get_cols(r);
        for (int32_t c = 0; c < cols; c++) {
            g_grid[r][c] = g_grid[r - 1][c];
        }
    }
    int32_t topCols = get_cols(0);
    for (int32_t c = 0; c < topCols; c++) {
        g_grid[0][c] = (int8_t)rand_int(NUM_COLORS);
    }
    play_tone(450, 60);
    check_game_over();
}

static void snap_bullet_to_grid(void) {
    float bestDist = 1e9f;
    int32_t bestR = -1, bestC = -1;

    for (int32_t r = 0; r < GRID_ROWS; r++) {
        int32_t cols = get_cols(r);
        for (int32_t c = 0; c < cols; c++) {
            if (g_grid[r][c] == -1) {
                int32_t px, py;
                get_cell_pos(r, c, &px, &py);
                float dx = g_bullet.x - (float)px;
                float dy = g_bullet.y - (float)py;
                float d2 = dx * dx + dy * dy;

                int32_t hasAnchor = (r == 0);
                if (!hasAnchor) {
                    int32_t nr[6], nc[6];
                    int32_t ncnt = get_hex_neighbors(r, c, nr, nc);
                    for (int i = 0; i < ncnt; i++) {
                        if (g_grid[nr[i]][nc[i]] >= 0) { hasAnchor = 1; break; }
                    }
                }
                if (hasAnchor && d2 < bestDist) {
                    bestDist = d2;
                    bestR = r;
                    bestC = c;
                }
            }
        }
    }

    if (bestR != -1 && bestC != -1) {
        g_grid[bestR][bestC] = (int8_t)g_bullet.color;
        g_bullet.active = 0;

        int32_t clLen = find_cluster(bestR, bestC, g_bullet.color);
        if (clLen >= 3) {
            float popSumX = 0.0f, popSumY = 0.0f;
            for (int32_t i = 0; i < clLen; i++) {
                int32_t cr = g_clusterR[i], cc = g_clusterC[i];
                int32_t px, py;
                get_cell_pos(cr, cc, &px, &py);
                popSumX += (float)px;
                popSumY += (float)py;
                trigger_bubble_pop((float)px, (float)py, g_grid[cr][cc]);
                g_grid[cr][cc] = -1;
            }
            int32_t pts = clLen * 10;
            add_score(pts);
            char buf[16];
            fmt_label_int("+", pts, buf);
            spawn_score_popup(popSumX / (float)clLen, popSumY / (float)clLen, buf, YELLOW);
            remove_floating_bubbles();
        } else {
            g_currentMisses++;
            if (g_currentMisses >= g_missesUntilDrop) {
                g_currentMisses = 0;
                drop_ceiling();
            }
            play_tone(600, 20);
        }
        check_game_over();
        next_turn_bubble();
    } else {
        g_bullet.active = 0;
        next_turn_bubble();
    }
}

static void step_bullet(float stepScale) {
    if (!g_bullet.active) return;

    g_bullet.x += g_bullet.vx * stepScale;
    g_bullet.y += g_bullet.vy * stepScale;

    if (g_bullet.x - (float)BUBBLE_RADIUS <= (float)LEFT_WALL) {
        g_bullet.x = (float)(LEFT_WALL + BUBBLE_RADIUS);
        g_bullet.vx = -g_bullet.vx;
        play_tone(700, 15);
    } else if (g_bullet.x + (float)BUBBLE_RADIUS >= (float)RIGHT_WALL) {
        g_bullet.x = (float)(RIGHT_WALL - BUBBLE_RADIUS);
        g_bullet.vx = -g_bullet.vx;
        play_tone(700, 15);
    }

    if (g_bullet.y - (float)BUBBLE_RADIUS <= (float)TOP_Y) {
        snap_bullet_to_grid();
        return;
    }

    float hitDistSq = (float)((BUBBLE_DIAMETER - 2) * (BUBBLE_DIAMETER - 2));
    for (int32_t r = 0; r < GRID_ROWS; r++) {
        int32_t cols = get_cols(r);
        for (int32_t c = 0; c < cols; c++) {
            if (g_grid[r][c] >= 0) {
                int32_t px, py;
                get_cell_pos(r, c, &px, &py);
                float dx = g_bullet.x - (float)px;
                float dy = g_bullet.y - (float)py;
                if (dx * dx + dy * dy <= hitDistSq) {
                    snap_bullet_to_grid();
                    return;
                }
            }
        }
    }
}

static void fire_current_bubble(void) {
    if (g_gameState != STATE_PLAYING || g_bullet.active) return;
    float speed = (SCREEN_H < 170) ? 4.5f : ((SCREEN_W > SCREEN_H) ? 6.5f : 7.5f);
    g_bullet.x = (float)SHOOTER_X;
    g_bullet.y = (float)SHOOTER_Y;
    g_bullet.vx = kryon_mathCos(g_cannonAngle) * speed;
    g_bullet.vy = kryon_mathSin(g_cannonAngle) * speed;
    g_bullet.color = g_currentBubbleColor;
    g_bullet.active = 1;
    g_shotsFired++;
    play_tone(850, 25);
}

// ============================================================
// 6. 2D / 3D Sliced Rendering
// ============================================================
static void draw_bubble(int32_t cx, int32_t cy, int32_t colorIdx) {
    if (cy + BUBBLE_RADIUS < g_curSliceY || cy - BUBBLE_RADIUS >= g_curSliceY + g_curSliceH) return;
    if (colorIdx < 0 || colorIdx >= NUM_COLORS) return;
    uint16_t c = BUBBLE_COLORS[colorIdx];
    if (!g_is3DMode) {
        g_fill_circle(cx, cy, BUBBLE_RADIUS, c);
        g_draw_circle(cx, cy, BUBBLE_RADIUS, COLOR_BORDER);
        if (BUBBLE_RADIUS >= 6) g_fill_circle(cx - 2, cy - 2, 2, WHITE);
        return;
    }

    int32_t r = BUBBLE_RADIUS;
    g_fill_circle(cx, cy, r, BUBBLE_DARK[colorIdx]);
    int32_t rMid = (int32_t)((float)r * 0.85f + 0.5f);
    if (rMid < 2) rMid = 2;
    g_fill_circle(cx - 1, cy - 1, rMid, c);
    if (r >= 6) {
        int32_t off1 = (int32_t)((float)r * 0.25f + 0.5f);
        int32_t rLight = (int32_t)((float)r * 0.48f + 0.5f);
        if (rLight < 2) rLight = 2;
        g_fill_circle(cx - off1, cy - off1, rLight, BUBBLE_LIGHT[colorIdx]);

        int32_t off2 = (int32_t)((float)r * 0.35f + 0.5f);
        int32_t rSpec = (int32_t)((float)r * 0.2f + 0.5f);
        if (rSpec < 1) rSpec = 1;
        g_fill_circle(cx - off2, cy - off2, rSpec, WHITE);
    }
}

static void draw_grid_slice(void) {
    for (int32_t r = 0; r < GRID_ROWS; r++) {
        int32_t posY = TOP_Y + BUBBLE_RADIUS + r * ROW_HEIGHT;
        if (posY + BUBBLE_RADIUS < g_curSliceY || posY - BUBBLE_RADIUS >= g_curSliceY + g_curSliceH) continue;
        int32_t cols = get_cols(r);
        for (int32_t c = 0; c < cols; c++) {
            if (g_grid[r][c] >= 0) {
                int32_t px, py;
                get_cell_pos(r, c, &px, &py);
                draw_bubble(px, py, g_grid[r][c]);
            }
        }
    }
}

static void draw_aim_guide_slice(void) {
    float dx = kryon_mathCos(g_cannonAngle);
    float dy = kryon_mathSin(g_cannonAngle);
    float x0 = (float)SHOOTER_X;
    float y0 = (float)SHOOTER_Y;
    float x1 = x0 + dx * 120.0f;
    float y1 = y0 + dy * 120.0f;

    float minX = (float)(LEFT_WALL + BUBBLE_RADIUS);
    float maxX = (float)(RIGHT_WALL - BUBBLE_RADIUS);

    if (x1 < minX && dx < -0.001f) {
        float tL = (minX - x0) / dx;
        float hitY = y0 + dy * tL;
        g_draw_line((int32_t)x0, (int32_t)y0, (int32_t)minX, (int32_t)hitY, DARKGREY);
        g_draw_line((int32_t)minX, (int32_t)hitY,
                    (int32_t)(minX - dx * (120.0f - tL) * 0.6f),
                    (int32_t)(hitY + dy * (120.0f - tL) * 0.6f), DARKGREY);
    } else if (x1 > maxX && dx > 0.001f) {
        float tR = (maxX - x0) / dx;
        float hitY2 = y0 + dy * tR;
        g_draw_line((int32_t)x0, (int32_t)y0, (int32_t)maxX, (int32_t)hitY2, DARKGREY);
        g_draw_line((int32_t)maxX, (int32_t)hitY2,
                    (int32_t)(maxX - dx * (120.0f - tR) * 0.6f),
                    (int32_t)(hitY2 + dy * (120.0f - tR) * 0.6f), DARKGREY);
    } else {
        g_draw_line((int32_t)x0, (int32_t)y0, (int32_t)x1, (int32_t)y1, DARKGREY);
    }
}

static void render_slice(void) {
    int32_t compact = (SCREEN_H < 170);
    int32_t hdrH = TOP_Y - 2;

    if (g_curSliceY < hdrH + 2) {
        g_fill_rect(0, 0, SCREEN_W, hdrH, DARKNAVY);
        g_draw_fast_hline(0, hdrH, SCREEN_W, COLOR_BORDER);

        int32_t ty = (hdrH - (compact ? 8 : 14)) >> 1;
        int32_t f = compact ? 1 : 2;
        char sBuf[20], bBuf[20];
        fmt_label_int("S:", g_score, sBuf);
        fmt_label_int("B:", g_highScore, bBuf);
        g_draw_text(sBuf, 6, ty, WHITE, DARKNAVY, f);
        g_draw_text(bBuf, (SCREEN_W >= 280) ? 72 : 64, ty, YELLOW, DARKNAVY, f);
        if (g_showFps) {
            char fpsBuf[16];
            fmt_label_int("FPS:", g_currentFps, fpsBuf);
            g_draw_text(fpsBuf, (SCREEN_W >= 280) ? 148 : 120, (hdrH - 8) >> 1, GREEN, DARKNAVY, 1);
        }

        int32_t btnH = hdrH - 6;
        int32_t exX = SCREEN_W - 26;
        int32_t pX = exX - 26;
        int32_t mX = pX - 32;

        g_fill_round_rect(mX, 3, 28, btnH, 3, g_is3DMode ? CYAN : DARKGREY);
        g_draw_text(g_is3DMode ? "3D" : "2D", mX + 8, (hdrH - 8) >> 1,
                    g_is3DMode ? BLACK : WHITE, g_is3DMode ? CYAN : DARKGREY, 1);

        uint16_t pBg = (g_gameState == STATE_PAUSED) ? YELLOW : 0x2967;
        g_fill_round_rect(pX, 3, 22, btnH, 3, pBg);
        g_draw_text(g_gameState == STATE_PAUSED ? ">" : "II", pX + 6, (hdrH - 8) >> 1,
                    g_gameState == STATE_PAUSED ? BLACK : WHITE, pBg, 1);

        g_fill_round_rect(exX, 3, 22, btnH, 3, RED);
        g_draw_text("X", exX + 8, (hdrH - 8) >> 1, WHITE, RED, 1);
    }

    g_draw_fast_vline(LEFT_WALL - 1, TOP_Y, SCREEN_H - TOP_Y, COLOR_BORDER);
    g_draw_fast_vline(RIGHT_WALL + 1, TOP_Y, SCREEN_H - TOP_Y, COLOR_BORDER);
    g_draw_fast_hline(LEFT_WALL, DANGER_Y, RIGHT_WALL - LEFT_WALL, COLOR_DANGER);

    if (g_gameState == STATE_TITLE) {
        int32_t midX = SCREEN_W >> 1;
        int32_t midY = TOP_Y + ((SCREEN_H - TOP_Y) >> 1);
        g_draw_text_centered("BUBBLE SHOOTER", midX, midY - (compact ? 36 : 52), YELLOW, COLOR_BG, compact ? 2 : 4);
        g_draw_text_centered("KryonOS AOT Edition", midX, midY - (compact ? 14 : 18), CYAN, COLOR_BG, 2);

        int32_t stW = SCREEN_W - 40;
        if (stW > 170) stW = 170;
        int32_t stH = compact ? 24 : 34;
        int32_t stX = midX - (stW >> 1);
        int32_t stY = midY + (compact ? 8 : 14);
        g_fill_round_rect(stX, stY, stW, stH, 6, DARKGREEN);
        g_draw_text_centered("TAP / 5 START", midX, stY + ((stH - 14) >> 1), WHITE, DARKGREEN, 2);
        return;
    }

    draw_grid_slice();

    if (g_gameState == STATE_PLAYING || g_gameState == STATE_PAUSED) {
        int32_t warnX = LEFT_WALL + 6;
        for (int32_t w = 0; w < (g_missesUntilDrop - g_currentMisses); w++) {
            g_fill_circle(warnX, DANGER_Y + 7, 2, YELLOW);
            warnX += 8;
        }

        draw_aim_guide_slice();

        int32_t nextX = LEFT_WALL + BUBBLE_RADIUS + 8;
        if (!compact) g_draw_text("NEXT", nextX - 12, SHOOTER_Y - BUBBLE_RADIUS - 12, DARKGREY, COLOR_BG, 1);
        draw_bubble(nextX, SHOOTER_Y, g_nextBubbleColor);

        g_draw_circle(SHOOTER_X, SHOOTER_Y, BUBBLE_RADIUS + 4, COLOR_BORDER);
        if (!g_bullet.active) {
            draw_bubble(SHOOTER_X, SHOOTER_Y, g_currentBubbleColor);
        } else {
            draw_bubble((int32_t)g_bullet.x, (int32_t)g_bullet.y, g_bullet.color);
        }

        for (int i = 0; i < MAX_FALLS; i++) {
            if (g_falls[i].active) draw_bubble((int32_t)g_falls[i].x, (int32_t)g_falls[i].y, g_falls[i].colorIdx);
        }

        for (int i = 0; i < MAX_POPS; i++) {
            if (!g_pops[i].active) continue;
            g_draw_circle((int32_t)g_pops[i].x, (int32_t)g_pops[i].y, (int32_t)g_pops[i].radius, g_pops[i].color);
            for (int s = 0; s < 6; s++) {
                g_fill_circle((int32_t)g_pops[i].sx[s], (int32_t)g_pops[i].sy[s], 2, g_pops[i].color);
            }
        }

        for (int i = 0; i < MAX_PARTS; i++) {
            if (g_parts[i].active) {
                g_draw_text(g_parts[i].text, (int32_t)(g_parts[i].x - 10.0f), (int32_t)g_parts[i].y, g_parts[i].color, -1, 1);
            }
        }
    }

    if (g_gameState == STATE_PAUSED) {
        int32_t mw = 200, mh = 152;
        int32_t mx = (SCREEN_W - mw) >> 1;
        int32_t my = (SCREEN_H - mh) >> 1;
        g_fill_round_rect(mx, my, mw, mh, 6, MODAL_BG);
        g_draw_round_rect(mx, my, mw, mh, 6, CYAN);
        g_fill_rect(mx + 2, my + 2, mw - 4, 22, DARKNAVY);
        g_draw_text_centered("GAME MENU", SCREEN_W >> 1, my + 5, YELLOW, DARKNAVY, 2);

        const char* labels[MENU_COUNT];
        labels[0] = "Resume Game";
        labels[1] = g_soundEnabled ? "Sound: ON" : "Sound: OFF";
        labels[2] = g_is3DMode     ? "Graphics: 3D" : "Graphics: 2D";
        labels[3] = g_showFps      ? "Show FPS: ON" : "Show FPS: OFF";
        labels[4] = "Restart Game";
        labels[5] = "Exit to OS";

        int32_t oy = my + 28;
        for (int32_t i = 0; i < MENU_COUNT; i++) {
            int32_t sel = (i == g_menuIdx);
            if (sel) {
                g_fill_rect(mx + 8, oy, mw - 16, 18, CYAN);
                g_draw_text(labels[i], mx + 18, oy + 2, BLACK, CYAN, 2);
            } else {
                g_draw_text(labels[i], mx + 18, oy + 2, WHITE, MODAL_BG, 2);
            }
            oy += 20;
        }
    } else if (g_gameState == STATE_GAMEOVER || g_gameState == STATE_VICTORY) {
        int32_t mw = SCREEN_W - 24; if (mw > 210) mw = 210;
        int32_t mh = SCREEN_H - TOP_Y - 12; if (mh > 106) mh = 106;
        int32_t mx = (SCREEN_W - mw) >> 1;
        int32_t my = TOP_Y + ((SCREEN_H - TOP_Y - mh) >> 1);
        int32_t isVic = (g_gameState == STATE_VICTORY);

        g_fill_round_rect(mx, my, mw, mh, 8, MODAL_BG);
        g_draw_round_rect(mx, my, mw, mh, 8, isVic ? GREEN : RED);

        g_draw_text_centered(isVic ? "LEVEL CLEARED!" : "GAME OVER", SCREEN_W >> 1, my + 12,
                             isVic ? GREEN : RED, MODAL_BG, 2);

        char stats[40];
        fmt_label_int("Score: ", g_score, stats);
        int p = s_len(stats);
        const char* mid = "  Best: ";
        for (int k = 0; mid[k]; k++) stats[p++] = mid[k];
        int_to_str(g_highScore, stats + p);
        g_draw_text_centered(stats, SCREEN_W >> 1, my + 38, WHITE, MODAL_BG, 1);

        int32_t pbW = 126, pbH = 26;
        int32_t pbX = (SCREEN_W - pbW) >> 1;
        int32_t pbY = my + mh - pbH - 10;
        g_fill_round_rect(pbX, pbY, pbW, pbH, 5, BLUE);
        g_draw_text_centered("PLAY AGAIN", SCREEN_W >> 1, pbY + 6, WHITE, BLUE, 2);
    }
}

static void render_all(void) {
    if (g_useBuffer) {
        for (g_curSliceY = 0; g_curSliceY < SCREEN_H; g_curSliceY += SLICE_H) {
            g_curSliceH = SCREEN_H - g_curSliceY;
            if (g_curSliceH > SLICE_H) g_curSliceH = SLICE_H;
            kryon_bindSprite(1);
            kryon_fillScreen(COLOR_BG);
            render_slice();
            kryon_bindSprite(0);
            kryon_pushSprite(0, g_curSliceY);
        }
    } else {
        g_curSliceY = 0;
        g_curSliceH = SCREEN_H;
        kryon_fillScreen(COLOR_BG);
        render_slice();
    }
}

// ============================================================
// 7. Touch, Trackball & Keyboard Input
// ============================================================
static void update_cannon_aim(int32_t tx, int32_t ty) {
    float dx = (float)(tx - SHOOTER_X);
    float dy = (float)(ty - SHOOTER_Y);
    if (dy > -12.0f) dy = -12.0f;
    float angle = kryon_mathAtan2(dy, dx);
    if (angle < -2.88f) angle = -2.88f;
    if (angle > -0.26f) angle = -0.26f;
    g_cannonAngle = angle;
}

static void execute_menu_action(void) {
    switch (g_menuIdx) {
        case 0: g_gameState = STATE_PLAYING; break;
        case 1: g_soundEnabled = !g_soundEnabled; if (g_soundEnabled) play_tone(900, 25); break;
        case 2: g_is3DMode = !g_is3DMode; break;
        case 3: g_showFps = !g_showFps; break;
        case 4: reset_game(); break;
        case 5: g_shouldExit = 1; break;
    }
}

static void handle_inputs(float dt) {
    int32_t tx = 0, ty = 0;
    int32_t down = kryon_getTouch(&tx, &ty);

    if (down) {
        int32_t isNewTap = !g_lastTouch;
        if (isNewTap) {
            if (ty <= TOP_Y + 2) {
                int32_t exX = SCREEN_W - 26;
                int32_t pX = exX - 26;
                int32_t mX = pX - 32;
                if (tx >= exX - 4) { g_shouldExit = 1; g_lastTouch = 1; return; }
                if (tx >= pX - 2 && tx < exX) {
                    if (g_gameState == STATE_PLAYING) { g_gameState = STATE_PAUSED; g_menuIdx = 0; }
                    else if (g_gameState == STATE_PAUSED) g_gameState = STATE_PLAYING;
                    g_lastTouch = 1;
                    return;
                }
                if (tx >= mX - 2 && tx < pX) {
                    g_is3DMode = !g_is3DMode;
                    g_lastTouch = 1;
                    return;
                }
            }
            if (g_gameState == STATE_TITLE || g_gameState == STATE_GAMEOVER || g_gameState == STATE_VICTORY) {
                reset_game();
                g_lastTouch = 1;
                return;
            }
            if (g_gameState == STATE_PAUSED) {
                int32_t mw = 200, mh = 152;
                int32_t mx = (SCREEN_W - mw) >> 1;
                int32_t my = (SCREEN_H - mh) >> 1;
                if (tx >= mx && tx <= mx + mw && ty >= my + 28 && ty < my + 28 + MENU_COUNT * 20) {
                    g_menuIdx = (ty - (my + 28)) / 20;
                    execute_menu_action();
                } else if (tx < mx || tx > mx + mw || ty < my || ty > my + mh) {
                    g_gameState = STATE_PLAYING;
                }
                g_lastTouch = 1;
                return;
            }
            if (g_gameState == STATE_PLAYING && ty > TOP_Y && ty < SHOOTER_Y) {
                g_isAimingTouch = 1;
                update_cannon_aim(tx, ty);
            }
        } else if (g_isAimingTouch && g_gameState == STATE_PLAYING) {
            if (ty > TOP_Y && ty < SHOOTER_Y + 10) {
                update_cannon_aim(tx, ty);
            }
        }
    } else if (g_lastTouch && g_isAimingTouch) {
        g_isAimingTouch = 0;
        if (g_gameState == STATE_PLAYING && !g_bullet.active) {
            fire_current_bubble();
        }
    }
    g_lastTouch = down;

    // Trackball
    int32_t tbDx = 0, tbDy = 0;
    kryon_trackballGetDelta(&tbDx, &tbDy);
    if (g_gameState == STATE_PAUSED) {
        if (tbDy < 0) g_menuIdx = (g_menuIdx - 1 + MENU_COUNT) % MENU_COUNT;
        else if (tbDy > 0) g_menuIdx = (g_menuIdx + 1) % MENU_COUNT;
    } else if (tbDx != 0 && g_gameState == STATE_PLAYING) {
        g_cannonAngle += (float)tbDx * 0.08f;
        if (g_cannonAngle < -2.88f) g_cannonAngle = -2.88f;
        if (g_cannonAngle > -0.26f) g_cannonAngle = -0.26f;
    }
    int32_t tbClick = kryon_trackballIsClicked();
    if (tbClick && !g_tbClickDown) {
        if (g_gameState == STATE_TITLE || g_gameState == STATE_GAMEOVER || g_gameState == STATE_VICTORY) reset_game();
        else if (g_gameState == STATE_PAUSED) execute_menu_action();
        else fire_current_bubble();
    }
    g_tbClickDown = tbClick;

    // Keyboard
    int32_t aimDir = 0;
    if (kryon_kbHasKey()) {
        int32_t k = kryon_kbGetKey();
        if (k == 'q' || k == 'Q' || k == 27) {
            if (g_gameState == STATE_PLAYING) { g_gameState = STATE_PAUSED; g_menuIdx = 0; return; }
            if (g_gameState == STATE_PAUSED) { g_gameState = STATE_PLAYING; return; }
            g_shouldExit = 1;
            return;
        }
        if (k == '0' || k == 'm' || k == 'M') { g_is3DMode = !g_is3DMode; return; }
        if (k == 'p' || k == 'P') {
            if (g_gameState == STATE_PLAYING) { g_gameState = STATE_PAUSED; g_menuIdx = 0; }
            else if (g_gameState == STATE_PAUSED) g_gameState = STATE_PLAYING;
            return;
        }
        if (g_gameState == STATE_PAUSED) {
            if (k == 'w' || k == 'W' || k == 1 || k == 19) g_menuIdx = (g_menuIdx - 1 + MENU_COUNT) % MENU_COUNT;
            else if (k == 's' || k == 'S' || k == 2 || k == 20) g_menuIdx = (g_menuIdx + 1) % MENU_COUNT;
            else if (k == 13 || k == 10 || k == '\r' || k == '\n' || k == ' ' || k == '5') execute_menu_action();
            return;
        }
        if (k == 'a' || k == 'A' || k == 3 || k == '4') aimDir = -1;
        else if (k == 'd' || k == 'D' || k == 4 || k == '6') aimDir = 1;
        else if (k == 13 || k == 10 || k == '\r' || k == '\n' || k == ' ' || k == '5' ||
                 k == 'w' || k == 'W' || k == 1 || k == 19 || k == '2') {
            if (g_gameState == STATE_TITLE || g_gameState == STATE_GAMEOVER || g_gameState == STATE_VICTORY) reset_game();
            else fire_current_bubble();
        }
    }
    if (aimDir != 0 && g_gameState == STATE_PLAYING) {
        float stepDt = (dt > 0.03f) ? dt : 0.03f;
        g_cannonAngle += (float)aimDir * 1.9f * stepDt;
        if (g_cannonAngle < -2.88f) g_cannonAngle = -2.88f;
        if (g_cannonAngle > -0.26f) g_cannonAngle = -0.26f;
    }
}

// ============================================================
// 8. Main Loop
// ============================================================
int main(void) {
    int32_t sw = kryon_screenWidth();
    int32_t sh = kryon_screenHeight();
    if (sw >= 64 && sh >= 64) { SCREEN_W = sw; SCREEN_H = sh; }

    compute_responsive_grid();
    load_high_score();

    int32_t bufH = (SLICE_H < SCREEN_H) ? SLICE_H : SCREEN_H;
    g_useBuffer = kryon_createSprite(SCREEN_W, bufH);

    reset_game();
    g_gameState = STATE_TITLE;

    uint32_t prevTime = kryon_millis();
    g_fpsLastMs = prevTime;
    while (!g_shouldExit && !kryon_shouldExit()) {
        uint32_t now = kryon_millis();
        float dt = (float)(now - prevTime) * 0.001f;
        prevTime = now;
        if (dt < 0.0f) dt = 0.0f;
        if (dt > 0.06f) dt = 0.06f;
        float stepScale = dt * 60.0f;

        handle_inputs(dt);
        if (g_shouldExit) break;

        if (g_gameState == STATE_PLAYING) {
            if (g_bullet.active) {
                step_bullet(stepScale * 0.5f);
                if (g_bullet.active) step_bullet(stepScale * 0.5f);
            }
            update_animations(stepScale);
        }

        render_all();

        g_fpsFrames++;
        uint32_t fpsNow = kryon_millis();
        uint32_t fpsDt = fpsNow - g_fpsLastMs;
        if (fpsDt >= 500) {
            g_currentFps = (int32_t)((g_fpsFrames * 1000u) / fpsDt);
            g_fpsFrames = 0;
            g_fpsLastMs = fpsNow;
        }

        uint32_t frameTime = fpsNow - now;
        kryon_delay((frameTime < 16) ? (16 - frameTime) : 2);
    }

    if (g_useBuffer) {
        kryon_bindSprite(0);
        kryon_deleteSprite();
    }
    return 0;
}
