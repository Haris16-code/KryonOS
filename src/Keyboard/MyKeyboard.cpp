#include "MyKeyboard.h"
#include "../Settings/TouchDriver.h"
#include "../Hal/Boards/Board.h"
#include <esp_task_wdt.h>

TFT_eSPI *MyKeyboard::tftInstance = nullptr;

static constexpr uint16_t KBD_BG      = 0x0821;
static constexpr uint16_t KBD_PANEL   = 0x10A2;
static constexpr uint16_t KBD_KEY     = 0x18E4;
static constexpr uint16_t KBD_KEY_HI  = 0x07FF;
static constexpr uint16_t KBD_BORDER  = 0x2965;
static constexpr uint16_t KBD_MUTED   = 0x94B2;
static constexpr uint16_t KBD_EMERALD = 0x0326;

static const char* kbdRowsLower[3][10] = {
    {"q","w","e","r","t","y","u","i","o","p"},
    {"a","s","d","f","g","h","j","k","l","'"},
    {"z","x","c","v","b","n","m",",",".","/"}
};
static const char* kbdRowsUpper[3][10] = {
    {"Q","W","E","R","T","Y","U","I","O","P"},
    {"A","S","D","F","G","H","J","K","L","\""},
    {"Z","X","C","V","B","N","M",";",":","?"}
};
static const char* kbdRowsSym[3][10] = {
    {"1","2","3","4","5","6","7","8","9","0"},
    {"!","@","#","$","%","^","&","*","(",")"},
    {"-","_","=","+","[","]","{","}","~","\\"}
};

struct KbdMetrics {
    int sw, sh;
    int headerH;
    int boxY, boxH;
    int actY, actH;
    int gridY, rowH;
    int keyFont;
    int textFont;
};

static KbdMetrics computeKbdMetrics(TFT_eSPI* tft) {
    KbdMetrics m;
    m.sw = tft ? tft->width() : 320;
    m.sh = tft ? tft->height() : 240;
    bool compact = (m.sh < 180);
    m.headerH = compact ? 16 : 22;
    m.boxY    = m.headerH + 1;
    m.boxH    = compact ? 22 : 28;
    m.actY    = m.boxY + m.boxH + 4;
    m.actH    = compact ? 20 : 26;
    m.gridY   = m.actY + m.actH + 4;
    m.rowH    = max(16, (m.sh - m.gridY - 3) / 4);
    m.keyFont  = (m.sw < 260 || compact) ? 1 : 2;
    m.textFont = (m.sw < 260 || compact) ? 1 : 2;
    return m;
}

static void insertAtCursor(String& text, int& cursorPos, int maxLen, char c) {
    if (maxLen > 0 && (int)text.length() >= maxLen) return;
    if (cursorPos < 0) cursorPos = 0;
    if (cursorPos > (int)text.length()) cursorPos = (int)text.length();
    if (cursorPos == (int)text.length()) {
        text += c;
    } else {
        text = text.substring(0, cursorPos) + String(c) + text.substring(cursorPos);
    }
    cursorPos++;
}

static void deleteAtCursor(String& text, int& cursorPos) {
    if (cursorPos <= 0 || text.length() == 0) return;
    if (cursorPos > (int)text.length()) cursorPos = (int)text.length();
    text.remove(cursorPos - 1, 1);
    cursorPos--;
}

