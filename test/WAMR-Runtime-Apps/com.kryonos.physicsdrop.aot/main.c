// Physics Drop - Verlet Integration Sandbox (WAMR Xtensa AOT Edition)
// Dynamic multi-resolution sliced double buffering

#include "../../../sdk/kryon_wasm.h"

#define BLACK 0x0000
#define WHITE 0xFFFF
#define RED   0xF800
#define BLUE  0x001F

#define MAX_POINTS   150
#define MAX_STICKS   150
#define SLICE_HEIGHT 30

typedef struct {
    float x, y;
    float oldx, oldy;
    int32_t pinned;
} Point;

typedef struct {
    int32_t p0;
    int32_t p1;
    float length;
} Stick;

static Point g_points[MAX_POINTS];
static Stick g_sticks[MAX_STICKS];
static int32_t g_numPoints = 0;
static int32_t g_numSticks = 0;

static int32_t g_sw = 320;
static int32_t g_sh = 240;
static int32_t g_slices = 8;
static int32_t g_useSprite = 0;

static const float GRAVITY  = 0.4f;
static const float FRICTION = 0.999f;
static const float BOUNCE   = 0.8f;

static float fast_sqrtf(float x) {
    if (x <= 0.0f) return 0.0f;
    return __builtin_sqrtf(x);
}

static void format_points_label(int32_t count, char* out) {
    // "Points: XXX/150"
    const char* prefix = "Points: ";
    int pos = 0;
    while (prefix[pos]) { out[pos] = prefix[pos]; pos++; }

    if (count >= 100) {
        out[pos++] = (char)('0' + (count / 100) % 10);
        out[pos++] = (char)('0' + (count / 10) % 10);
        out[pos++] = (char)('0' + (count % 10));
    } else if (count >= 10) {
        out[pos++] = (char)('0' + (count / 10));
        out[pos++] = (char)('0' + (count % 10));
    } else {
        out[pos++] = (char)('0' + count);
    }

    const char* suffix = "/150";
    for (int i = 0; suffix[i]; i++) out[pos++] = suffix[i];
    out[pos] = '\0';
}

static int32_t add_point(float x, float y) {
    if (g_numPoints >= MAX_POINTS) return -1;
    int32_t idx = g_numPoints++;
    g_points[idx].x = x;
    g_points[idx].y = y;
    g_points[idx].oldx = x;
    g_points[idx].oldy = y;
    g_points[idx].pinned = 0;
    return idx;
}

static void add_stick(int32_t p0, int32_t p1, float length) {
    if (g_numSticks >= MAX_STICKS) return;
    int32_t idx = g_numSticks++;
    g_sticks[idx].p0 = p0;
    g_sticks[idx].p1 = p1;
    g_sticks[idx].length = length;
}

static void update_points(void) {
    for (int32_t i = 0; i < g_numPoints; i++) {
        Point* p = &g_points[i];
        if (!p->pinned) {
            float vx = (p->x - p->oldx) * FRICTION;
            float vy = (p->y - p->oldy) * FRICTION;
            p->oldx = p->x;
            p->oldy = p->y;
            p->x += vx;
            p->y += vy + GRAVITY;
        }
    }
}

static void update_sticks(void) {
    for (int32_t i = 0; i < g_numSticks; i++) {
        Stick* s = &g_sticks[i];
        Point* p0 = &g_points[s->p0];
        Point* p1 = &g_points[s->p1];
        float dx = p1->x - p0->x;
        float dy = p1->y - p0->y;
        float dist = fast_sqrtf(dx * dx + dy * dy);
        if (dist == 0.0f) continue;

        float diff = s->length - dist;
        float percent = (diff / dist) * 0.5f;
        float offsetX = dx * percent;
        float offsetY = dy * percent;

        if (!p0->pinned) { p0->x -= offsetX; p0->y -= offsetY; }
        if (!p1->pinned) { p1->x += offsetX; p1->y += offsetY; }
    }
}

static void constrain_points(void) {
    float swf = (float)g_sw;
    float shf = (float)g_sh;
    for (int32_t i = 0; i < g_numPoints; i++) {
        Point* p = &g_points[i];
        if (p->pinned) continue;
        float vx = (p->x - p->oldx) * FRICTION;
        float vy = (p->y - p->oldy) * FRICTION;

        if (p->x < 0.0f) { p->x = 0.0f; p->oldx = p->x + vx * BOUNCE; }
        else if (p->x > swf) { p->x = swf; p->oldx = p->x + vx * BOUNCE; }

        if (p->y < 0.0f) { p->y = 0.0f; p->oldy = p->y + vy * BOUNCE; }
        else if (p->y > shf) { p->y = shf; p->oldy = p->y + vy * BOUNCE; }
    }
}