template <typename Gfx>
static void renderKeyboardCanvas(Gfx* g, TFT_eSPI* measurer, const KbdMetrics& m,
                                 const String& currentText, const String& promptMsg,
                                 int maxLen, int cursorPos, int& viewStart,
                                 bool caps, bool symMode,
                                 int hiRow, int hiCol, int hiAct) {
    g->fillScreen(KBD_BG);

    // 1. Header: Prompt (left) + Length Counter (right)
    g->setTextDatum(ML_DATUM);
    g->setTextColor(TFT_CYAN, KBD_BG);
    int maxPromptChars = max(8, (m.sw - 72) / 6);
    String pShow = promptMsg;
    if ((int)pShow.length() > maxPromptChars) pShow = pShow.substring(0, maxPromptChars - 2) + "..";
    g->drawString(pShow, 6, m.headerH / 2, (m.sh < 180) ? 1 : 2);

    if (maxLen > 0) {
        g->setTextDatum(MR_DATUM);
        g->setTextColor(((int)currentText.length() >= maxLen) ? TFT_ORANGE : KBD_MUTED, KBD_BG);
        g->drawString(String(currentText.length()) + "/" + String(maxLen), m.sw - 6, m.headerH / 2, 1);
    }

    // 2. Input Box with Horizontal Cursor Auto-Scroll
    int boxX = 6, boxW = m.sw - 12;
    g->fillRoundRect(boxX, m.boxY, boxW, m.boxH, 5, KBD_PANEL);
    g->drawRoundRect(boxX, m.boxY, boxW, m.boxH, 5, TFT_CYAN);

    int padL = 10, padR = 10;
    int innerW = boxW - padL - padR;
    int len = (int)currentText.length();
    int cPos = constrain(cursorPos, 0, len);
    if (viewStart > cPos) viewStart = cPos;
    if (viewStart < 0) viewStart = 0;

    while (viewStart < cPos &&
           measurer->textWidth(currentText.substring(viewStart, cPos), m.textFont) > innerW - 4) {
        viewStart++;
    }

    int viewEnd = viewStart;
    while (viewEnd < len &&
           measurer->textWidth(currentText.substring(viewStart, viewEnd + 1), m.textFont) <= innerW) {
        viewEnd++;
    }

    String vis = currentText.substring(viewStart, viewEnd);
    int textX = boxX + padL;
    int textMidY = m.boxY + m.boxH / 2;
    g->setTextDatum(ML_DATUM);
    g->setTextColor(TFT_WHITE, KBD_PANEL);
    if (vis.length() > 0) {
        g->drawString(vis, textX, textMidY, m.textFont);
    }

    // Cursor bar at cursorPos
    int curOffset = measurer->textWidth(currentText.substring(viewStart, cPos), m.textFont);
    int curX = min(boxX + boxW - padR + 1, textX + curOffset);
    g->fillRect(curX, m.boxY + 4, 2, m.boxH - 8, TFT_CYAN);

    // Subtle overflow indicators
    if (viewStart > 0) {
        g->setTextDatum(ML_DATUM);
        g->setTextColor(TFT_YELLOW, KBD_PANEL);
        g->drawString("<", boxX + 2, textMidY, 1);
    }
    if (viewEnd < len) {
        g->setTextDatum(MR_DATUM);
        g->setTextColor(TFT_YELLOW, KBD_PANEL);
        g->drawString(">", boxX + boxW - 2, textMidY, 1);
    }

    // 3. Action Bar: OK | CAPS | CLR | DEL | ESC
    int actW = (m.sw - 12 - 16) / 5;
    const char* actLabels[5] = { "OK", caps ? "abc" : "ABC", "CLR", "DEL", "ESC" };
    uint16_t actBg[5] = { KBD_EMERALD, caps ? 0x1B3F : KBD_KEY, 0x8260, 0x8800, 0x9000 };
    uint16_t actBd[5] = { TFT_GREEN,   caps ? TFT_CYAN : KBD_BORDER, TFT_ORANGE, TFT_RED, TFT_RED };
    g->setTextDatum(MC_DATUM);
    for (int i = 0; i < 5; i++) {
        int ax = 6 + i * (actW + 4);
        uint16_t bg = (hiAct == i) ? KBD_KEY_HI : actBg[i];
        uint16_t fg = (hiAct == i) ? TFT_BLACK : TFT_WHITE;
        g->fillRoundRect(ax, m.actY, actW, m.actH, 4, bg);
        g->drawRoundRect(ax, m.actY, actW, m.actH, 4, actBd[i]);
        g->setTextColor(fg, bg);
        g->drawString(actLabels[i], ax + actW / 2, m.actY + m.actH / 2, m.keyFont);
    }

    // 4. 3x10 QWERTY / Symbol Grid
    int keyW = (m.sw - 6) / 10;
    int startX = (m.sw - keyW * 10) / 2;
    for (int r = 0; r < 3; r++) {
        int py = m.gridY + r * m.rowH;
        for (int c = 0; c < 10; c++) {
            int px = startX + c * keyW;
            bool hi = (hiRow == r && hiCol == c);
            uint16_t bg = hi ? KBD_KEY_HI : KBD_KEY;
            uint16_t fg = hi ? TFT_BLACK : TFT_WHITE;
            g->fillRoundRect(px + 1, py + 1, keyW - 2, m.rowH - 2, 4, bg);
            g->drawRoundRect(px + 1, py + 1, keyW - 2, m.rowH - 2, 4, hi ? TFT_WHITE : KBD_BORDER);
            const char* ch = symMode ? kbdRowsSym[r][c] : (caps ? kbdRowsUpper[r][c] : kbdRowsLower[r][c]);
            g->setTextColor(fg, bg);
            g->drawString(ch, px + keyW / 2, py + m.rowH / 2, m.keyFont);
        }
    }

    // 5. Bottom Utility Row: [123/abc] [<] [SPACE] [>] [GO]
    int r3Y = m.gridY + 3 * m.rowH;
    int symW = max(34, m.sw / 6);
    int arrW = max(26, m.sw / 9);
    int goW  = max(38, m.sw / 6);
    int spW  = m.sw - 12 - symW - arrW * 2 - goW - 16;

    int x0 = 6;
    int x1 = x0 + symW + 4;
    int x2 = x1 + arrW + 4;
    int x3 = x2 + spW + 4;
    int x4 = x3 + arrW + 4;

    struct UtilBtn { int x, w; const char* lbl; uint16_t bg, bd; int id; };
    UtilBtn ubtns[5] = {
        { x0, symW, symMode ? "abc" : "123", symMode ? 0x1B3F : KBD_PANEL, symMode ? TFT_CYAN : KBD_BORDER, 10 },
        { x1, arrW, "<", KBD_PANEL, KBD_BORDER, 11 },
        { x2, spW,  "SPACE", KBD_KEY, KBD_BORDER, 12 },
        { x3, arrW, ">", KBD_PANEL, KBD_BORDER, 13 },
        { x4, goW,  "GO", KBD_EMERALD, TFT_GREEN, 14 }
    };
    for (int i = 0; i < 5; i++) {
        bool hi = (hiAct == ubtns[i].id);
        uint16_t bg = hi ? KBD_KEY_HI : ubtns[i].bg;
        uint16_t fg = hi ? TFT_BLACK : TFT_WHITE;
        g->fillRoundRect(ubtns[i].x, r3Y + 1, ubtns[i].w, m.rowH - 2, 4, bg);
        g->drawRoundRect(ubtns[i].x, r3Y + 1, ubtns[i].w, m.rowH - 2, 4, ubtns[i].bd);
        g->setTextColor(fg, bg);
        g->drawString(ubtns[i].lbl, ubtns[i].x + ubtns[i].w / 2, r3Y + m.rowH / 2, m.keyFont);
    }
}

void MyKeyboard::init(TFT_eSPI *tft) {
    tftInstance = tft;
}

String MyKeyboard::getString(String initialText, String promptMsg, int maxLen) {
    if (!tftInstance) return "";

    setKeyboardBacklight(true);
    KbdMetrics m = computeKbdMetrics(tftInstance);

    TFT_eSprite* spr = new TFT_eSprite(tftInstance);
    bool useSpr = false;
    if (spr) {
        spr->setColorDepth(16);
        if (spr->createSprite(m.sw, m.sh)) {
            useSpr = true;
        } else {
            delete spr;
            spr = nullptr;
        }
    }

    String currentText = initialText;
    if (maxLen > 0 && (int)currentText.length() > maxLen) {
        currentText = currentText.substring(0, maxLen);
    }
    int cursorPos = (int)currentText.length();
    int viewStart = 0;
    bool caps = false;
    bool symMode = false;
    bool done = false;
    bool cancelled = false;

    auto redraw = [&](int hiRow, int hiCol, int hiAct) {
        if (useSpr && spr) {
            renderKeyboardCanvas(spr, tftInstance, m, currentText, promptMsg, maxLen,
                                 cursorPos, viewStart, caps, symMode, hiRow, hiCol, hiAct);
            tftInstance->resetViewport();
            tftInstance->setSwapBytes(false);
            spr->pushSprite(0, 0);
        } else {
            renderKeyboardCanvas(tftInstance, tftInstance, m, currentText, promptMsg, maxLen,
                                 cursorPos, viewStart, caps, symMode, hiRow, hiCol, hiAct);
        }
    };

    redraw(-1, -1, -1);

    while (!done) {
        esp_task_wdt_reset();
        if (isBackButtonPressed()) {
            cancelled = true;
            break;
        }

        if (hasKeyboard()) {
            BoardKey bk = getKeyInput();
            if (bk != BOARD_KEY_NONE) {
                setKeyboardBacklight(true);
                if (bk == BOARD_KEY_ENTER) {
                    done = true;
                } else if (bk == BOARD_KEY_ESC) {
                    cancelled = true;
                    done = true;
                } else if (bk == BOARD_KEY_DEL || bk == BOARD_KEY_BACK) {
                    deleteAtCursor(currentText, cursorPos);
                    redraw(-1, -1, -1);
                } else if (bk == BOARD_KEY_LEFT) {
                    if (cursorPos > 0) cursorPos--;
                    redraw(-1, -1, -1);
                } else if (bk == BOARD_KEY_RIGHT) {
                    if (cursorPos < (int)currentText.length()) cursorPos++;
                    redraw(-1, -1, -1);
                } else if (bk == BOARD_KEY_SPACE) {
                    insertAtCursor(currentText, cursorPos, maxLen, ' ');
                    redraw(-1, -1, -1);
                } else {
                    char c = keyToChar(bk);
                    if (c != '\0') {
                        insertAtCursor(currentText, cursorPos, maxLen, c);
                        redraw(-1, -1, -1);
                    }
                }
                delay(90);
            }
        }

        uint16_t x = 0, y = 0;
        if (TouchDriver::getTouch(&x, &y)) {
            int hiRow = -1, hiCol = -1, hiAct = -1;
            bool isDel = false;
            bool inTextBox = ((int)y >= m.boxY && (int)y <= m.boxY + m.boxH);

            auto placeCursorByTouchX = [&](int tx) {
                int relX = tx - 16; // boxX(6) + padL(10)
                if (relX <= 0) {
                    cursorPos = viewStart;
                    return;
                }
                int len = (int)currentText.length();
                int best = len;
                for (int idx = viewStart; idx <= len; idx++) {
                    int w = tftInstance->textWidth(currentText.substring(viewStart, idx), m.textFont);
                    if (w >= relX) {
                        if (idx > viewStart) {
                            int prevW = tftInstance->textWidth(currentText.substring(viewStart, idx - 1), m.textFont);
                            best = ((relX - prevW) < (w - relX)) ? (idx - 1) : idx;
                        } else {
                            best = idx;
                        }
                        break;
                    }
                }
                cursorPos = constrain(best, 0, len);
            };

            // Direct Touch Cursor Control inside Text Box (tap or drag to position cursor)
            if (inTextBox) {
                placeCursorByTouchX((int)x);
            } else if ((int)y >= m.actY && (int)y <= m.actY + m.actH) {
                int actW = (m.sw - 12 - 16) / 5;
                int idx = constrain(((int)x - 6) / (actW + 4), 0, 4);
                hiAct = idx;
                if (idx == 0)      done = true; // OK
                else if (idx == 1) caps = !caps;
                else if (idx == 2) { currentText = ""; cursorPos = 0; viewStart = 0; } // CLR
                else if (idx == 3) { deleteAtCursor(currentText, cursorPos); isDel = true; } // DEL
                else if (idx == 4) { cancelled = true; done = true; } // ESC
            } else if ((int)y >= m.gridY && (int)y < m.gridY + 3 * m.rowH) {
                int r = ((int)y - m.gridY) / m.rowH;
                int keyW = (m.sw - 6) / 10;
                int startX = (m.sw - keyW * 10) / 2;
                int c = constrain(((int)x - startX) / keyW, 0, 9);
                hiRow = r; hiCol = c;
                const char* ch = symMode ? kbdRowsSym[r][c] : (caps ? kbdRowsUpper[r][c] : kbdRowsLower[r][c]);
                insertAtCursor(currentText, cursorPos, maxLen, ch[0]);
            } else if ((int)y >= m.gridY + 3 * m.rowH) {
                int symW = max(34, m.sw / 6);
                int arrW = max(26, m.sw / 9);
                int goW  = max(38, m.sw / 6);
                int spW  = m.sw - 12 - symW - arrW * 2 - goW - 16;
                int x1 = 6 + symW + 4;
                int x2 = x1 + arrW + 4;
                int x3 = x2 + spW + 4;
                int x4 = x3 + arrW + 4;

                if ((int)x < x1)      { symMode = !symMode; hiAct = 10; }
                else if ((int)x < x2) { if (cursorPos > 0) cursorPos--; hiAct = 11; }
                else if ((int)x < x3) { insertAtCursor(currentText, cursorPos, maxLen, ' '); hiAct = 12; }
                else if ((int)x < x4) { if (cursorPos < (int)currentText.length()) cursorPos++; hiAct = 13; }
                else                  { done = true; hiAct = 14; }
            }

            if (!done) redraw(hiRow, hiCol, hiAct);

            unsigned long touchStart = millis();
            uint16_t rx = 0, ry = 0;
            while (TouchDriver::getTouch(&rx, &ry)) {
                esp_task_wdt_reset();
                if (inTextBox) {
                    int prevCursor = cursorPos;
                    placeCursorByTouchX((int)rx);
                    if (cursorPos != prevCursor) {
                        redraw(-1, -1, -1);
                    }
                    delay(20);
                } else if (isDel && (millis() - touchStart > 400)) {
                    deleteAtCursor(currentText, cursorPos);
                    redraw(-1, -1, 3);
                    delay(80);
                } else {
                    delay(10);
                }
            }
            if (!done) redraw(-1, -1, -1);
            delay(30);
        }
        delay(10);
    }

    TouchDriver::waitForRelease();
    delay(60);

    if (spr) {
        spr->deleteSprite();
        delete spr;
    }

    return cancelled ? initialText : currentText;
}