static void draw_content(int32_t startY) {
    for (int32_t i = 0; i < g_numSticks; i++) {
        Stick* s = &g_sticks[i];
        Point* p0 = &g_points[s->p0];
        Point* p1 = &g_points[s->p1];
        kryon_drawLine((int32_t)p0->x, (int32_t)p0->y - startY,
                       (int32_t)p1->x, (int32_t)p1->y - startY, WHITE);
    }

    for (int32_t j = 0; j < g_numPoints; j++) {
        Point* p = &g_points[j];
        kryon_fillRect((int32_t)p->x - 1, (int32_t)p->y - 1 - startY, 3, 3, BLUE);
    }

    if (g_numPoints == 0) {
        kryon_setTextColor(WHITE, BLACK);
        kryon_drawString("Draw falling lines!", (g_sw - 160) / 2, (g_sh * 48) / 100 - startY, 2);
    } else {
        char buf[24];
        format_points_label(g_numPoints, buf);
        kryon_setTextColor(WHITE, BLACK);
        kryon_drawString(buf, 70, 10 - startY, 1);
    }

    kryon_fillRect(0, 0 - startY, 60, 30, RED);
    kryon_setTextColor(WHITE, RED);
    kryon_drawString("CLEAR", 15, 10 - startY, 1);
}

static void draw_scene(void) {
    if (g_useSprite) {
        for (int32_t slice = 0; slice < g_slices; slice++) {
            int32_t startY = slice * SLICE_HEIGHT;
            kryon_bindSprite(1);
            kryon_fillScreen(BLACK);
            draw_content(startY);
            kryon_bindSprite(0);
            kryon_pushSprite(0, startY);
        }
    } else {
        kryon_fillScreen(BLACK);
        draw_content(0);
    }
}

int main(void) {
    g_sw = kryon_screenWidth();
    g_sh = kryon_screenHeight();
    if (g_sw <= 0) g_sw = 320;
    if (g_sh <= 0) g_sh = 240;

    g_slices = (g_sh + SLICE_HEIGHT - 1) / SLICE_HEIGHT;
    g_useSprite = kryon_createSprite(g_sw, SLICE_HEIGHT);

    int32_t isDrawing = 0;
    int32_t lastPointIdx = -1;
    int32_t tx = 0, ty = 0;

    draw_scene();

    while (!kryon_shouldExit()) {
        if (kryon_getTouch(&tx, &ty)) {
            if (tx >= g_sw - 40 && ty <= 40) {
                break;
            }
            if (tx < 60 && ty < 30) {
                g_numPoints = 0;
                g_numSticks = 0;
                isDrawing = 0;
                lastPointIdx = -1;
                draw_scene();
                kryon_delay(300);
                continue;
            } else {
                float fx = (float)tx;
                float fy = (float)ty;
                if (!isDrawing) {
                    isDrawing = 1;
                    lastPointIdx = add_point(fx, fy);
                    if (lastPointIdx != -1) {
                        g_points[lastPointIdx].pinned = 1;
                    }
                } else if (lastPointIdx != -1) {
                    Point* lp = &g_points[lastPointIdx];
                    float dx = fx - lp->x;
                    float dy = fy - lp->y;
                    float dist = fast_sqrtf(dx * dx + dy * dy);
                    if (dist > 15.0f) {
                        int32_t newIdx = add_point(fx, fy);
                        if (newIdx != -1) {
                            add_stick(lastPointIdx, newIdx, dist);
                            g_points[newIdx].pinned = 1;
                            lp->pinned = 0;
                            lastPointIdx = newIdx;
                        }
                    } else {
                        lp->x = fx;
                        lp->y = fy;
                    }
                }
            }
        } else if (isDrawing) {
            isDrawing = 0;
            if (lastPointIdx != -1) {
                g_points[lastPointIdx].pinned = 0;
                lastPointIdx = -1;
            }
        }

        update_points();
        for (int32_t iter = 0; iter < 4; iter++) {
            update_sticks();
            constrain_points();
        }

        draw_scene();
        kryon_delay(10);
    }

    if (g_useSprite) {
        kryon_deleteSprite();
    }
    return 0;
}
