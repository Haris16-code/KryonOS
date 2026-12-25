// Royal Battle Chess for KryonOS v3.0.0 (API Level 3)
// Crisp 16x16 Staunton 2D Sprites + Clean Non-Intersecting 3D Models | Full Touch Control (No Softbar)
// Default: 2D Classic | Switchable: 3D Battle | Modes: 1 vs COM (Hint) & 2 Player (No Hint, Toggleable Move Guide)
// Pure ES5.1 (Duktape compatible) | 240x320 CYD, 320x240 T-Deck Plus, 240x135 Cardputer

var SW = System.screenWidth();
var SH = System.screenHeight();
var IS_LANDSCAPE = (SW > SH);
var IS_TINY = (SH < 180);

// Sliced Double Buffer Setup
var SLICE_H = IS_TINY ? 27 : (IS_LANDSCAPE ? 30 : 32);
var SLICES = Math.ceil(SH / SLICE_H);
var USE_SPRITE = System.createSprite(SW, SLICE_H);

var HAS_KBD = (typeof Keyboard !== "undefined");
var HAS_TB = (typeof Trackball !== "undefined");
var HAS_SPK = (typeof Speaker !== "undefined");
var HAS_K3D = (typeof Kryon3D !== "undefined");
var k3dActive = false;
var dirty2D = true;

function enter2DMode() {
    if (k3dActive && HAS_K3D) {
        Kryon3D.end();
        k3dActive = false;
    }
    if (!USE_SPRITE) {
        USE_SPRITE = System.createSprite(SW, SLICE_H);
    }
    dirty2D = true;
}

function enter3DMode() {
    if (USE_SPRITE) {
        System.deleteSprite();
        USE_SPRITE = false;
    }
    if (HAS_K3D && !k3dActive) {
        k3dActive = Kryon3D.begin(SW, SH, 16);
        if (k3dActive) {
            Kryon3D.setViewport(0, TOP_H, SW, SH - TOP_H);
            Kryon3D.setLight(0.40, 0.76, 0.50, 0.35, 0.65);
        }
    }
    if (!k3dActive && !USE_SPRITE) {
        USE_SPRITE = System.createSprite(SW, SLICE_H);
    }
}

function toggleViewMode() {
    if (slideAnim || combatAnim) return;
    is2DMode = !is2DMode;
    if (is2DMode) enter2DMode();
    else enter3DMode();
}

// --- RGB565 Palette ---
var C_BG = System.color(18, 16, 14);
var C_BAR = System.color(30, 26, 22);
var C_BAR_TOP = System.color(34, 29, 24);
var C_BORDER = System.color(86, 72, 54);
var C_GOLD = System.color(212, 168, 67);
var C_GOLD_LT = System.color(245, 212, 120);
var C_CYAN = System.color(77, 208, 225);
var C_RED = System.color(230, 70, 58);
var C_ORANGE = System.color(240, 120, 40);
var C_GREEN = System.color(120, 200, 90);
var C_WHITE = System.color(246, 240, 228);
var C_GRAY = System.color(165, 154, 136);
var C_CARD = System.color(42, 37, 31);
var C_CARD_SEL = System.color(198, 150, 52);

// Board & Highlight Colors
var C_SQ_LIGHT = System.color(236, 225, 198);
var C_SQ_DARK = System.color(104, 136, 76);
var C_SQ_LASTL = System.color(243, 236, 138);
var C_SQ_LASTD = System.color(165, 186, 71);
var C_SQ_SEL = System.color(120, 224, 198);
var C_SQ_CHK = System.color(225, 58, 48);
var C_WOOD_TOP = System.color(82, 56, 36);
var C_WOOD_SD = System.color(52, 34, 22);

// 2D Sprite Colors
var C_2D_W_EDGE = System.color(28, 24, 20);
var C_2D_W_FILL = System.color(252, 247, 236);
var C_2D_W_DET = System.color(190, 178, 156);
var C_2D_B_EDGE = System.color(10, 10, 14);
var C_2D_B_FILL = System.color(42, 44, 52);
var C_2D_B_DET = System.color(185, 192, 205);

// 5-Step 3D Directional Shading Palettes
var P_COL_W = [
    System.color(255, 250, 240),
    System.color(240, 230, 212),
    System.color(214, 202, 182),
    System.color(180, 168, 148),
    System.color(136, 124, 106)
];
var P_COL_B = [
    System.color(122, 128, 142),
    System.color(92, 96, 110),
    System.color(66, 70, 82),
    System.color(44, 46, 56),
    System.color(24, 26, 34)
];
var P_COL_GOLD = [
    System.color(255, 230, 130),
    System.color(235, 192, 82),
    System.color(202, 155, 52),
    System.color(164, 120, 36),
    System.color(122, 86, 24)
];

var FILES = ["a", "b", "c", "d", "e", "f", "g", "h"];
var TYPE_CHAR = ["", "P", "N", "B", "R", "Q", "K"];
var PIECE_VALS = [0, 100, 320, 330, 500, 900, 20000];
var BATTLE_TITLES = ["", "Vanguard Strike!", "Sky Pounce!", "Cyclone Slash!", "Siege Ram!", "Royal Meteor!", "Sovereign Cleave!"];

// --- Audio ---
var soundEnabled = true;
function playSfx(kind) {
    if (!soundEnabled || !HAS_SPK) return;
    try {
        if (kind === "move") {
            Speaker.playTone(220, 40, 55);
        } else if (kind === "charge") {
            Speaker.playTone(300, 65, 65);
        } else if (kind === "fight") {
            Speaker.playMelody([{ f: 740, d: 45 }, { f: 240, d: 65 }, { f: 110, d: 85 }]);
        } else if (kind === "hint") {
            Speaker.playMelody([{ f: 523, d: 60 }, { f: 659, d: 85 }]);
        } else if (kind === "check") {
            Speaker.playMelody([{ f: 480, d: 65 }, { f: 330, d: 95 }]);
        } else if (kind === "gameover") {
            Speaker.playMelody([{ f: 330, d: 90 }, { f: 262, d: 120 }, { f: 196, d: 160 }]);
        } else if (kind === "click") {
            Speaker.playBeep("click");
        }
    } catch (e) { }
}

// ============================================================================
// FASTMATH 3D CALIBRATION & MATRIX HELPERS
// ============================================================================
var S_z = FastMath.mat4Identity();
S_z[10] = -1;

var FM = { zNearSign: 1, rxSign: 1, rySign: 1, rzSign: 1, colMul: true, frontCrossSign: -1 };

function calibrateFastMath() {
    var id = FastMath.mat4Identity();
    var pZ = FastMath.transformVertices(
        [{ x: 1, y: 0, z: 1 }, { x: 1, y: 0, z: -1 }], id, 240, 240, 200, 5.0
    );
    FM.zNearSign = (pZ[0].px >= pZ[1].px) ? 1 : -1;

    var pRx = FastMath.transformVertices([{ x: 0, y: 1, z: 0 }], FastMath.mat4Rotate(0.5, 0, 0), 240, 240, 200, 5.0);
    FM.rxSign = (pRx[0].z > 0) ? 1 : -1;
    var pRy = FastMath.transformVertices([{ x: 0, y: 0, z: 1 }], FastMath.mat4Rotate(0, 0.5, 0), 240, 240, 200, 5.0);
    FM.rySign = (pRy[0].x > 0) ? 1 : -1;
    var pRz = FastMath.transformVertices([{ x: 1, y: 0, z: 0 }], FastMath.mat4Rotate(0, 0, 0.5), 240, 240, 200, 5.0);
    FM.rzSign = (pRz[0].y > 0) ? 1 : -1;

    var rx90 = FastMath.mat4Rotate(FM.rxSign * FastMath.HALF_PI, 0, 0);
    var ry90 = FastMath.mat4Rotate(0, FM.rySign * FastMath.HALF_PI, 0);
    var pMul = FastMath.transformVertices([{ x: 1, y: 0, z: 0 }], FastMath.mat4Multiply(rx90, ry90), 240, 240, 200, 5.0);
    FM.colMul = (Math.abs(pMul[0].y) > 0.5);

    var projBase = (FM.zNearSign === -1) ? S_z : id;
    var pQ = FastMath.transformVertices(
        [{ x: -0.5, y: -0.5, z: 1.5 }, { x: 0.5, y: -0.5, z: 1.5 }, { x: 0.5, y: 0.5, z: 1.5 }],
        projBase, 240, 240, 200, 5.0
    );
    var cross = (pQ[1].px - pQ[0].px) * (pQ[2].py - pQ[0].py) - (pQ[1].py - pQ[0].py) * (pQ[2].px - pQ[0].px);
    FM.frontCrossSign = (cross >= 0) ? 1 : -1;
}
calibrateFastMath();

function matMul(a, b) {
    return FM.colMul ? FastMath.mat4Multiply(a, b) : FastMath.mat4Multiply(b, a);
}

function matRotAxis(axis, angle) {
    if (axis === "x") return FastMath.mat4Rotate(angle * FM.rxSign, 0, 0);
    if (axis === "y") return FastMath.mat4Rotate(0, angle * FM.rySign, 0);
    return FastMath.mat4Rotate(0, 0, angle * FM.rzSign);
}

// Full-Screen Stage Viewport (NO bottom softbar)
var TOP_H = IS_TINY ? 20 : 24;
var PILL_H = IS_TINY ? 16 : 20;
var VP = {
    x: 0, y: TOP_H, w: SW, h: SH - TOP_H,
    cx: Math.floor(SW / 2),
    cy: TOP_H + Math.floor((SH - TOP_H) / 2) - (IS_TINY ? 2 : 6),
    scale: Math.floor(Math.min(SW, SH - TOP_H) * 0.94)
};

// ============================================================================
// COMPACT CHESS ENGINE (Int8Array(64) + Packed 32-bit Moves)
// ============================================================================
var FL_CAP = 1, FL_EP = 2, FL_DBL = 4, FL_CK = 8, FL_CQ = 16;

var board = new Int8Array(64);
var turn = 1;
var castling = 15;
var epSquare = -1;
var halfMoveClock = 0;
var fullMoveNumber = 1;

var undoStack = [];
for (var ui = 0; ui < 10; ui++) {
    undoStack.push({ cap: 0, castling: 0, ep: -1, hmc: 0, fmn: 1 });
}

var PST = [
    null,
    [0, 0, 0, 0, 0, 0, 0, 0, 50, 50, 50, 50, 50, 50, 50, 50, 10, 10, 20, 30, 30, 20, 10, 10, 5, 5, 10, 25, 25, 10, 5, 5, 0, 0, 0, 20, 20, 0, 0, 0, 5, -5, -10, 0, 0, -10, -5, 5, 5, 10, 10, -20, -20, 10, 10, 5, 0, 0, 0, 0, 0, 0, 0, 0],
    [-50, -40, -30, -30, -30, -30, -40, -50, -40, -20, 0, 0, 0, 0, -20, -40, -30, 0, 10, 15, 15, 10, 0, -30, -30, 5, 15, 20, 20, 15, 5, -30, -30, 0, 15, 20, 20, 15, 0, -30, -30, 5, 10, 15, 15, 10, 5, -30, -40, -20, 0, 5, 5, 0, -20, -40, -50, -40, -30, -30, -30, -30, -40, -50],
    [-20, -10, -10, -10, -10, -10, -10, -20, -10, 0, 0, 0, 0, 0, 0, -10, -10, 0, 5, 10, 10, 5, 0, -10, -10, 5, 5, 10, 10, 5, 5, -10, -10, 0, 10, 10, 10, 10, 0, -10, -10, 10, 10, 10, 10, 10, 10, -10, -10, 5, 0, 0, 0, 0, 5, -10, -20, -10, -10, -10, -10, -10, -10, -20],
    [0, 0, 0, 0, 0, 0, 0, 0, 5, 10, 10, 10, 10, 10, 10, 5, -5, 0, 0, 0, 0, 0, 0, -5, -5, 0, 0, 0, 0, 0, 0, -5, -5, 0, 0, 0, 0, 0, 0, -5, -5, 0, 0, 0, 0, 0, 0, -5, -5, 0, 0, 0, 0, 0, 0, -5, 0, 0, 0, 5, 5, 0, 0, 0],
    [-20, -10, -10, -5, -5, -10, -10, -20, -10, 0, 0, 0, 0, 0, 0, -10, -10, 0, 5, 5, 5, 5, 0, -10, -5, 0, 5, 5, 5, 5, 0, -5, 0, 0, 5, 5, 5, 5, 0, -5, -10, 5, 5, 5, 5, 5, 0, -10, -10, 0, 5, 0, 0, 0, 0, -10, -20, -10, -10, -5, -5, -10, -10, -20],
    [-30, -40, -40, -50, -50, -40, -40, -30, -30, -40, -40, -50, -50, -40, -40, -30, -30, -40, -40, -50, -50, -40, -40, -30, -30, -40, -40, -50, -50, -40, -40, -30, -20, -30, -30, -40, -40, -30, -30, -20, -10, -20, -20, -20, -20, -20, -20, -10, 20, 20, 0, 0, 0, 0, 20, 20, 20, 30, 10, 0, 0, 10, 30, 20]
];

function mvFrom(m) { return m & 63; }
function mvTo(m) { return (m >> 6) & 63; }
function mvPromo(m) { return (m >> 12) & 7; }
function mvFlags(m) { return (m >> 15) & 31; }
function packMove(from, to, promo, flags) {
    return from | (to << 6) | ((promo || 0) << 12) | ((flags || 0) << 15);
}

function resetBoardState() {
    var back = [4, 2, 3, 5, 6, 3, 2, 4];
    for (var i = 0; i < 64; i++) board[i] = 0;
    for (var c = 0; c < 8; c++) {
        board[c] = -back[c];
        board[8 + c] = -1;
        board[48 + c] = 1;
        board[56 + c] = back[c];
    }
    turn = 1;
    castling = 15;
    epSquare = -1;
    halfMoveClock = 0;
    fullMoveNumber = 1;
}

function findKingSq(col) {
    var target = col * 6;
    for (var i = 0; i < 64; i++) if (board[i] === target) return i;
    return -1;
}

var KN_DR = [-2, -2, -1, -1, 1, 1, 2, 2];
var KN_DC = [-1, 1, -2, 2, -2, 2, -1, 1];
var OR_DR = [-1, 1, 0, 0];
var OR_DC = [0, 0, -1, 1];
var DG_DR = [-1, -1, 1, 1];
var DG_DC = [-1, 1, -1, 1];

function isSqAttacked(sq, byCol) {
    var r = sq >> 3, c = sq & 7;
    var pr = r + byCol;
    if (pr >= 0 && pr < 8) {
        if (c > 0 && board[(pr << 3) | (c - 1)] === byCol) return true;
        if (c < 7 && board[(pr << 3) | (c + 1)] === byCol) return true;
    }
    var kn = byCol * 2, i, nr, nc, p;
    for (i = 0; i < 8; i++) {
        nr = r + KN_DR[i]; nc = c + KN_DC[i];
        if (nr >= 0 && nr < 8 && nc >= 0 && nc < 8 && board[(nr << 3) | nc] === kn) return true;
    }
    var kg = byCol * 6;
    for (var dr = -1; dr <= 1; dr++) {
        nr = r + dr;
        if (nr < 0 || nr >= 8) continue;
        for (var dc = -1; dc <= 1; dc++) {
            if (dr === 0 && dc === 0) continue;
            nc = c + dc;
            if (nc >= 0 && nc < 8 && board[(nr << 3) | nc] === kg) return true;
        }
    }
    var rk = byCol * 4, qn = byCol * 5, bs = byCol * 3;
    for (i = 0; i < 4; i++) {
        nr = r + OR_DR[i]; nc = c + OR_DC[i];
        while (nr >= 0 && nr < 8 && nc >= 0 && nc < 8) {
            p = board[(nr << 3) | nc];
            if (p !== 0) { if (p === rk || p === qn) return true; break; }
            nr += OR_DR[i]; nc += OR_DC[i];
        }
        nr = r + DG_DR[i]; nc = c + DG_DC[i];
        while (nr >= 0 && nr < 8 && nc >= 0 && nc < 8) {
            p = board[(nr << 3) | nc];
            if (p !== 0) { if (p === bs || p === qn) return true; break; }
            nr += DG_DR[i]; nc += DG_DC[i];
        }
    }
    return false;
}

function isColorInCheck(col) {
    var k = findKingSq(col);
    return k !== -1 && isSqAttacked(k, -col);
}

function makeMoveFast(m, ply) {
    var u = undoStack[ply];
    u.castling = castling;
    u.ep = epSquare;
    u.hmc = halfMoveClock;
    u.fmn = fullMoveNumber;

    var from = mvFrom(m), to = mvTo(m), promo = mvPromo(m), flags = mvFlags(m);
    var p = board[from];
    var col = (p > 0) ? 1 : -1;
    var type = (p > 0) ? p : -p;

    u.cap = board[to];
    if (flags & FL_EP) {
        var epCapSq = (from & 56) | (to & 7);
        u.cap = board[epCapSq];
        board[epCapSq] = 0;
    }

    board[to] = promo ? (col * promo) : p;
    board[from] = 0;

    if (flags & FL_CK) {
        var rbK = from & 56;
        board[rbK | 5] = board[rbK | 7];
        board[rbK | 7] = 0;
    } else if (flags & FL_CQ) {
        var rbQ = from & 56;
        board[rbQ | 3] = board[rbQ];
        board[rbQ] = 0;
    }

    if (type === 6) {
        castling &= (col === 1) ? ~3 : ~12;
    } else if (type === 4) {
        if (from === 56) castling &= ~2;
        else if (from === 63) castling &= ~1;
        else if (from === 0) castling &= ~8;
        else if (from === 7) castling &= ~4;
    }
    if (to === 56) castling &= ~2;
    else if (to === 63) castling &= ~1;
    else if (to === 0) castling &= ~8;
    else if (to === 7) castling &= ~4;

    epSquare = (flags & FL_DBL) ? ((from + to) >> 1) : -1;
    if (type === 1 || (flags & FL_CAP)) halfMoveClock = 0; else halfMoveClock++;
    if (col === -1) fullMoveNumber++;
    turn = -turn;
}

function unmakeMoveFast(m, ply) {
    var u = undoStack[ply];
    turn = -turn;
    castling = u.castling;
    epSquare = u.ep;
    halfMoveClock = u.hmc;
    fullMoveNumber = u.fmn;

    var from = mvFrom(m), to = mvTo(m), promo = mvPromo(m), flags = mvFlags(m);
    var p = board[to];
    var col = (p > 0) ? 1 : -1;

    board[from] = promo ? col : p;
    if (flags & FL_EP) {
        board[to] = 0;
        board[(from & 56) | (to & 7)] = u.cap;
    } else {
        board[to] = u.cap;
    }

    if (flags & FL_CK) {
        var rbK = from & 56;
        board[rbK | 7] = board[rbK | 5];
        board[rbK | 5] = 0;
    } else if (flags & FL_CQ) {
        var rbQ = from & 56;
        board[rbQ] = board[rbQ | 3];
        board[rbQ | 3] = 0;
    }
}

function genPseudoMoves(col, outArr) {
    outArr.length = 0;
    var i, r, c, sq, p, type, nr, nc, tSq, tP;
    for (sq = 0; sq < 64; sq++) {
        p = board[sq];
        if (p === 0 || (p > 0 ? 1 : -1) !== col) continue;
        type = p > 0 ? p : -p;
        r = sq >> 3; c = sq & 7;

        if (type === 1) {
            var dir = (col === 1) ? -1 : 1;
            var startR = (col === 1) ? 6 : 1;
            var promoR = (col === 1) ? 0 : 7;
            nr = r + dir;
            if (nr >= 0 && nr < 8) {
                tSq = (nr << 3) | c;
                if (board[tSq] === 0) {
                    if (nr === promoR) {
                        outArr.push(packMove(sq, tSq, 5, 0), packMove(sq, tSq, 4, 0), packMove(sq, tSq, 3, 0), packMove(sq, tSq, 2, 0));
                    } else {
                        outArr.push(packMove(sq, tSq, 0, 0));
                        if (r === startR) {
                            var dSq = ((r + 2 * dir) << 3) | c;
                            if (board[dSq] === 0) outArr.push(packMove(sq, dSq, 0, FL_DBL));
                        }
                    }
                }
                for (var s = -1; s <= 1; s += 2) {
                    nc = c + s;
                    if (nc < 0 || nc > 7) continue;
                    tSq = (nr << 3) | nc;
                    tP = board[tSq];
                    if (tP !== 0 && (tP > 0 ? 1 : -1) === -col) {
                        if (nr === promoR) {
                            outArr.push(packMove(sq, tSq, 5, FL_CAP), packMove(sq, tSq, 4, FL_CAP), packMove(sq, tSq, 3, FL_CAP), packMove(sq, tSq, 2, FL_CAP));
                        } else {
                            outArr.push(packMove(sq, tSq, 0, FL_CAP));
                        }
                    } else if (tSq === epSquare) {
                        outArr.push(packMove(sq, tSq, 0, FL_CAP | FL_EP));
                    }
                }
            }
        } else if (type === 2) {
            for (i = 0; i < 8; i++) {
                nr = r + KN_DR[i]; nc = c + KN_DC[i];
                if (nr >= 0 && nr < 8 && nc >= 0 && nc < 8) {
                    tSq = (nr << 3) | nc; tP = board[tSq];
                    if (tP === 0) outArr.push(packMove(sq, tSq, 0, 0));
                    else if ((tP > 0 ? 1 : -1) === -col) outArr.push(packMove(sq, tSq, 0, FL_CAP));
                }
            }
        } else if (type === 3 || type === 4 || type === 5) {
            if (type === 4 || type === 5) {
                for (i = 0; i < 4; i++) {
                    nr = r + OR_DR[i]; nc = c + OR_DC[i];
                    while (nr >= 0 && nr < 8 && nc >= 0 && nc < 8) {
                        tSq = (nr << 3) | nc; tP = board[tSq];
                        if (tP === 0) outArr.push(packMove(sq, tSq, 0, 0));
                        else { if ((tP > 0 ? 1 : -1) === -col) outArr.push(packMove(sq, tSq, 0, FL_CAP)); break; }
                        nr += OR_DR[i]; nc += OR_DC[i];
                    }
                }
            }
            if (type === 3 || type === 5) {
                for (i = 0; i < 4; i++) {
                    nr = r + DG_DR[i]; nc = c + DG_DC[i];
                    while (nr >= 0 && nr < 8 && nc >= 0 && nc < 8) {
                        tSq = (nr << 3) | nc; tP = board[tSq];
                        if (tP === 0) outArr.push(packMove(sq, tSq, 0, 0));
                        else { if ((tP > 0 ? 1 : -1) === -col) outArr.push(packMove(sq, tSq, 0, FL_CAP)); break; }
                        nr += DG_DR[i]; nc += DG_DC[i];
                    }
                }
            }
        } else if (type === 6) {
            for (var dr = -1; dr <= 1; dr++) {
                nr = r + dr;
                if (nr < 0 || nr >= 8) continue;
                for (var dc = -1; dc <= 1; dc++) {
                    if (dr === 0 && dc === 0) continue;
                    nc = c + dc;
                    if (nc >= 0 && nc < 8) {
                        tSq = (nr << 3) | nc; tP = board[tSq];
                        if (tP === 0) outArr.push(packMove(sq, tSq, 0, 0));
                        else if ((tP > 0 ? 1 : -1) === -col) outArr.push(packMove(sq, tSq, 0, FL_CAP));
                    }
                }
            }
            var hr = (col === 1) ? 7 : 0;
            var rb = hr << 3;
            if (r === hr && c === 4 && !isSqAttacked(sq, -col)) {
                var kBit = (col === 1) ? 1 : 4;
                var qBit = (col === 1) ? 2 : 8;
                if ((castling & kBit) && board[rb | 5] === 0 && board[rb | 6] === 0 && board[rb | 7] === col * 4 &&
                    !isSqAttacked(rb | 5, -col) && !isSqAttacked(rb | 6, -col)) {
                    outArr.push(packMove(sq, rb | 6, 0, FL_CK));
                }
                if ((castling & qBit) && board[rb | 3] === 0 && board[rb | 2] === 0 && board[rb | 1] === 0 && board[rb] === col * 4 &&
                    !isSqAttacked(rb | 3, -col) && !isSqAttacked(rb | 2, -col)) {
                    outArr.push(packMove(sq, rb | 2, 0, FL_CQ));
                }
            }
        }
    }
}

var plyMoves = [];
for (var pi = 0; pi < 8; pi++) plyMoves.push([]);

function genLegalMoves(col, ply, outArr) {
    var tmp = plyMoves[7];
    genPseudoMoves(col, tmp);
    outArr.length = 0;
    for (var i = 0; i < tmp.length; i++) {
        var m = tmp[i];
        makeMoveFast(m, ply);
        var ok = !isColorInCheck(col);
        unmakeMoveFast(m, ply);
        if (ok) outArr.push(m);
    }
}

function evalBoard() {
    var score = 0;
    for (var sq = 0; sq < 64; sq++) {
        var p = board[sq];
        if (p === 0) continue;
        if (p > 0) {
            score += PIECE_VALS[p] + PST[p][sq];
        } else {
            var tp = -p;
            var flipSq = ((7 - (sq >> 3)) << 3) | (sq & 7);
            score -= PIECE_VALS[tp] + PST[tp][flipSq];
        }
    }
    return score;
}

function scoreMoveOrder(m) {
    var sc = 0;
    if (mvFlags(m) & FL_CAP) {
        var att = board[mvFrom(m)]; if (att < 0) att = -att;
        var vic = board[mvTo(m)]; if (vic < 0) vic = -vic;
        if (mvFlags(m) & FL_EP) vic = 1;
        sc += PIECE_VALS[vic] * 10 - PIECE_VALS[att];
    }
    if (mvPromo(m)) sc += PIECE_VALS[mvPromo(m)];
    return sc;
}

function sortMovesInPlace(arr) {
    for (var i = 1; i < arr.length; i++) {
        var key = arr[i];
        var ks = scoreMoveOrder(key);
        var j = i - 1;
        while (j >= 0 && scoreMoveOrder(arr[j]) < ks) {
            arr[j + 1] = arr[j];
            j--;
        }
        arr[j + 1] = key;
    }
}

function minimax(depth, ply, alpha, beta, maximizing) {
    if (depth === 0) return evalBoard();
    var moves = plyMoves[ply];
    genLegalMoves(turn, ply, moves);
    if (moves.length === 0) {
        return isColorInCheck(turn) ? (maximizing ? (-100000 - depth) : (100000 + depth)) : 0;
    }
    sortMovesInPlace(moves);

    var best = maximizing ? -999999 : 999999;
    for (var i = 0; i < moves.length; i++) {
        makeMoveFast(moves[i], ply);
        var ev = minimax(depth - 1, ply + 1, alpha, beta, !maximizing);
        unmakeMoveFast(moves[i], ply);
        if (maximizing) {
            if (ev > best) best = ev;
            if (ev > alpha) alpha = ev;
            if (beta <= alpha) break;
        } else {
            if (ev < best) best = ev;
            if (ev < beta) beta = ev;
            if (beta <= alpha) break;
        }
    }
    return best;
}

function chooseBestMove(depth, randomTie) {
    var rootMoves = [];
    genLegalMoves(turn, 0, rootMoves);
    if (rootMoves.length === 0) return 0;
    sortMovesInPlace(rootMoves);

    var maximizing = (turn === 1);
    var bestMv = rootMoves[0];
    var bestVal = maximizing ? -999999 : 999999;
    var alpha = -999999, beta = 999999;

    for (var i = 0; i < rootMoves.length; i++) {
        makeMoveFast(rootMoves[i], 0);
        var val = minimax(depth - 1, 1, alpha, beta, !maximizing);
        unmakeMoveFast(rootMoves[i], 0);
        if (randomTie) {
            val += (FastMath.random() - 0.5) * (depth === 1 ? 26 : 4);
        }
        if (maximizing) {
            if (val > bestVal) { bestVal = val; bestMv = rootMoves[i]; }
            if (val > alpha) alpha = val;
        } else {
            if (val < bestVal) { bestVal = val; bestMv = rootMoves[i]; }
            if (val < beta) beta = val;
        }
        if ((i & 3) === 3) System.delay(1);
    }
    return bestMv;
}

function getPosKey() {
    var s = "";
    for (var i = 0; i < 64; i++) s += board[i] + ",";
    return s + turn + "|" + castling + "|" + epSquare;
}

function isInsufficientMat() {
    var cnt = 0, bSq1 = -1, bSq2 = -1, p, tp;
    for (var i = 0; i < 64; i++) {
        p = board[i];
        if (p === 0) continue;
        tp = p > 0 ? p : -p;
        if (tp === 6) continue;
        if (tp === 1 || tp === 4 || tp === 5) return false;
        cnt++;
        if (cnt > 2) return false;
        if (tp === 3) {
            var sqc = ((i >> 3) + (i & 7)) & 1;
            if (bSq1 === -1) bSq1 = sqc; else bSq2 = sqc;
        }
    }
    if (cnt <= 1) return true;
    if (cnt === 2 && bSq1 !== -1 && bSq2 !== -1 && bSq1 === bSq2) return true;
    return false;
}

function formatSAN(m, allLegal) {
    var flags = mvFlags(m);
    if (flags & FL_CK) return "O-O";
    if (flags & FL_CQ) return "O-O-O";
    var from = mvFrom(m), to = mvTo(m), promo = mvPromo(m);
    var p = board[from], type = p > 0 ? p : -p;
    var dest = FILES[to & 7] + (8 - (to >> 3));
    var san = "";
    if (type === 1) {
        if (flags & FL_CAP) san += FILES[from & 7] + "x";
        san += dest;
        if (promo) san += "=" + TYPE_CHAR[promo];
    } else {
        san += TYPE_CHAR[type];
        var sf = false, sr = false, anySame = false;
        for (var i = 0; i < allLegal.length; i++) {
            var o = allLegal[i];
            if (o !== m && board[mvFrom(o)] === p && mvTo(o) === to) {
                anySame = true;
                if ((mvFrom(o) & 7) === (from & 7)) sf = true;
                if ((mvFrom(o) >> 3) === (from >> 3)) sr = true;
            }
        }
        if (anySame) {
            if (!sf) san += FILES[from & 7];
            else if (!sr) san += (8 - (from >> 3));
            else san += FILES[from & 7] + (8 - (from >> 3));
        }
        if (flags & FL_CAP) san += "x";
        san += dest;
    }
    return san;
}

// ============================================================================
// GAME CONTROLLER STATE
// ============================================================================
var is2DMode = true;        // Default: 2D Classic Mode
var gameMode = "com";       // "com" (1P vs COM) | "2p" (2 Player)
var aiDepth = 2;            // 1: Easy, 2: Medium, 3: Hard
var playerColor = 1;        // 1: White, -1: Black
var flipped = false;
var autoRotate2P = true;
var show2PMoves = true;
var battleFXEnabled = true;
var autoSmartCam = true;

var cursorSq = 52;
var selectedSq = -1;
var hintMove = 0;
var hintSAN = "";
var lastMove = 0;
var legalMoves = [];
var gameOver = false;
var gameResultText = "";
var aiThinking = false;
var aiDelayTicks = 0;

var matchHistory = [];
var posCounts = {};

var menuOpen = false;
var menuIdx = 0;
var pendingPromoMoves = null;
var promoIdx = 0;
var camPresetIdx = 0;
var appRunning = true;

var camState = {
    baseTheta: 0,
    theta: 0, targetTheta: 0,
    phi: 0.84, targetPhi: 0.84,
    radius: 11.2, targetRadius: 11.2,
    lookX: 0, targetLookX: 0,
    lookY: 0.35, targetLookY: 0.35,
    lookZ: 0, targetLookZ: 0,
    userOffTheta: 0,
    userOffPhi: 0,
    userOffRadius: 0,
    shakeAmt: 0
};

var slideAnim = null;
var combatAnim = null;
var sparks = [];
var shake2DTicks = 0;

function shouldShowLegalMoves() {
    if (selectedSq === -1) return false;
    if (gameMode === "2p") return show2PMoves;
    return true;
}

function resetMatch(keepMenu) {
    resetBoardState();
    matchHistory = [];
    posCounts = {};
    posCounts[getPosKey()] = 1;
    selectedSq = -1;
    hintMove = 0;
    hintSAN = "";
    lastMove = 0;
    gameOver = false;
    gameResultText = "";
    aiThinking = false;
    aiDelayTicks = 0;
    slideAnim = null;
    combatAnim = null;
    sparks = [];
    pendingPromoMoves = null;
    if (!keepMenu) menuOpen = false;

    flipped = (gameMode === "com") ? (playerColor === -1) : false;
    cursorSq = flipped ? 12 : 52;
    camState.baseTheta = flipped ? FastMath.PI : 0;
    camState.userOffTheta = 0;
    camState.userOffPhi = 0;
    camState.userOffRadius = 0;
    dirty2D = true;

    genLegalMoves(turn, 0, legalMoves);
    if (gameMode === "com" && turn !== playerColor) {
        aiThinking = true;
        aiDelayTicks = 12;
    }
}

function startNewGame() {
    resetMatch(false);
}

function isHumanTurn() {
    if (gameOver || aiThinking || slideAnim || combatAnim) return false;
    if (gameMode === "2p") return true;
    return turn === playerColor;
}

function finishMoveFlow(inChk) {
    if (gameOver) playSfx("gameover");
    else if (inChk) playSfx("check");

    if (gameMode === "2p" && autoRotate2P && !gameOver) {
        flipped = (turn === -1);
        camState.baseTheta = flipped ? FastMath.PI : 0;
        cursorSq = flipped ? 12 : 52;
    }
    if (!gameOver && gameMode === "com" && turn !== playerColor) {
        aiThinking = true;
        aiDelayTicks = 10;
    }
}

function executeGameMove(m) {
    hintMove = 0;
    hintSAN = "";

    var snapBoard = new Int8Array(64);
    for (var i = 0; i < 64; i++) snapBoard[i] = board[i];
    var san = formatSAN(m, legalMoves);

    var from = mvFrom(m), to = mvTo(m), flags = mvFlags(m);
    var attPiece = board[from];
    var defSq = (flags & FL_EP) ? ((from & 56) | (to & 7)) : to;
    var defPiece = board[defSq];

    matchHistory.push({
        boardCopy: snapBoard, turn: turn, castling: castling,
        ep: epSquare, hmc: halfMoveClock, fmn: fullMoveNumber,
        lastMove: lastMove, san: san
    });

    makeMoveFast(m, 0);
    lastMove = m;
    selectedSq = -1;

    var key = getPosKey();
    posCounts[key] = (posCounts[key] || 0) + 1;
    genLegalMoves(turn, 0, legalMoves);
    var inChk = isColorInCheck(turn);

    if (legalMoves.length === 0 && inChk) {
        matchHistory[matchHistory.length - 1].san += "#";
        gameOver = true;
        gameResultText = "Checkmate! " + (turn === 1 ? "Black" : "White") + " wins";
    } else if (legalMoves.length === 0) {
        gameOver = true;
        gameResultText = "Draw: Stalemate";
    } else {
        if (inChk) matchHistory[matchHistory.length - 1].san += "+";
        if (halfMoveClock >= 100) {
            gameOver = true; gameResultText = "Draw: 50-move rule";
        } else if (posCounts[key] >= 3) {
            gameOver = true; gameResultText = "Draw: Repetition";
        } else if (isInsufficientMat()) {
            gameOver = true; gameResultText = "Draw: Material";
        }
    }

    var fx = (from & 7) - 3.5, fz = (from >> 3) - 3.5;
    var tx = (to & 7) - 3.5, tz = (to >> 3) - 3.5;

    if ((flags & FL_CAP) && defPiece !== 0 && !is2DMode && battleFXEnabled) {
        var defX = (defSq & 7) - 3.5, defZ = (defSq >> 3) - 3.5;
        var vx = defX - fx, vz = defZ - fz;
        var dist = FastMath.hypot(vx, vz) || 1;
        var nx = vx / dist, nz = vz / dist;
        var attType = attPiece > 0 ? attPiece : -attPiece;
        var duelDist = (attType === 3) ? 1.15 : (attType === 4 ? 0.95 : 0.72);
        var duelX = defX - nx * duelDist, duelZ = defZ - nz * duelDist;

        var sideAng = FastMath.atan2(nx, -nz);
        var altAng = sideAng + FastMath.PI;
        var d1 = FastMath.atan2(FastMath.sin(sideAng - camState.theta), FastMath.cos(sideAng - camState.theta));
        var d2 = FastMath.atan2(FastMath.sin(altAng - camState.theta), FastMath.cos(altAng - camState.theta));
        var bestTh = camState.theta + (Math.abs(d1) < Math.abs(d2) ? d1 : d2);

        playSfx("charge");
        combatAnim = {
            toSq: to, attPiece: attPiece, defPiece: defPiece, attType: attType,
            fx: fx, fz: fz, duelX: duelX, duelZ: duelZ,
            defX: defX, defZ: defZ, tx: tx, tz: tz, nx: nx, nz: nz,
            camTheta: bestTh, t: 0, clashed: false,
            inChk: inChk
        };
    } else {
        if (flags & FL_CAP) {
            playSfx("fight");
            if (is2DMode) shake2DTicks = 10;
        } else {
            playSfx("move");
        }
        if (!is2DMode) {
            var tp = attPiece > 0 ? attPiece : -attPiece;
            slideAnim = {
                toSq: to, piece: board[to],
                fx: fx, fz: fz, tx: tx, tz: tz,
                arcH: (tp === 2) ? 0.9 : 0.36, t: 0,
                inChk: inChk
            };
        } else {
            finishMoveFlow(inChk);
        }
    }
}

function showHint() {
    if (gameMode !== "com") return;
    if (!isHumanTurn() || menuOpen || pendingPromoMoves) return;
    var best = chooseBestMove(3, false);
    if (best) {
        hintMove = best;
        hintSAN = formatSAN(best, legalMoves);
        cursorSq = mvFrom(best);
        playSfx("hint");
    }
}

function undoGameMove() {
    if (aiThinking || combatAnim || slideAnim || matchHistory.length === 0 || pendingPromoMoves) return;
    hintMove = 0; hintSAN = "";
    var steps = (gameMode === "com" && turn === playerColor && matchHistory.length >= 2) ? 2 : 1;
    for (var s = 0; s < steps; s++) {
        if (matchHistory.length === 0) break;
        var ck = getPosKey();
        posCounts[ck] = Math.max(0, (posCounts[ck] || 1) - 1);
        var snap = matchHistory.pop();
        for (var i = 0; i < 64; i++) board[i] = snap.boardCopy[i];
        turn = snap.turn;
        castling = snap.castling;
        epSquare = snap.ep;
        halfMoveClock = snap.hmc;
        fullMoveNumber = snap.fmn;
        lastMove = snap.lastMove;
    }
    gameOver = false;
    gameResultText = "";
    selectedSq = -1;
    genLegalMoves(turn, 0, legalMoves);
    if (gameMode === "2p" && autoRotate2P) {
        flipped = (turn === -1);
        camState.baseTheta = flipped ? FastMath.PI : 0;
    }
    playSfx("click");
}

function handleSquareSelect(sq) {
    if (!isHumanTurn() || menuOpen || pendingPromoMoves) return;
    var clicked = board[sq];

    if (selectedSq !== -1) {
        if (selectedSq === sq) { selectedSq = -1; return; }
        var matches = [];
        for (var i = 0; i < legalMoves.length; i++) {
            var m = legalMoves[i];
            if (mvFrom(m) === selectedSq && mvTo(m) === sq) matches.push(m);
        }
        if (matches.length > 0) {
            if (mvPromo(matches[0]) !== 0) {
                pendingPromoMoves = matches;
                promoIdx = 0;
            } else {
                executeGameMove(matches[0]);
            }
            return;
        }
    }

    if (clicked !== 0 && (clicked > 0 ? 1 : -1) === turn) {
        selectedSq = sq;
        playSfx("click");
    } else {
        selectedSq = -1;
    }
}

function confirmPromotion(idx) {
    var types = [5, 4, 3, 2];
    var chosen = pendingPromoMoves[0];
    for (var i = 0; i < pendingPromoMoves.length; i++) {
        if (mvPromo(pendingPromoMoves[i]) === types[idx]) { chosen = pendingPromoMoves[i]; break; }
    }
    pendingPromoMoves = null;
    executeGameMove(chosen);
}

// ============================================================================
// CLEAN NON-INTERSECTING 3D STAUNTON MODELS + PER-QUAD DEPTH SORTING
// ============================================================================
var drawTris = [];
var drawLines = [];
var sqQuads2D = [];

function pushTri(x0, y0, x1, y1, x2, y2, col) {
    var mn = y0 < y1 ? (y0 < y2 ? y0 : y2) : (y1 < y2 ? y1 : y2);
    var mx = y0 > y1 ? (y0 > y2 ? y0 : y2) : (y1 > y2 ? y1 : y2);
    if (mx < VP.y || mn >= VP.y + VP.h) return;
    drawTris.push({ x0: x0, y0: y0, x1: x1, y1: y1, x2: x2, y2: y2, minY: mn, maxY: mx, col: col });
}

function pushLn(x0, y0, x1, y1, col) {
    var mn = y0 < y1 ? y0 : y1;
    var mx = y0 > y1 ? y0 : y1;
    if (mx < VP.y || mn >= VP.y + VP.h) return;
    drawLines.push({ x0: x0, y0: y0, x1: x1, y1: y1, minY: mn, maxY: mx, col: col });
}

function makeQuad(vArr, i0, i1, i2, i3, nx, ny, nz, acc, shadeOff) {
    var qx = (vArr[i0 * 3] + vArr[i1 * 3] + vArr[i2 * 3] + vArr[i3 * 3]) * 0.25;
    var qy = (vArr[i0 * 3 + 1] + vArr[i1 * 3 + 1] + vArr[i2 * 3 + 1] + vArr[i3 * 3 + 1]) * 0.25;
    var qz = (vArr[i0 * 3 + 2] + vArr[i1 * 3 + 2] + vArr[i2 * 3 + 2] + vArr[i3 * 3 + 2]) * 0.25;
    return { i0: i0, i1: i1, i2: i2, i3: i3, qx: qx, qy: qy, qz: qz, nx: nx, ny: ny, nz: nz, acc: acc || 0, shOff: shadeOff || 0 };
}

// Skewed/tapered solid box (supports Knight arched slices cleanly with zero intersection)
function addSkewedBox(vArr, qArr, x0, x1, y0, y1, z0Min, z0Max, z1Min, z1Max, hx0, hx1, accent) {
    var base = Math.floor(vArr.length / 3);
    vArr.push(x0 - hx0, y0, z0Max); // 0: FBL
    vArr.push(x0 + hx0, y0, z0Max); // 1: FBR
    vArr.push(x0 + hx0, y0, z0Min); // 2: BBR
    vArr.push(x0 - hx0, y0, z0Min); // 3: BBL
    vArr.push(x1 - hx1, y1, z1Max); // 4: FTL
    vArr.push(x1 + hx1, y1, z1Max); // 5: FTR
    vArr.push(x1 + hx1, y1, z1Min); // 6: BTR
    vArr.push(x1 - hx1, y1, z1Min); // 7: BTL

    var dy = y1 - y0;
    var dzF = z1Max - z0Max;
    var dzB = z1Min - z0Min;
    var dxR = (x1 + hx1) - (x0 + hx0);
    var dxL = (x1 - hx1) - (x0 - hx0);

    function normVec(nx, ny, nz) {
        var ln = FastMath.sqrt(nx * nx + ny * ny + nz * nz) || 1;
        return [nx / ln, ny / ln, nz / ln];
    }

    var nF = normVec(0, -dzF, dy);
    var nR = normVec(dy, -dxR, 0);
    var nB = normVec(0, dzB, -dy);
    var nL = normVec(-dy, dxL, 0);

    qArr.push(makeQuad(vArr, base + 0, base + 1, base + 5, base + 4, nF[0], nF[1], nF[2], accent, 0));
    qArr.push(makeQuad(vArr, base + 1, base + 2, base + 6, base + 5, nR[0], nR[1], nR[2], accent, 0));
    qArr.push(makeQuad(vArr, base + 2, base + 3, base + 7, base + 6, nB[0], nB[1], nB[2], accent, 0));
    qArr.push(makeQuad(vArr, base + 3, base + 0, base + 4, base + 7, nL[0], nL[1], nL[2], accent, 0));
    qArr.push(makeQuad(vArr, base + 4, base + 5, base + 6, base + 7, 0, 1, 0, accent, 0));
    qArr.push(makeQuad(vArr, base + 3, base + 2, base + 1, base + 0, 0, -1, 0, accent, 0));
}

function addSolidBox(vArr, qArr, cx, y0, y1, cz, hx, hz, accent) {
    addSkewedBox(vArr, qArr, cx, cx, y0, y1, cz - hz, cz + hz, cz - hz, cz + hz, hx, hx, accent);
}

function addLatheProfile(vArr, qArr, rings, sides, capTop, accent) {
    var base = Math.floor(vArr.length / 3);
    var rCount = rings.length;
    var k, i;

    for (k = 0; k < rCount; k++) {
        var y = rings[k][0], rad = rings[k][1];
        for (i = 0; i < sides; i++) {
            var ang = (i / sides) * FastMath.TWO_PI + 0.5236;
            vArr.push(rad * FastMath.cos(ang), y, -rad * FastMath.sin(ang));
        }
    }

    for (k = 0; k < rCount - 1; k++) {
        var dy = rings[k + 1][0] - rings[k][0];
        var dr = rings[k + 1][1] - rings[k][1];
        var nLen = FastMath.sqrt(dy * dy + dr * dr) || 1;
        var nRad = dy / nLen;
        var nY = -dr / nLen;
        // Darken bottom base ring slightly so White pieces contrast sharply on White squares
        var shOff = (k === 0) ? 1 : 0;

        for (i = 0; i < sides; i++) {
            var ni = (i + 1) % sides;
            var midAng = ((i + 0.5) / sides) * FastMath.TWO_PI + 0.5236;
            var nx = nRad * FastMath.cos(midAng);
            var nz = -nRad * FastMath.sin(midAng);
            var b0 = base + k * sides + i;
            var b1 = base + k * sides + ni;
            var t0 = base + (k + 1) * sides + i;
            var t1 = base + (k + 1) * sides + ni;
            qArr.push(makeQuad(vArr, b0, b1, t1, t0, nx, nY, nz, accent, shOff));
        }
    }

    if (capTop && rings[rCount - 1][1] > 0.02) {
        var topStart = base + (rCount - 1) * sides;
        if (sides === 6) {
            qArr.push(makeQuad(vArr, topStart + 0, topStart + 1, topStart + 2, topStart + 3, 0, 1, 0, accent, 0));
            qArr.push(makeQuad(vArr, topStart + 3, topStart + 4, topStart + 5, topStart + 0, 0, 1, 0, accent, 0));
        } else if (sides === 4) {
            qArr.push(makeQuad(vArr, topStart + 0, topStart + 1, topStart + 2, topStart + 3, 0, 1, 0, accent, 0));
        }
    }
}

var PIECE_TEMPLATES = [null];
function buildPieceTemplates() {
    var v, q;

    // 1: PAWN - Clean smooth lathe pedestal, stem, collar, round head
    v = []; q = [];
    addLatheProfile(v, q, [
        [0.00, 0.34], [0.08, 0.34], [0.16, 0.23],
        [0.44, 0.12], [0.50, 0.19], [0.55, 0.13],
        [0.64, 0.21], [0.76, 0.21], [0.86, 0.11]
    ], 6, true, 0);
    PIECE_TEMPLATES.push({ verts: v, quads: q });

    // 2: KNIGHT - 4 Strictly Stacked Non-Intersecting Arched Slices (zero polygon clipping!)
    v = []; q = [];
    addLatheProfile(v, q, [[0.00, 0.35], [0.08, 0.35], [0.17, 0.25]], 6, true, 0);
    // Chest (0.17 -> 0.48)
    addSkewedBox(v, q, 0, 0, 0.17, 0.48, -0.19, 0.19, -0.17, 0.15, 0.16, 0.14, 0);
    // Arched neck (0.48 -> 0.78)
    addSkewedBox(v, q, 0, 0, 0.48, 0.78, -0.17, 0.13, -0.12, 0.20, 0.14, 0.12, 0);
    // Head + forward snout/muzzle (0.78 -> 0.98)
    addSkewedBox(v, q, 0, 0, 0.78, 0.98, -0.12, 0.29, -0.10, 0.15, 0.11, 0.09, 0);
    // Ear crown ridge (0.98 -> 1.15)
    addSkewedBox(v, q, 0, 0, 0.98, 1.15, -0.10, 0.04, -0.06, 0.01, 0.08, 0.03, 0);
    PIECE_TEMPLATES.push({ verts: v, quads: q });

    // 3: BISHOP - Tall slender stem, collar, smooth mitre cone, bold gold finial orb
    v = []; q = [];
    addLatheProfile(v, q, [
        [0.00, 0.34], [0.08, 0.34], [0.17, 0.23],
        [0.56, 0.12], [0.64, 0.22], [0.70, 0.14],
        [0.90, 0.22], [1.14, 0.08]
    ], 6, true, 0);
    addLatheProfile(v, q, [[1.14, 0.07], [1.22, 0.10], [1.29, 0.04]], 4, true, 1);
    PIECE_TEMPLATES.push({ verts: v, quads: q });

    // 4: ROOK - Heavy pedestal, castle tower, flared parapet, 4 strictly-above merlons
    v = []; q = [];
    addLatheProfile(v, q, [
        [0.00, 0.35], [0.08, 0.35], [0.17, 0.25],
        [0.68, 0.20], [0.78, 0.30], [0.85, 0.30]
    ], 6, true, 0);
    addSolidBox(v, q, -0.16, 0.85, 1.04, 0.16, 0.08, 0.08, 0);
    addSolidBox(v, q, 0.16, 0.85, 1.04, 0.16, 0.08, 0.08, 0);
    addSolidBox(v, q, 0.16, 0.85, 1.04, -0.16, 0.08, 0.08, 0);
    addSolidBox(v, q, -0.16, 0.85, 1.04, -0.16, 0.08, 0.08, 0);
    PIECE_TEMPLATES.push({ verts: v, quads: q });

    // 5: QUEEN - Tall royal body, flared coronet, gold royal dome + 4 separate rim points
    v = []; q = [];
    addLatheProfile(v, q, [
        [0.00, 0.37], [0.09, 0.37], [0.19, 0.24],
        [0.66, 0.13], [0.75, 0.23], [0.81, 0.16], [1.04, 0.30]
    ], 6, true, 0);
    addLatheProfile(v, q, [[1.04, 0.11], [1.16, 0.14], [1.30, 0.05]], 4, true, 1);
    addSolidBox(v, q, 0.22, 1.04, 1.20, 0.00, 0.055, 0.055, 0);
    addSolidBox(v, q, -0.22, 1.04, 1.20, 0.00, 0.055, 0.055, 0);
    addSolidBox(v, q, 0.00, 1.04, 1.20, 0.22, 0.055, 0.055, 0);
    addSolidBox(v, q, 0.00, 1.04, 1.20, -0.22, 0.055, 0.055, 0);
    PIECE_TEMPLATES.push({ verts: v, quads: q });

    // 6: KING - Tallest pedestal, broad torso, crown, strictly-stacked 3-part Gold Cross
    v = []; q = [];
    addLatheProfile(v, q, [
        [0.00, 0.38], [0.10, 0.38], [0.20, 0.26],
        [0.74, 0.15], [0.84, 0.25], [0.90, 0.18], [1.12, 0.29]
    ], 6, true, 0);
    // 3 non-overlapping tiers for the Cross
    addSolidBox(v, q, 0, 1.12, 1.26, 0, 0.06, 0.06, 1);
    addSolidBox(v, q, 0, 1.26, 1.38, 0, 0.17, 0.06, 1);
    addSolidBox(v, q, 0, 1.38, 1.51, 0, 0.06, 0.06, 1);
    PIECE_TEMPLATES.push({ verts: v, quads: q });

    // Pre-build Kryon3D triangle face arrays (white, black, and flat flash) once at boot
    for (var ti = 1; ti < PIECE_TEMPLATES.length; ti++) {
        var tmpl = PIECE_TEMPLATES[ti];
        var wFaces = [], bFaces = [], fFaces = [];
        for (var qi = 0; qi < tmpl.quads.length; qi++) {
            var qq = tmpl.quads[qi];
            if (qq.acc) {
                wFaces.push([qq.i0, qq.i1, qq.i2, C_GOLD_LT], [qq.i0, qq.i2, qq.i3, C_GOLD_LT]);
                bFaces.push([qq.i0, qq.i1, qq.i2, C_GOLD], [qq.i0, qq.i2, qq.i3, C_GOLD]);
            } else {
                wFaces.push([qq.i0, qq.i1, qq.i2], [qq.i0, qq.i2, qq.i3]);
                bFaces.push([qq.i0, qq.i1, qq.i2], [qq.i0, qq.i2, qq.i3]);
            }
            fFaces.push([qq.i0, qq.i1, qq.i2], [qq.i0, qq.i2, qq.i3]);
        }
        tmpl.wFaces = wFaces;
        tmpl.bFaces = bFaces;
        tmpl.fFaces = fFaces;
    }
}
buildPieceTemplates();

function updateSmartCamera() {
    var asp = VP.w / Math.max(1, VP.h);
    var aspectPad = (asp < 1.0) ? Math.min(1.65, 1.05 / Math.max(0.55, asp)) : 1.0;

    if (combatAnim) {
        camState.targetTheta = combatAnim.camTheta;
        camState.targetPhi = 1.02;
        camState.targetRadius = (asp < 1.0) ? 7.0 : 5.8;
        camState.targetLookX = combatAnim.defX;
        camState.targetLookY = 0.58;
        camState.targetLookZ = combatAnim.defZ;
    } else {
        var baseTh = camState.baseTheta + camState.userOffTheta;
        var basePh = FastMath.clamp(0.84 + camState.userOffPhi, 0.24, 1.28);
        var baseRad = (10.6 * aspectPad) + camState.userOffRadius;
        var lx = 0, ly = 0.32, lz = 0;

        if (autoSmartCam) {
            if (hintMove && gameMode === "com") {
                var hf = mvFrom(hintMove), ht = mvTo(hintMove);
                lx = (((hf & 7) + (ht & 7)) * 0.5 - 3.5) * 0.32;
                lz = (((hf >> 3) + (ht >> 3)) * 0.5 - 3.5) * 0.32;
                baseRad -= 0.7;
            } else if (selectedSq !== -1) {
                lx = ((selectedSq & 7) - 3.5) * 0.22;
                lz = ((selectedSq >> 3) - 3.5) * 0.22;
                baseRad -= 0.5;
            } else if (isColorInCheck(turn)) {
                var k = findKingSq(turn);
                if (k !== -1) {
                    lx = ((k & 7) - 3.5) * 0.24;
                    lz = ((k >> 3) - 3.5) * 0.24;
                    baseRad -= 0.7;
                }
            } else {
                lx = ((cursorSq & 7) - 3.5) * 0.14;
                lz = ((cursorSq >> 3) - 3.5) * 0.14;
            }
        }

        camState.targetTheta = baseTh;
        camState.targetPhi = basePh;
        camState.targetRadius = FastMath.clamp(baseRad, 6.2, 20.0);
        camState.targetLookX = lx;
        camState.targetLookY = ly;
        camState.targetLookZ = lz;
    }

    var dTh = FastMath.atan2(FastMath.sin(camState.targetTheta - camState.theta), FastMath.cos(camState.targetTheta - camState.theta));
    var damp = combatAnim ? 0.22 : 0.18;
    camState.theta += dTh * damp;
    camState.phi += (camState.targetPhi - camState.phi) * damp;
    camState.radius += (camState.targetRadius - camState.radius) * damp;
    camState.lookX += (camState.targetLookX - camState.lookX) * damp;
    camState.lookY += (camState.targetLookY - camState.lookY) * damp;
    camState.lookZ += (camState.targetLookZ - camState.lookZ) * damp;

    if (camState.shakeAmt > 0.01) camState.shakeAmt *= 0.78;
    else camState.shakeAmt = 0;
}

function build3DChessScene() {
    drawTris.length = 0;
    drawLines.length = 0;
    sqQuads2D.length = 0;

    var tiltX = FastMath.HALF_PI - camState.phi;
    var rotYMat = matRotAxis("y", -camState.theta);
    var rotXMat = matRotAxis("x", tiltX);
    var camMat = matMul(rotXMat, rotYMat);
    var projMat = (FM.zNearSign === -1) ? matMul(S_z, camMat) : camMat;

    var sinPhi = FastMath.sin(camState.phi);
    var camDirX = FastMath.sin(camState.theta) * sinPhi;
    var camDirY = FastMath.cos(camState.phi);
    var camDirZ = FastMath.cos(camState.theta) * sinPhi;

    var shakeX = camState.shakeAmt > 0 ? (FastMath.random() - 0.5) * camState.shakeAmt : 0;
    var shakeY = camState.shakeAmt > 0 ? (FastMath.random() - 0.5) * camState.shakeAmt : 0;
    var lx = camState.lookX + shakeX;
    var ly = camState.lookY + shakeY;
    var lz = camState.lookZ;

    var vpOffX = VP.cx - Math.floor(VP.w / 2);
    var vpOffY = VP.cy - Math.floor(VP.h / 2);

    var gridVerts = [];
    var r, c;
    for (r = 0; r <= 8; r++) {
        for (c = 0; c <= 8; c++) {
            gridVerts.push((c - 4) - lx, -ly, (r - 4) - lz);
        }
    }
    var B = 4.35;
    gridVerts.push(-B - lx, 0 - ly, B - lz);
    gridVerts.push(B - lx, 0 - ly, B - lz);
    gridVerts.push(B - lx, 0 - ly, -B - lz);
    gridVerts.push(-B - lx, 0 - ly, -B - lz);
    gridVerts.push(-B - lx, -0.38 - ly, B - lz);
    gridVerts.push(B - lx, -0.38 - ly, B - lz);
    gridVerts.push(B - lx, -0.38 - ly, -B - lz);
    gridVerts.push(-B - lx, -0.38 - ly, -B - lz);

    var gp = FastMath.transformVertices(gridVerts, projMat, VP.w, VP.h, VP.scale, camState.radius);
    function gx(idx) { return gp[idx * 2] + vpOffX; }
    function gy(idx) { return gp[idx * 2 + 1] + vpOffY; }

    function drawQuadIfFront(i0, i1, i2, i3, col) {
        var x0 = gx(i0), y0 = gy(i0), x1 = gx(i1), y1 = gy(i1);
        var x2 = gx(i2), y2 = gy(i2), x3 = gx(i3), y3 = gy(i3);
        var cross = (x1 - x0) * (y2 - y0) - (y1 - y0) * (x2 - x0);
        if (cross * FM.frontCrossSign <= 0) return;
        pushTri(x0, y0, x1, y1, x2, y2, col);
        pushTri(x0, y0, x2, y2, x3, y3, col);
    }

    drawQuadIfFront(81, 82, 83, 84, C_WOOD_TOP);
    drawQuadIfFront(85, 86, 82, 81, C_WOOD_SD);
    drawQuadIfFront(86, 87, 83, 82, C_WOOD_SD);
    drawQuadIfFront(87, 88, 84, 83, C_WOOD_SD);
    drawQuadIfFront(88, 85, 81, 84, C_WOOD_SD);

    var chkKingSq = isColorInCheck(turn) ? findKingSq(turn) : -1;
    var lastFrom = lastMove ? mvFrom(lastMove) : -1;
    var lastTo = lastMove ? mvTo(lastMove) : -1;
    var hFrom = (gameMode === "com" && hintMove) ? mvFrom(hintMove) : -1;
    var hTo = (gameMode === "com" && hintMove) ? mvTo(hintMove) : -1;

    for (r = 0; r < 8; r++) {
        for (c = 0; c < 8; c++) {
            var sq = (r << 3) | c;
            var i0 = (r + 1) * 9 + c;
            var i1 = (r + 1) * 9 + c + 1;
            var i2 = r * 9 + c + 1;
            var i3 = r * 9 + c;

            var x0 = gx(i0), y0 = gy(i0), x1 = gx(i1), y1 = gy(i1);
            var x2 = gx(i2), y2 = gy(i2), x3 = gx(i3), y3 = gy(i3);
            sqQuads2D.push({
                x0: x0, y0: y0, x1: x1, y1: y1, x2: x2, y2: y2, x3: x3, y3: y3,
                cx: Math.floor((x0 + x2) / 2), cy: Math.floor((y0 + y2) / 2)
            });

            var isL = ((r + c) & 1) === 0;
            var col = isL ? C_SQ_LIGHT : C_SQ_DARK;
            if (sq === selectedSq) col = C_SQ_SEL;
            else if (sq === chkKingSq) col = C_SQ_CHK;
            else if (sq === lastFrom || sq === lastTo) col = isL ? C_SQ_LASTL : C_SQ_LASTD;

            pushTri(x0, y0, x1, y1, x2, y2, col);
            pushTri(x0, y0, x2, y2, x3, y3, col);

            if (sq === hFrom || sq === hTo) {
                pushLn(x0, y0, x1, y1, C_CYAN);
                pushLn(x1, y1, x2, y2, C_CYAN);
                pushLn(x2, y2, x3, y3, C_CYAN);
                pushLn(x3, y3, x0, y0, C_CYAN);
            }
            if (sq === cursorSq && isHumanTurn() && !menuOpen && !pendingPromoMoves) {
                pushLn(x0, y0, x1, y1, C_GOLD_LT);
                pushLn(x1, y1, x2, y2, C_GOLD_LT);
                pushLn(x2, y2, x3, y3, C_GOLD_LT);
                pushLn(x3, y3, x0, y0, C_GOLD_LT);
            }
        }
    }

    if (shouldShowLegalMoves()) {
        for (var mi = 0; mi < legalMoves.length; mi++) {
            var m = legalMoves[mi];
            if (mvFrom(m) !== selectedSq) continue;
            var sp = sqQuads2D[mvTo(m)];
            var sz = (mvFlags(m) & FL_CAP) ? 7 : 4;
            var indCol = (mvFlags(m) & FL_CAP) ? C_RED : C_BAR;
            pushLn(sp.cx - sz, sp.cy, sp.cx, sp.cy - sz, indCol);
            pushLn(sp.cx, sp.cy - sz, sp.cx + sz, sp.cy, indCol);
            pushLn(sp.cx + sz, sp.cy, sp.cx, sp.cy + sz, indCol);
            pushLn(sp.cx, sp.cy + sz, sp.cx - sz, sp.cy, indCol);
        }
    }

    if (combatAnim) {
        var arVerts = [];
        var angBase = combatAnim.t * 2.5;
        for (var ai = 0; ai < 6; ai++) {
            var a = angBase + (ai / 6) * FastMath.TWO_PI;
            arVerts.push(combatAnim.defX + FastMath.cos(a) * 0.78 - lx, 0.04 - ly, combatAnim.defZ - FastMath.sin(a) * 0.78 - lz);
        }
        var ap = FastMath.transformVertices(arVerts, projMat, VP.w, VP.h, VP.scale, camState.radius);
        for (ai = 0; ai < 6; ai++) {
            var ni = (ai + 1) % 6;
            pushLn(ap[ai * 2] + vpOffX, ap[ai * 2 + 1] + vpOffY, ap[ni * 2] + vpOffX, ap[ni * 2 + 1] + vpOffY, C_GOLD_LT);
        }
    }

    var renderPieces = [];
    var i;
    for (var sqi = 0; sqi < 64; sqi++) {
        var pc = board[sqi];
        if (pc === 0) continue;
        if (slideAnim && sqi === slideAnim.toSq) continue;
        if (combatAnim && sqi === combatAnim.toSq) continue;
        var px = (sqi & 7) - 3.5, pz = (sqi >> 3) - 3.5;
        var py = (sqi === selectedSq) ? 0.24 : 0.015;
        renderPieces.push({ code: pc, x: px, y: py, z: pz, rotY: 0, scale: 1.0, flash: false });
    }

    if (slideAnim) {
        var st = 1 - Math.pow(1 - slideAnim.t, 3);
        renderPieces.push({
            code: slideAnim.piece,
            x: slideAnim.fx + (slideAnim.tx - slideAnim.fx) * st,
            y: FastMath.sin(slideAnim.t * FastMath.PI) * slideAnim.arcH,
            z: slideAnim.fz + (slideAnim.tz - slideAnim.fz) * st,
            rotY: 0, scale: 1.0, flash: false
        });
    }

    if (combatAnim) {
        var cs = combatAnim, ct = cs.t, typ = cs.attType;
        var ax = cs.duelX, ay = 0.02, az = cs.duelZ, aRot = 0;
        var dx = cs.defX, dy = 0.02, dz = cs.defZ, dScale = 1.0, dShow = true;

        if (ct < 0.42) {
            var p1 = ct / 0.42, e1 = 1 - Math.pow(1 - p1, 3);
            if (typ === 4) {
                var pull = FastMath.sin(p1 * FastMath.PI) * 0.25;
                ax = cs.fx + (cs.duelX - cs.fx) * e1 - cs.nx * pull;
                az = cs.fz + (cs.duelZ - cs.fz) * e1 - cs.nz * pull;
            } else if (typ === 5 || typ === 2) {
                ax = cs.fx + (cs.duelX - cs.fx) * e1;
                az = cs.fz + (cs.duelZ - cs.fz) * e1;
                ay = FastMath.sin(p1 * FastMath.PI * 0.65) * 1.35;
            } else {
                ax = cs.fx + (cs.duelX - cs.fx) * e1;
                az = cs.fz + (cs.duelZ - cs.fz) * e1;
                ay = FastMath.sin(p1 * FastMath.PI) * 0.45;
            }
        } else if (ct < 1.10) {
            var cp = (ct - 0.42) / 0.68;
            var swing = FastMath.sin(cp * FastMath.PI);
            if (typ === 2) {
                ax = cs.duelX + cs.nx * swing * 0.72; az = cs.duelZ + cs.nz * swing * 0.72;
                ay = (1 - cp) * 1.25 * (1 - cp);
            } else if (typ === 3) {
                aRot = cp * FastMath.TWO_PI * 3;
                ax = cs.duelX + cs.nx * swing * 0.45; az = cs.duelZ + cs.nz * swing * 0.45;
                ay = swing * 0.5;
            } else if (typ === 5) {
                aRot = cp * FastMath.TWO_PI * 2;
                ax = cs.duelX + cs.nx * swing * 0.72; az = cs.duelZ + cs.nz * swing * 0.72;
                ay = (1 - cp) * 1.15;
            } else if (typ === 4) {
                ax = cs.duelX + cs.nx * swing * 0.95; az = cs.duelZ + cs.nz * swing * 0.95;
            } else {
                aRot = cp * FastMath.TWO_PI;
                ax = cs.duelX + cs.nx * swing * 0.65; az = cs.duelZ + cs.nz * swing * 0.65;
                ay = swing * 0.48;
            }
            dx = cs.defX + cs.nx * cp * 1.35;
            dz = cs.defZ + cs.nz * cp * 1.35;
            dy = FastMath.sin(cp * FastMath.PI * 0.85) * 1.7;
            dScale = Math.max(0.08, 1 - cp);
        } else {
            var fp = Math.min(1, (ct - 1.10) / 0.36);
            var fe = 1 - Math.pow(1 - fp, 2);
            ax = cs.duelX + (cs.tx - cs.duelX) * fe;
            az = cs.duelZ + (cs.tz - cs.duelZ) * fe;
            ay = FastMath.sin(fp * FastMath.PI) * 0.16;
            dShow = false;
        }

        renderPieces.push({ code: cs.attPiece, x: ax, y: ay, z: az, rotY: aRot, scale: 1.0, flash: false });
        if (dShow) {
            renderPieces.push({ code: cs.defPiece, x: dx, y: dy, z: dz, rotY: ct * 8, scale: dScale, flash: (ct >= 0.42 && ct < 1.10) });
        }
    }

    if (renderPieces.length > 0) {
        var pCenters = [];
        for (i = 0; i < renderPieces.length; i++) {
            var rp = renderPieces[i];
            pCenters.push({ x: rp.x - lx, y: rp.y - ly, z: rp.z - lz, idx: i });
        }
        var tCenters = FastMath.transformVertices(pCenters, projMat, VP.w, VP.h, VP.scale, camState.radius);
        for (i = 0; i < pCenters.length; i++) pCenters[i].depth = tCenters[i].z * FM.zNearSign;
        pCenters.sort(function (a, b) { return a.depth - b.depth; });

        var allPVerts = [];
        var pieceMeta = [];
        for (i = 0; i < pCenters.length; i++) {
            var rp2 = renderPieces[pCenters[i].idx];
            var tp2 = rp2.code > 0 ? rp2.code : -rp2.code;
            var tmpl = PIECE_TEMPLATES[tp2];
            var vStart = Math.floor(allPVerts.length / 3);
            var rotAngle = rp2.rotY + ((rp2.code > 0) ? FastMath.PI : 0);
            var csR = FastMath.cos(rotAngle), snR = FastMath.sin(rotAngle);

            for (var vi = 0; vi < tmpl.verts.length; vi += 3) {
                var vx = tmpl.verts[vi] * rp2.scale;
                var vy = tmpl.verts[vi + 1] * rp2.scale;
                var vz = tmpl.verts[vi + 2] * rp2.scale;
                var rvx = vx * csR - vz * snR;
                var rvz = vx * snR + vz * csR;
                allPVerts.push(rp2.x + rvx - lx, rp2.y + vy - ly, rp2.z + rvz - lz);
            }
            pieceMeta.push({ rp: rp2, tmpl: tmpl, vStart: vStart, csR: csR, snR: snR });
        }

        var projP = FastMath.transformVertices(allPVerts, projMat, VP.w, VP.h, VP.scale, camState.radius);
        var visibleQuads = [];

        for (i = 0; i < pieceMeta.length; i++) {
            var pm = pieceMeta[i];
            var pal = pm.rp.code > 0 ? P_COL_W : P_COL_B;
            var quads = pm.tmpl.quads;
            var vs = pm.vStart;
            var csN = pm.csR, snN = pm.snR;
            visibleQuads.length = 0;

            for (var qi = 0; qi < quads.length; qi++) {
                var q = quads[qi];
                var o0 = (vs + q.i0) * 2, o1 = (vs + q.i1) * 2, o2 = (vs + q.i2) * 2, o3 = (vs + q.i3) * 2;
                var px0 = projP[o0] + vpOffX, py0 = projP[o0 + 1] + vpOffY;
                var px1 = projP[o1] + vpOffX, py1 = projP[o1 + 1] + vpOffY;
                var px2 = projP[o2] + vpOffX, py2 = projP[o2 + 1] + vpOffY;
                var px3 = projP[o3] + vpOffX, py3 = projP[o3 + 1] + vpOffY;
                var crs = (px1 - px0) * (py2 - py0) - (py1 - py0) * (px2 - px0);
                if (crs * FM.frontCrossSign <= 0) continue;

                var rqx = q.qx * csN - q.qz * snN;
                var rqz = q.qx * snN + q.qz * csN;
                var qDepth = rqx * camDirX + q.qy * camDirY + rqz * camDirZ;

                var fCol;
                if (pm.rp.flash) {
                    fCol = (qi & 1) ? C_RED : C_ORANGE;
                } else {
                    var rnx = q.nx * csN - q.nz * snN;
                    var rnz = q.nx * snN + q.nz * csN;
                    var dot = rnx * 0.40 + q.ny * 0.76 + rnz * 0.50;
                    var shIdx = (dot > 0.55) ? 0 : (dot > 0.22 ? 1 : (dot > -0.10 ? 2 : (dot > -0.42 ? 3 : 4)));
                    shIdx = Math.min(4, shIdx + q.shOff);
                    fCol = q.acc ? P_COL_GOLD[shIdx] : pal[shIdx];
                }
                visibleQuads.push({ d: qDepth, x0: px0, y0: py0, x1: px1, y1: py1, x2: px2, y2: py2, x3: px3, y3: py3, col: fCol });
            }

            visibleQuads.sort(function (a, b) { return a.d - b.d; });
            for (var vq = 0; vq < visibleQuads.length; vq++) {
                var vqq = visibleQuads[vq];
                pushTri(vqq.x0, vqq.y0, vqq.x1, vqq.y1, vqq.x2, vqq.y2, vqq.col);
                pushTri(vqq.x0, vqq.y0, vqq.x2, vqq.y2, vqq.x3, vqq.y3, vqq.col);
            }
        }
    }

    if (sparks.length > 0) {
        var spVerts = [];
        for (i = 0; i < sparks.length; i++) {
            spVerts.push(sparks[i].x - lx, sparks[i].y - ly, sparks[i].z - lz);
        }
        var spProj = FastMath.transformVertices(spVerts, projMat, VP.w, VP.h, VP.scale, camState.radius);
        for (i = 0; i < sparks.length; i++) {
            var spx = spProj[i * 2] + vpOffX, spy = spProj[i * 2 + 1] + vpOffY;
            pushTri(spx - 2, spy - 2, spx + 2, spy - 2, spx, spy + 2, sparks[i].col);
        }
    }
}

// ============================================================================
// 2D CRISP 16x16 STAUNTON SPRITES (Compiled to RLE horizontal spans at boot)
// ============================================================================
var SPRITE_MAPS_2D = [
    null,
    // 1: PAWN
    [
        "................",
        "................",
        "......####......",
        ".....#WWWW#.....",
        ".....#WWWW#.....",
        ".....#WWWD#.....",
        "......####......",
        ".....#WWWW#.....",
        "......#WW#......",
        "......#WW#......",
        ".....#WWWW#.....",
        ".....#WWWD#.....",
        "....#WWWWWW#....",
        "...#WWWWWWWW#...",
        "...##########...",
        "................"
    ],
    // 2: KNIGHT
    [
        "................",
        ".....##.........",
        "....#WW##.......",
        "...#WWWWW###....",
        "...#WWDWWDWWW#..",
        "..#WWWDWWWWWWW#.",
        "..#WWWDWWWWW##..",
        "..#WWWDWWW##....",
        "...#WWDWWW#.....",
        "...#WWWWWW#.....",
        "...#WWWWWWW#....",
        "..#WWWWWWWWWD#..",
        "..#WWWWWWWWWW#..",
        "..#WWWWWWWWWD#..",
        "..############..",
        "................"
    ],
    // 3: BISHOP
    [
        "................",
        "......####......",
        "......#WW#......",
        ".....######.....",
        "....#WWWWWW#....",
        "...#WWWWDDWW#...",
        "...#WWWDDWWW#...",
        "...#WWDDWWWW#...",
        "....#WWWWWW#....",
        ".....#DDDD#.....",
        ".....#WWWW#.....",
        "....#WWWWWW#....",
        "...#WWWWWWWW#...",
        "..#WWWWWWWWWW#..",
        "..############..",
        "................"
    ],
    // 4: ROOK
    [
        "................",
        "..###.####.###..",
        "..#W#.#WW#.#W#..",
        "..#W###WW###W#..",
        "..#WWWWWWWWWW#..",
        "...#DDDDDDDD#...",
        "....#WWWWWW#....",
        "....#WWWWWD#....",
        "....#WWWWWD#....",
        "....#WWWWWD#....",
        "....#WWWWWD#....",
        "...#WWWWWWWW#...",
        "..#WWWWWWWWWW#..",
        "..#WWWWWWWWWD#..",
        "..############..",
        "................"
    ],
    // 5: QUEEN
    [
        "................",
        ".......##.......",
        ".##..#.##.#..##.",
        ".#W#.#W##W#.#W#.",
        "..#W##WWWW##W#..",
        "..#WWWWWWWWWW#..",
        "...#WWWWWWWW#...",
        "...#WDDDDDDW#...",
        "....#WWWWWW#....",
        "....#WWWWWD#....",
        "...#WWWWWWWW#...",
        "...#WWWWWWWD#...",
        "..#WWWWWWWWWW#..",
        "..#DDDDDDDDDD#..",
        "..############..",
        "................"
    ],
    // 6: KING
    [
        "......####......",
        "......#GG#......",
        "....###GG###....",
        "....#GGGGGG#....",
        "....###GG###....",
        "..####WWWW####..",
        ".#WWWW#WW#WWWW#.",
        ".#WWWWWWWWWWWW#.",
        ".#WWWWWWWWWWWD#.",
        "..#DDDDDDDDDD#..",
        "...#WWWWWWWW#...",
        "...#WWWWWWWD#...",
        "..#WWWWWWWWWW#..",
        "..#DDDDDDDDDD#..",
        "..############..",
        "................"
    ]
];

var PIECE_SPANS_2D = [null];
function compile2DSprites() {
    for (var t = 1; t <= 6; t++) {
        var grid = SPRITE_MAPS_2D[t];
        var spans = [];
        for (var r = 0; r < 16; r++) {
            var row = grid[r];
            var c = 0;
            while (c < 16) {
                var ch = row.charAt(c);
                if (ch === ".") { c++; continue; }
                var c1 = c;
                while (c1 + 1 < 16 && row.charAt(c1 + 1) === ch) c1++;
                var kind = (ch === "#") ? 1 : (ch === "W" ? 2 : (ch === "D" ? 3 : 4));
                spans.push({ r: r, c0: c, c1: c1, k: kind });
                c = c1 + 1;
            }
        }
        PIECE_SPANS_2D.push(spans);
    }
}
compile2DSprites();

function draw2DPiece(cx, cy, sqSize, code, sliceY, sliceEnd) {
    var isW = (code > 0);
    var tp = isW ? code : -code;
    var spans = PIECE_SPANS_2D[tp];
    if (!spans) return;

    var cEdge = isW ? C_2D_W_EDGE : C_2D_B_EDGE;
    var cFill = isW ? C_2D_W_FILL : C_2D_B_FILL;
    var cDet = isW ? C_2D_W_DET : C_2D_B_DET;

    var spSize = Math.max(10, Math.floor(sqSize * 0.88));
    var x0 = cx - Math.floor(spSize / 2);
    var y0 = cy - Math.floor(spSize / 2);

    for (var i = 0; i < spans.length; i++) {
        var sp = spans[i];
        var py1 = y0 + Math.floor((sp.r * spSize) / 16);
        var py2 = y0 + Math.floor(((sp.r + 1) * spSize) / 16);
        if (py2 <= py1) py2 = py1 + 1;
        if (py2 <= sliceY || py1 >= sliceEnd) continue;

        var px1 = x0 + Math.floor((sp.c0 * spSize) / 16);
        var px2 = x0 + Math.floor(((sp.c1 + 1) * spSize) / 16);
        if (px2 <= px1) px2 = px1 + 1;

        var col = (sp.k === 1) ? cEdge : (sp.k === 2 ? cFill : (sp.k === 3 ? cDet : C_GOLD_LT));
        System.fillRect(px1, py1 - sliceY, px2 - px1, py2 - py1, col);
    }
}

var B2D = { x: 0, y: 0, sq: 24, size: 192 };
function compute2DMetrics() {
    var avail = Math.min(VP.w - 8, VP.h - (PILL_H + 8));
    B2D.sq = Math.floor(avail / 8);
    B2D.size = B2D.sq * 8;
    B2D.x = VP.x + Math.floor((VP.w - B2D.size) / 2);
    B2D.y = VP.y + Math.floor((VP.h - PILL_H - B2D.size) / 2);
}
compute2DMetrics();

// ============================================================================
// ROYAL COMMAND MENU & FULL-TOUCH FLOATING CONTROLS (NO SOFTBAR!)
// ============================================================================
function getMenuItems() {
    return [
        { label: "Resume", val: "Back to game", act: function () { menuOpen = false; } },
        { label: "New Match", val: "Restart board", act: function () { startNewGame(); } },
        {
            label: "Game Mode", val: (gameMode === "com") ? "1 vs COM" : "2 Player", act: function () {
                gameMode = (gameMode === "com") ? "2p" : "com";
                resetMatch(true);
            }
        },
        {
            label: "2P Moves", val: show2PMoves ? "Show Guide" : "Hide Guide", act: function () {
                show2PMoves = !show2PMoves;
            }
        },
        {
            label: "AI Level", val: (gameMode === "2p") ? "Off (2P)" : ((aiDepth === 1) ? "Easy" : (aiDepth === 2 ? "Medium" : "Hard")), act: function () {
                aiDepth = (aiDepth % 3) + 1;
            }
        },
        {
            label: (gameMode === "com") ? "Play As" : "2P Flip",
            val: (gameMode === "com") ? ((playerColor === 1) ? "White" : "Black") : (autoRotate2P ? "Auto Flip" : "Manual"),
            act: function () {
                if (gameMode === "com") {
                    playerColor = -playerColor;
                    resetMatch(true);
                } else {
                    autoRotate2P = !autoRotate2P;
                }
            }
        },
        {
            label: "View", val: is2DMode ? "2D Classic" : "3D Battle", act: function () {
                toggleViewMode();
            }
        },
        {
            label: "Battle FX", val: battleFXEnabled ? "3D Duels On" : "Fast Off", act: function () {
                battleFXEnabled = !battleFXEnabled;
            }
        },
        {
            label: "Undo", val: matchHistory.length ? "Last Move" : "None", act: function () {
                menuOpen = false; undoGameMove();
            }
        },
        {
            label: "Audio", val: soundEnabled ? "Sound On" : "Muted", act: function () {
                soundEnabled = !soundEnabled;
            }
        }
    ];
}

var uiRegions = [];
function buildUIHitRegions() {
    uiRegions = [];

    if (menuOpen) {
        uiRegions.push({ x: 3, y: 2, w: 48, h: TOP_H - 4, label: "< BACK", bg: C_CARD, fg: C_WHITE, border: C_BORDER, act: "MENU_CLOSE" });
        uiRegions.push({ x: 138, y: 2, w: 56, h: TOP_H - 4, label: "CAM RST", bg: C_CARD, fg: C_CYAN, border: C_BORDER, act: "CAM_RESET" });

        var cols = 2, pad = 6;
        var cardW = Math.floor((SW - pad * 3) / 2);
        var hdrH = TOP_H + 4;
        var availH = SH - hdrH - 6;
        var cardH = Math.floor((availH - 4 * 4) / 5);
        for (var i = 0; i < 10; i++) {
            var r = Math.floor(i / cols), c = i % cols;
            uiRegions.push({
                x: pad + c * (cardW + pad),
                y: hdrH + r * (cardH + 4),
                w: cardW, h: cardH,
                act: "MENU_ITEM", idx: i
            });
        }
        return;
    }

    // Top Bar (Menu + 2D/3D badge kept left of x=200)
    uiRegions.push({ x: 3, y: 2, w: 40, h: TOP_H - 4, label: "MENU", bg: C_CARD, fg: C_GOLD_LT, border: C_BORDER, act: "MENU_OPEN" });
    uiRegions.push({ x: 162, y: 2, w: 34, h: TOP_H - 4, label: is2DMode ? "2D" : "3D", bg: is2DMode ? C_CARD : C_GOLD, fg: is2DMode ? C_WHITE : C_BG, border: C_GOLD, act: "TOGGLE_VIEW" });

    if (pendingPromoMoves) {
        var pw = 44, pg = 6, totalW = pw * 4 + pg * 3;
        var sx = Math.floor((SW - totalW) / 2);
        var py = Math.floor(SH / 2) - 16;
        for (var pi2 = 0; pi2 < 4; pi2++) {
            uiRegions.push({ x: sx + pi2 * (pw + pg), y: py, w: pw, h: 46, act: "PROMO_OPT", idx: pi2 });
        }
        return;
    }

    // Floating Bottom-Corner Touch Pills (No Softbar)
    var pyB = SH - PILL_H - 3;
    var pwS = IS_TINY ? 36 : 42;

    if (gameMode === "com") {
        uiRegions.push({
            x: 4, y: pyB, w: pwS, h: PILL_H,
            label: (selectedSq !== -1) ? "CANC" : "HINT",
            bg: C_BAR, fg: (selectedSq !== -1) ? C_ORANGE : C_CYAN,
            border: (selectedSq !== -1) ? C_ORANGE : C_BORDER,
            act: (selectedSq !== -1) ? "CANCEL_SEL" : "HINT"
        });
        uiRegions.push({
            x: 4 + pwS + 4, y: pyB, w: pwS, h: PILL_H,
            label: "UNDO",
            bg: C_BAR, fg: matchHistory.length ? C_WHITE : C_GRAY,
            border: C_BORDER, act: "UNDO"
        });
    } else {
        var mW = IS_TINY ? 44 : 50;
        uiRegions.push({
            x: 4, y: pyB, w: mW, h: PILL_H,
            label: show2PMoves ? "MOV:ON" : "MOV:OF",
            bg: C_BAR, fg: show2PMoves ? C_GREEN : C_GRAY,
            border: show2PMoves ? C_GREEN : C_BORDER,
            act: "TOGGLE_2P_MOVES"
        });
        uiRegions.push({
            x: 4 + mW + 4, y: pyB, w: pwS, h: PILL_H,
            label: "UNDO",
            bg: C_BAR, fg: matchHistory.length ? C_WHITE : C_GRAY,
            border: C_BORDER, act: "UNDO"
        });
    }

    if (!is2DMode) {
        var zW = IS_TINY ? 20 : 24;
        var cW = IS_TINY ? 32 : 38;
        uiRegions.push({ x: SW - cW - zW * 2 - 12, y: pyB, w: cW, h: PILL_H, label: "CAM", bg: C_BAR, fg: C_GOLD_LT, border: C_BORDER, act: "CAM_CYCLE" });
        uiRegions.push({ x: SW - zW * 2 - 8, y: pyB, w: zW, h: PILL_H, label: "+", bg: C_BAR, fg: C_WHITE, border: C_BORDER, act: "ZOOM_IN" });
        uiRegions.push({ x: SW - zW - 4, y: pyB, w: zW, h: PILL_H, label: "-", bg: C_BAR, fg: C_WHITE, border: C_BORDER, act: "ZOOM_OUT" });
    } else {
        uiRegions.push({ x: SW - pwS - 4, y: pyB, w: pwS, h: PILL_H, label: "FLIP", bg: C_BAR, fg: C_GOLD_LT, border: C_BORDER, act: "FLIP_2D" });
    }
}

function drawMenuAndHud(sliceY, sliceEnd) {
    var i;
    if (menuOpen) {
        if (sliceY < TOP_H) {
            System.fillRect(0, 0 - sliceY, SW, TOP_H - 1, C_BAR_TOP);
            System.drawFastHLine(0, TOP_H - 1 - sliceY, SW, C_GOLD);
            System.setTextColor(C_GOLD_LT, C_BAR_TOP);
            System.drawString("ROYAL MENU", 56, (IS_TINY ? 5 : 7) - sliceY, 1);
        }
        var items = getMenuItems();
        for (i = 0; i < uiRegions.length; i++) {
            var rg = uiRegions[i];
            if (rg.y + rg.h < sliceY || rg.y >= sliceEnd) continue;
            if (rg.act === "MENU_ITEM") {
                var it = items[rg.idx];
                var foc = (menuIdx === rg.idx);
                var bg = foc ? C_CARD_SEL : C_CARD;
                System.fillRoundRect(rg.x, rg.y - sliceY, rg.w, rg.h, 5, bg);
                System.drawRoundRect(rg.x, rg.y - sliceY, rg.w, rg.h, 5, foc ? C_GOLD_LT : C_BORDER);
                System.setTextColor(foc ? C_BG : C_WHITE, bg);
                System.drawString(it.label, rg.x + 6, rg.y + (rg.h > 26 ? 4 : 2) - sliceY, 1);
                System.setTextColor(foc ? C_BAR : C_GOLD, bg);
                System.drawString(it.val, rg.x + 6, rg.y + (rg.h > 26 ? 16 : 11) - sliceY, 1);
            } else {
                System.fillRoundRect(rg.x, rg.y - sliceY, rg.w, rg.h, 3, rg.bg);
                System.drawRoundRect(rg.x, rg.y - sliceY, rg.w, rg.h, 3, rg.border);
                System.setTextColor(rg.fg, rg.bg);
                var tx0 = rg.x + Math.max(2, Math.floor((rg.w - rg.label.length * 6) / 2));
                var ty0 = rg.y + Math.floor((rg.h - 8) / 2);
                System.drawString(rg.label, tx0, ty0 - sliceY, 1);
            }
        }
        return true;
    }
    return false;
}

function drawHudOverlays(sliceY, sliceEnd) {
    var i;
    // 2. Battle Callout Banner
    if (combatAnim) {
        var bTitle = BATTLE_TITLES[combatAnim.attType] || "BATTLE!";
        var bw = bTitle.length * 6 + 16;
        var bbx = Math.floor((SW - bw) / 2), bby = VP.y + 6;
        if (bby + 18 >= sliceY && bby < sliceEnd) {
            System.fillRoundRect(bbx, bby - sliceY, bw, 16, 6, C_RED);
            System.drawRoundRect(bbx, bby - sliceY, bw, 16, 6, C_GOLD_LT);
            System.setTextColor(C_WHITE, C_RED);
            System.drawString(bTitle, bbx + 8, bby + 4 - sliceY, 1);
        }
    }

    // 3. Promotion Modal
    if (pendingPromoMoves) {
        var mW = 206, mH = 82;
        var mX = Math.floor((SW - mW) / 2), mY = Math.floor(SH / 2) - 40;
        if (mY + mH >= sliceY && mY < sliceEnd) {
            System.fillRoundRect(mX, mY - sliceY, mW, mH, 6, C_BAR_TOP);
            System.drawRoundRect(mX, mY - sliceY, mW, mH, 6, C_GOLD);
            System.setTextColor(C_GOLD_LT, C_BAR_TOP);
            System.drawString("PROMOTE PAWN", mX + 62, mY + 5 - sliceY, 1);
        }
        var pTypes = [5, 4, 3, 2];
        var pChars = ["Q", "R", "B", "N"];
        var pTileBg = System.color(126, 148, 96);
        for (i = 0; i < 4; i++) {
            var prg = uiRegions[2 + i];
            if (prg && prg.y + prg.h >= sliceY && prg.y < sliceEnd) {
                var pbg = (promoIdx === i) ? C_SQ_SEL : pTileBg;
                System.fillRoundRect(prg.x, prg.y - sliceY, prg.w, prg.h, 5, pbg);
                System.drawRoundRect(prg.x, prg.y - sliceY, prg.w, prg.h, 5, (promoIdx === i) ? C_GOLD_LT : C_BORDER);
                draw2DPiece(prg.x + Math.floor(prg.w / 2), prg.y + Math.floor(prg.h / 2) + 2, 34, turn * pTypes[i], sliceY, sliceEnd);
                if (prg.y + 10 >= sliceY && prg.y < sliceEnd) {
                    System.setTextColor(C_BAR_TOP, pbg);
                    System.drawString(pChars[i], prg.x + 3, prg.y + 2 - sliceY, 1);
                }
            }
        }
    }

    // 4. Top Status Strip
    if (sliceY < TOP_H) {
        System.fillRect(0, 0 - sliceY, SW, TOP_H - 1, C_BAR_TOP);
        System.drawFastHLine(0, TOP_H - 1 - sliceY, SW, C_BORDER);

        var stText = "";
        var stCol = C_WHITE;
        var prefix = (gameMode === "2p") ? "2P " : "";
        if (gameOver) {
            stText = gameResultText; stCol = C_GOLD_LT;
        } else if (combatAnim) {
            stText = BATTLE_TITLES[combatAnim.attType]; stCol = C_RED;
        } else if (aiThinking) {
            stText = "COM thinking..."; stCol = C_GRAY;
        } else if (gameMode === "com" && hintSAN) {
            stText = "Hint: " + hintSAN; stCol = C_CYAN;
        } else {
            var chk = isColorInCheck(turn);
            stText = prefix + (turn === 1 ? "White" : "Black") + (chk ? " CHECK!" : " turn");
            if (chk) stCol = C_RED;
        }
        if (stText.length > 18) stText = stText.substring(0, 18);
        System.setTextColor(stCol, C_BAR_TOP);
        System.drawString(stText, 47, (IS_TINY ? 5 : 7) - sliceY, 1);
    }

    // 5. Floating Touch Pills (No Softbar)
    for (i = 0; i < uiRegions.length; i++) {
        var b = uiRegions[i];
        if (b.act === "PROMO_OPT") continue;
        if (b.y + b.h >= sliceY && b.y < sliceEnd) {
            System.fillRoundRect(b.x, b.y - sliceY, b.w, b.h, 4, b.bg);
            System.drawRoundRect(b.x, b.y - sliceY, b.w, b.h, 4, b.border);
            System.setTextColor(b.fg, b.bg);
            var tx = b.x + Math.max(2, Math.floor((b.w - b.label.length * 6) / 2));
            var ty = b.y + Math.floor((b.h - 8) / 2);
            System.drawString(b.label, tx, ty - sliceY, 1);
        }
    }
}

function render3DKryonScene() {
    var sinPhi = FastMath.sin(camState.phi);
    var camDirX = FastMath.sin(camState.theta) * sinPhi;
    var camDirY = FastMath.cos(camState.phi);
    var camDirZ = FastMath.cos(camState.theta) * sinPhi;

    var shakeX = camState.shakeAmt > 0 ? (FastMath.random() - 0.5) * camState.shakeAmt : 0;
    var shakeY = camState.shakeAmt > 0 ? (FastMath.random() - 0.5) * camState.shakeAmt : 0;
    var lx = camState.lookX + shakeX;
    var ly = camState.lookY + shakeY;
    var lz = camState.lookZ;

    var camX = lx + camDirX * camState.radius;
    var camY = ly + camDirY * camState.radius;
    var camZ = lz + camDirZ * camState.radius;

    Kryon3D.setCamera(camX, camY, camZ, lx, ly, lz, 54);

    // 1. Wooden Board Base
    Kryon3D.drawCube(0, -0.20, 0, 8.70, 0.38, 8.70, 0, 0, 0, C_WOOD_TOP, true);

    // 2. 64 Board Squares (top-face only 0x10 fast path)
    var chkKingSq = isColorInCheck(turn) ? findKingSq(turn) : -1;
    var lastFrom = lastMove ? mvFrom(lastMove) : -1;
    var lastTo = lastMove ? mvTo(lastMove) : -1;
    var hFrom = (gameMode === "com" && hintMove) ? mvFrom(hintMove) : -1;
    var hTo = (gameMode === "com" && hintMove) ? mvTo(hintMove) : -1;
    var r, c, sq;

    for (r = 0; r < 8; r++) {
        for (c = 0; c < 8; c++) {
            sq = (r << 3) | c;
            var wx = c - 3.5, wz = r - 3.5;
            var isL = ((r + c) & 1) === 0;
            var col = isL ? C_SQ_LIGHT : C_SQ_DARK;
            if (sq === selectedSq) col = C_SQ_SEL;
            else if (sq === chkKingSq) col = C_SQ_CHK;
            else if (sq === lastFrom || sq === lastTo) col = isL ? C_SQ_LASTL : C_SQ_LASTD;

            Kryon3D.drawCube(wx, 0.005, wz, 1.0, 0.02, 1.0, 0, 0, 0, col, true, 0x10);

            if (sq === hFrom || sq === hTo) {
                Kryon3D.drawLine(wx - 0.46, 0.025, wz - 0.46, wx + 0.46, 0.025, wz - 0.46, C_CYAN);
                Kryon3D.drawLine(wx + 0.46, 0.025, wz - 0.46, wx + 0.46, 0.025, wz + 0.46, C_CYAN);
                Kryon3D.drawLine(wx + 0.46, 0.025, wz + 0.46, wx - 0.46, 0.025, wz + 0.46, C_CYAN);
                Kryon3D.drawLine(wx - 0.46, 0.025, wz + 0.46, wx - 0.46, 0.025, wz - 0.46, C_CYAN);
            }
            if (sq === cursorSq && isHumanTurn() && !menuOpen && !pendingPromoMoves) {
                Kryon3D.drawLine(wx - 0.44, 0.03, wz - 0.44, wx + 0.44, 0.03, wz - 0.44, C_GOLD_LT);
                Kryon3D.drawLine(wx + 0.44, 0.03, wz - 0.44, wx + 0.44, 0.03, wz + 0.44, C_GOLD_LT);
                Kryon3D.drawLine(wx + 0.44, 0.03, wz + 0.44, wx - 0.44, 0.03, wz + 0.44, C_GOLD_LT);
                Kryon3D.drawLine(wx - 0.44, 0.03, wz + 0.44, wx - 0.44, 0.03, wz - 0.44, C_GOLD_LT);
            }
        }
    }

    // 3. Legal Move Markers
    if (shouldShowLegalMoves()) {
        for (var mi = 0; mi < legalMoves.length; mi++) {
            var m = legalMoves[mi];
            if (mvFrom(m) !== selectedSq) continue;
            var toSq = mvTo(m);
            var mx = (toSq & 7) - 3.5, mz = (toSq >> 3) - 3.5;
            var msz = (mvFlags(m) & FL_CAP) ? 0.38 : 0.22;
            var indCol = (mvFlags(m) & FL_CAP) ? C_RED : C_BAR;
            Kryon3D.drawCube(mx, 0.025, mz, msz, 0.02, msz, 0, 0, 0, indCol, false, 0x10);
        }
    }

    // 4. Combat Arena Ring
    if (combatAnim) {
        var angBase = combatAnim.t * 2.5;
        for (var ai = 0; ai < 6; ai++) {
            var a0 = angBase + (ai / 6) * FastMath.TWO_PI;
            var a1 = angBase + (((ai + 1) % 6) / 6) * FastMath.TWO_PI;
            Kryon3D.drawLine(
                combatAnim.defX + FastMath.cos(a0) * 0.78, 0.04, combatAnim.defZ - FastMath.sin(a0) * 0.78,
                combatAnim.defX + FastMath.cos(a1) * 0.78, 0.04, combatAnim.defZ - FastMath.sin(a1) * 0.78,
                C_GOLD_LT
            );
        }
    }

    // 5. Chess Pieces (Static + Slide + Combat) via Native Kryon3D.drawMesh
    function drawPieceMesh(code, px, py, pz, rotY, sc, flash) {
        var tp = code > 0 ? code : -code;
        var tmpl = PIECE_TEMPLATES[tp];
        var ang = rotY + ((code > 0) ? FastMath.PI : 0);
        var cs = FastMath.cos(ang), sn = FastMath.sin(ang);
        var mat = [
            sc * cs,  0,  sc * sn, 0,
            0,        sc, 0,       0,
            -sc * sn, 0,  sc * cs, 0,
            px,       py, pz,      1
        ];
        if (flash) {
            var flCol = (Math.floor(combatAnim.t * 20) & 1) ? C_RED : C_ORANGE;
            Kryon3D.drawMesh(tmpl.verts, tmpl.fFaces, mat, flCol, true);
        } else if (code > 0) {
            Kryon3D.drawMesh(tmpl.verts, tmpl.wFaces, mat, P_COL_W[0], true);
        } else {
            Kryon3D.drawMesh(tmpl.verts, tmpl.bFaces, mat, P_COL_B[0], true);
        }
    }

    for (var sqi = 0; sqi < 64; sqi++) {
        var pc = board[sqi];
        if (pc === 0) continue;
        if (slideAnim && sqi === slideAnim.toSq) continue;
        if (combatAnim && sqi === combatAnim.toSq) continue;
        var px = (sqi & 7) - 3.5, pz = (sqi >> 3) - 3.5;
        var py = (sqi === selectedSq) ? 0.24 : 0.015;
        drawPieceMesh(pc, px, py, pz, 0, 1.0, false);
    }

    if (slideAnim) {
        var st = 1 - Math.pow(1 - slideAnim.t, 3);
        drawPieceMesh(
            slideAnim.piece,
            slideAnim.fx + (slideAnim.tx - slideAnim.fx) * st,
            FastMath.sin(slideAnim.t * FastMath.PI) * slideAnim.arcH,
            slideAnim.fz + (slideAnim.tz - slideAnim.fz) * st,
            0, 1.0, false
        );
    }

    if (combatAnim) {
        var cs2 = combatAnim, ct = cs2.t, typ = cs2.attType;
        var ax = cs2.duelX, ay = 0.02, az = cs2.duelZ, aRot = 0;
        var dx = cs2.defX, dy = 0.02, dz = cs2.defZ, dScale = 1.0, dShow = true;

        if (ct < 0.42) {
            var p1 = ct / 0.42, e1 = 1 - Math.pow(1 - p1, 3);
            if (typ === 4) {
                var pull = FastMath.sin(p1 * FastMath.PI) * 0.25;
                ax = cs2.fx + (cs2.duelX - cs2.fx) * e1 - cs2.nx * pull;
                az = cs2.fz + (cs2.duelZ - cs2.fz) * e1 - cs2.nz * pull;
            } else if (typ === 5 || typ === 2) {
                ax = cs2.fx + (cs2.duelX - cs2.fx) * e1;
                az = cs2.fz + (cs2.duelZ - cs2.fz) * e1;
                ay = FastMath.sin(p1 * FastMath.PI * 0.65) * 1.35;
            } else {
                ax = cs2.fx + (cs2.duelX - cs2.fx) * e1;
                az = cs2.fz + (cs2.duelZ - cs2.fz) * e1;
                ay = FastMath.sin(p1 * FastMath.PI) * 0.45;
            }
        } else if (ct < 1.10) {
            var cp = (ct - 0.42) / 0.68;
            var swing = FastMath.sin(cp * FastMath.PI);
            if (typ === 2) {
                ax = cs2.duelX + cs2.nx * swing * 0.72; az = cs2.duelZ + cs2.nz * swing * 0.72;
                ay = (1 - cp) * 1.25 * (1 - cp);
            } else if (typ === 3) {
                aRot = cp * FastMath.TWO_PI * 3;
                ax = cs2.duelX + cs2.nx * swing * 0.45; az = cs2.duelZ + cs2.nz * swing * 0.45;
                ay = swing * 0.5;
            } else if (typ === 5) {
                aRot = cp * FastMath.TWO_PI * 2;
                ax = cs2.duelX + cs2.nx * swing * 0.72; az = cs2.duelZ + cs2.nz * swing * 0.72;
                ay = (1 - cp) * 1.15;
            } else if (typ === 4) {
                ax = cs2.duelX + cs2.nx * swing * 0.95; az = cs2.duelZ + cs2.nz * swing * 0.95;
            } else {
                aRot = cp * FastMath.TWO_PI;
                ax = cs2.duelX + cs2.nx * swing * 0.65; az = cs2.duelZ + cs2.nz * swing * 0.65;
                ay = swing * 0.48;
            }
            dx = cs2.defX + cs2.nx * cp * 1.35;
            dz = cs2.defZ + cs2.nz * cp * 1.35;
            dy = FastMath.sin(cp * FastMath.PI * 0.85) * 1.7;
            dScale = Math.max(0.08, 1 - cp);
        } else {
            var fp = Math.min(1, (ct - 1.10) / 0.36);
            var fe = 1 - Math.pow(1 - fp, 2);
            ax = cs2.duelX + (cs2.tx - cs2.duelX) * fe;
            az = cs2.duelZ + (cs2.tz - cs2.duelZ) * fe;
            ay = FastMath.sin(fp * FastMath.PI) * 0.16;
            dShow = false;
        }

        drawPieceMesh(cs2.attPiece, ax, ay, az, aRot, 1.0, false);
        if (dShow) {
            drawPieceMesh(cs2.defPiece, dx, dy, dz, ct * 8, dScale, (ct >= 0.42 && ct < 1.10));
        }
    }

    // 6. Combat Sparks
    for (var si = 0; si < sparks.length; si++) {
        var sp = sparks[si];
        Kryon3D.drawCube(sp.x, sp.y, sp.z, 0.09, 0.09, 0.09, 0, 0, 0, sp.col, false);
    }
}

function pick3DSquareAt(tx, ty) {
    var sinPhi = FastMath.sin(camState.phi);
    var camDirX = FastMath.sin(camState.theta) * sinPhi;
    var camDirY = FastMath.cos(camState.phi);
    var camDirZ = FastMath.cos(camState.theta) * sinPhi;

    var lx = camState.lookX, ly = camState.lookY, lz = camState.lookZ;
    var cx = lx + camDirX * camState.radius;
    var cy = ly + camDirY * camState.radius;
    var cz = lz + camDirZ * camState.radius;

    var fx = lx - cx, fy = ly - cy, fz = lz - cz;
    var flen = FastMath.sqrt(fx * fx + fy * fy + fz * fz) || 1;
    fx /= flen; fy /= flen; fz /= flen;

    var rx = -fz, rz = fx;
    var rlen = FastMath.sqrt(rx * rx + rz * rz) || 1;
    rx /= rlen; rz /= rlen;

    var ux = -rz * fy;
    var uy = rz * fx - rx * fz;
    var uz = rx * fy;

    var focal = (VP.h * 0.5) / Math.tan(54 * 0.5 * FastMath.PI / 180);
    var sx = tx - (VP.x + VP.w * 0.5);
    var sy = (VP.y + VP.h * 0.5) - ty;

    var dx = sx * rx + sy * ux + focal * fx;
    var dy = sy * uy + focal * fy;
    var dz = sx * rz + sy * uz + focal * fz;

    if (dy >= -0.001) return -1;
    var t = -cy / dy;
    if (t <= 0) return -1;
    var wx = cx + t * dx;
    var wz = cz + t * dz;
    var col = Math.floor(wx + 4.0);
    var row = Math.floor(wz + 4.0);
    if (col < 0 || col >= 8 || row < 0 || row >= 8) return -1;
    return (row << 3) | col;
}

function drawSlice(sliceY, sliceEnd) {
    var i, r, c;
    if (drawMenuAndHud(sliceY, sliceEnd)) return;

    // 1. 3D or 2D Chessboard Stage
    if (!is2DMode) {
        for (i = 0; i < drawTris.length; i++) {
            var tr = drawTris[i];
            if (tr.maxY >= sliceY && tr.minY < sliceEnd) {
                System.fillTriangle(tr.x0, tr.y0 - sliceY, tr.x1, tr.y1 - sliceY, tr.x2, tr.y2 - sliceY, tr.col);
            }
        }
        for (i = 0; i < drawLines.length; i++) {
            var ln = drawLines[i];
            if (ln.maxY >= sliceY && ln.minY < sliceEnd) {
                System.drawLine(ln.x0, ln.y0 - sliceY, ln.x1, ln.y1 - sliceY, ln.col);
            }
        }
    } else {
        var shkX = (shake2DTicks > 0) ? ((shake2DTicks & 1) ? -3 : 3) : 0;
        var bx = B2D.x + shkX, by = B2D.y, sq = B2D.sq;
        var chkSq2 = isColorInCheck(turn) ? findKingSq(turn) : -1;
        var lf = lastMove ? mvFrom(lastMove) : -1;
        var lt = lastMove ? mvTo(lastMove) : -1;
        var hf2 = (gameMode === "com" && hintMove) ? mvFrom(hintMove) : -1;
        var ht2 = (gameMode === "com" && hintMove) ? mvTo(hintMove) : -1;

        if (by + B2D.size + 2 >= sliceY && by - 2 < sliceEnd) {
            System.drawRect(bx - 2, by - 2 - sliceY, B2D.size + 4, B2D.size + 4, C_WOOD_TOP);
        }

        for (var vr = 0; vr < 8; vr++) {
            var sy = by + vr * sq;
            if (sy + sq < sliceY || sy >= sliceEnd) continue;
            for (var vc = 0; vc < 8; vc++) {
                r = flipped ? 7 - vr : vr;
                c = flipped ? 7 - vc : vc;
                var sqIdx = (r << 3) | c;
                var sx = bx + vc * sq;
                var isL = ((r + c) & 1) === 0;
                var scol = isL ? C_SQ_LIGHT : C_SQ_DARK;
                if (sqIdx === selectedSq) scol = C_SQ_SEL;
                else if (sqIdx === chkSq2) scol = C_SQ_CHK;
                else if (sqIdx === lf || sqIdx === lt) scol = isL ? C_SQ_LASTL : C_SQ_LASTD;

                System.fillRect(sx, sy - sliceY, sq, sq, scol);
                if (sqIdx === hf2 || sqIdx === ht2) {
                    System.drawRect(sx, sy - sliceY, sq, sq, C_CYAN);
                    System.drawRect(sx + 1, sy + 1 - sliceY, sq - 2, sq - 2, C_CYAN);
                }
                if (sqIdx === cursorSq && isHumanTurn()) {
                    System.drawRect(sx, sy - sliceY, sq, sq, C_GOLD);
                    System.drawRect(sx + 1, sy + 1 - sliceY, sq - 2, sq - 2, C_GOLD_LT);
                }
                if (board[sqIdx] !== 0) {
                    draw2DPiece(sx + Math.floor(sq / 2), sy + Math.floor(sq / 2), sq, board[sqIdx], sliceY, sliceEnd);
                }
            }
        }

        if (shouldShowLegalMoves()) {
            for (i = 0; i < legalMoves.length; i++) {
                var mv = legalMoves[i];
                if (mvFrom(mv) !== selectedSq) continue;
                var ts = mvTo(mv);
                var tr2 = ts >> 3, tc2 = ts & 7;
                var vvr = flipped ? 7 - tr2 : tr2, vvc = flipped ? 7 - tc2 : tc2;
                var mx = bx + vvc * sq + Math.floor(sq / 2);
                var my = by + vvr * sq + Math.floor(sq / 2);
                if (my + sq >= sliceY && my - sq < sliceEnd) {
                    if (mvFlags(mv) & FL_CAP) {
                        System.drawCircle(mx, my - sliceY, Math.max(4, Math.floor(sq * 0.42)), C_RED);
                        System.drawCircle(mx, my - sliceY, Math.max(3, Math.floor(sq * 0.38)), C_RED);
                    } else {
                        System.fillCircle(mx, my - sliceY, Math.max(2, Math.floor(sq * 0.16)), C_BAR);
                    }
                }
            }
        }
    }

    drawHudOverlays(sliceY, sliceEnd);
}

function renderFrame() {
    buildUIHitRegions();

    if (!is2DMode && k3dActive) {
        Kryon3D.clear(C_BG);
        if (!menuOpen) {
            render3DKryonScene();
            Kryon3D.flush3D();
        } else {
            System.fillScreen(C_BG);
        }
        if (!drawMenuAndHud(0, SH)) {
            drawHudOverlays(0, SH);
        }
        Kryon3D.render(0, 0);
        return;
    }

    if (is2DMode && !dirty2D && shake2DTicks === 0) {
        return;
    }
    dirty2D = false;

    if (!menuOpen && !is2DMode) {
        build3DChessScene();
    }

    if (USE_SPRITE) {
        for (var s = 0; s < SLICES; s++) {
            var sliceY = s * SLICE_H;
            System.bindSprite(true);
            System.fillScreen(C_BG);
            drawSlice(sliceY, sliceY + SLICE_H);
            System.bindSprite(false);
            System.pushSprite(0, sliceY);
        }
    } else {
        System.fillScreen(C_BG);
        drawSlice(0, SH);
    }
}

// ============================================================================
// FULL TOUCH + KEYBOARD + TRACKBALL INPUT HANDLING
// ============================================================================
function pointInQuad(px, py, q) {
    var c0 = (q.x1 - q.x0) * (py - q.y0) - (q.y1 - q.y0) * (px - q.x0);
    var c1 = (q.x2 - q.x1) * (py - q.y1) - (q.y2 - q.y1) * (px - q.x1);
    var c2 = (q.x3 - q.x2) * (py - q.y2) - (q.y3 - q.y2) * (px - q.x2);
    var c3 = (q.x0 - q.x3) * (py - q.y3) - (q.y0 - q.y3) * (px - q.x3);
    return (c0 >= 0 && c1 >= 0 && c2 >= 0 && c3 >= 0) || (c0 <= 0 && c1 <= 0 && c2 <= 0 && c3 <= 0);
}

function cycleCameraPreset() {
    camPresetIdx = (camPresetIdx + 1) % 4;
    if (camPresetIdx === 0) {
        camState.userOffTheta = 0; camState.userOffPhi = 0; camState.userOffRadius = 0;
    } else if (camPresetIdx === 1) {
        camState.userOffTheta = 0; camState.userOffPhi = -0.58; camState.userOffRadius = 0.4;
    } else if (camPresetIdx === 2) {
        camState.userOffTheta = FastMath.HALF_PI * 0.75; camState.userOffPhi = 0.08; camState.userOffRadius = -0.4;
    } else {
        camState.userOffTheta = -FastMath.HALF_PI * 0.75; camState.userOffPhi = 0.08; camState.userOffRadius = -0.4;
    }
    playSfx("click");
}

function handleTap(tx, ty) {
    var i, rg;
    for (i = 0; i < uiRegions.length; i++) {
        rg = uiRegions[i];
        if (tx >= rg.x && tx <= rg.x + rg.w && ty >= rg.y && ty <= rg.y + rg.h) {
            if (rg.act === "MENU_OPEN") {
                if (!pendingPromoMoves && !combatAnim) { menuOpen = true; menuIdx = 0; playSfx("click"); }
            } else if (rg.act === "MENU_CLOSE") {
                menuOpen = false; playSfx("click");
            } else if (rg.act === "CAM_RESET") {
                camState.userOffTheta = 0; camState.userOffPhi = 0; camState.userOffRadius = 0;
                camPresetIdx = 0; menuOpen = false; playSfx("click");
            } else if (rg.act === "MENU_ITEM") {
                menuIdx = rg.idx;
                getMenuItems()[menuIdx].act();
                playSfx("click");
            } else if (rg.act === "PROMO_OPT") {
                confirmPromotion(rg.idx);
            } else if (rg.act === "TOGGLE_VIEW") {
                toggleViewMode();
                playSfx("click");
            } else if (rg.act === "HINT") {
                showHint();
            } else if (rg.act === "TOGGLE_2P_MOVES") {
                show2PMoves = !show2PMoves; playSfx("click");
            } else if (rg.act === "CANCEL_SEL") {
                selectedSq = -1; playSfx("click");
            } else if (rg.act === "UNDO") {
                undoGameMove();
            } else if (rg.act === "CAM_CYCLE") {
                cycleCameraPreset();
            } else if (rg.act === "ZOOM_IN") {
                camState.userOffRadius = Math.max(-4.2, camState.userOffRadius - 1.0);
                playSfx("click");
            } else if (rg.act === "ZOOM_OUT") {
                camState.userOffRadius = Math.min(5.5, camState.userOffRadius + 1.0);
                playSfx("click");
            } else if (rg.act === "FLIP_2D") {
                flipped = !flipped; playSfx("click");
            }
            return;
        }
    }

    if (menuOpen || pendingPromoMoves || combatAnim) return;

    if (is2DMode) {
        if (tx >= B2D.x && tx < B2D.x + B2D.size && ty >= B2D.y && ty < B2D.y + B2D.size) {
            var vc = Math.floor((tx - B2D.x) / B2D.sq);
            var vr = Math.floor((ty - B2D.y) / B2D.sq);
            var r = flipped ? 7 - vr : vr;
            var c = flipped ? 7 - vc : vc;
            cursorSq = (r << 3) | c;
            handleSquareSelect(cursorSq);
        }
    } else if (ty >= VP.y && ty < VP.y + VP.h) {
        if (k3dActive) {
            var picked = pick3DSquareAt(tx, ty);
            if (picked !== -1) {
                cursorSq = picked;
                handleSquareSelect(picked);
            }
            return;
        }
        if (sqQuads2D.length === 64) {
            for (i = 0; i < 64; i++) {
                if (pointInQuad(tx, ty, sqQuads2D[i])) {
                    cursorSq = i;
                    handleSquareSelect(i);
                    return;
                }
            }
            var bestSq = -1, bestD2 = 30 * 30;
            for (i = 0; i < 64; i++) {
                var dx = tx - sqQuads2D[i].cx, dy = ty - sqQuads2D[i].cy;
                var d2 = dx * dx + dy * dy;
                if (d2 < bestD2) { bestD2 = d2; bestSq = i; }
            }
            if (bestSq !== -1) {
                cursorSq = bestSq;
                handleSquareSelect(bestSq);
            }
        }
    }
}

var touchDown = false, touchStartX = 0, touchStartY = 0, touchLastX = 0, touchLastY = 0, touchDragged = false;
function processTouch() {
    var t = System.getTouch();
    if (t && t.touched) {
        if (!touchDown) {
            touchDown = true; touchDragged = false;
            touchStartX = t.x; touchStartY = t.y;
            touchLastX = t.x; touchLastY = t.y;
        } else {
            var dx = t.x - touchLastX, dy = t.y - touchLastY;
            touchLastX = t.x; touchLastY = t.y;
            if (!menuOpen && !is2DMode && !pendingPromoMoves && !combatAnim) {
                if (Math.abs(t.x - touchStartX) > 9 || Math.abs(t.y - touchStartY) > 9) touchDragged = true;
                if (touchDragged) {
                    camState.userOffTheta -= dx * 0.015;
                    camState.userOffPhi = FastMath.clamp(camState.userOffPhi - dy * 0.012, -0.55, 0.42);
                }
            }
        }
    } else if (touchDown) {
        if (!touchDragged) {
            handleTap(touchLastX, touchLastY);
            dirty2D = true;
        }
        touchDown = false;
    }
}

function moveCursorByDir(dir) {
    var r = cursorSq >> 3, c = cursorSq & 7;
    var dr = 0, dc = 0;
    if (is2DMode) {
        var f = flipped ? -1 : 1;
        if (dir === "UP") dr = -f;
        else if (dir === "DOWN") dr = f;
        else if (dir === "LEFT") dc = -f;
        else if (dir === "RIGHT") dc = f;
    } else {
        var q = ((Math.round(camState.theta / FastMath.HALF_PI) % 4) + 4) % 4;
        var tbl = [
            { UP: [-1, 0], DOWN: [1, 0], LEFT: [0, -1], RIGHT: [0, 1] },
            { UP: [0, -1], DOWN: [0, 1], LEFT: [1, 0], RIGHT: [-1, 0] },
            { UP: [1, 0], DOWN: [-1, 0], LEFT: [0, 1], RIGHT: [0, -1] },
            { UP: [0, 1], DOWN: [0, -1], LEFT: [-1, 0], RIGHT: [1, 0] }
        ][q];
        dr = tbl[dir][0]; dc = tbl[dir][1];
    }
    r = Math.max(0, Math.min(7, r + dr));
    c = Math.max(0, Math.min(7, c + dc));
    cursorSq = (r << 3) | c;
}

var tbAccX = 0, tbAccY = 0;
function processTrackball() {
    if (!HAS_TB) return;
    var d = Trackball.getDelta();
    if (d) {
        tbAccX += d.dx; tbAccY += d.dy;
        if (Math.abs(tbAccX) >= 3 || Math.abs(tbAccY) >= 3) {
            dirty2D = true;
            var dir = null;
            if (Math.abs(tbAccX) >= Math.abs(tbAccY)) dir = tbAccX > 0 ? "RIGHT" : "LEFT";
            else dir = tbAccY > 0 ? "DOWN" : "UP";
            tbAccX = 0; tbAccY = 0;

            if (menuOpen) {
                if (dir === "RIGHT") menuIdx = (menuIdx + 1) % 10;
                else if (dir === "LEFT") menuIdx = (menuIdx + 9) % 10;
                else if (dir === "DOWN") menuIdx = (menuIdx + 2 < 10) ? (menuIdx + 2) : (menuIdx % 2);
                else if (dir === "UP") menuIdx = (menuIdx >= 2) ? (menuIdx - 2) : (8 + (menuIdx % 2));
            } else if (pendingPromoMoves) {
                if (dir === "LEFT") promoIdx = (promoIdx + 3) % 4;
                else if (dir === "RIGHT") promoIdx = (promoIdx + 1) % 4;
            } else {
                moveCursorByDir(dir);
            }
        }
    }
    if (Trackball.isClicked()) {
        dirty2D = true;
        if (menuOpen) {
            getMenuItems()[menuIdx].act();
            playSfx("click");
        } else if (pendingPromoMoves) {
            confirmPromotion(promoIdx);
        } else {
            handleSquareSelect(cursorSq);
        }
    }
}

function processKeyboard() {
    if (!HAS_KBD) return;
    while (true) {
        var ev = Keyboard.getEvent();
        if (!ev) break;
        dirty2D = true;
        var nm = ev.name || "", ch = ev.char || "";

        if (nm === "ESC" || ch === "\x1b" || ch === "m" || ch === "M") {
            if (!pendingPromoMoves && !combatAnim) {
                menuOpen = !menuOpen;
                if (menuOpen) menuIdx = 0;
                playSfx("click");
            }
            continue;
        }

        if (menuOpen) {
            if (nm === "RIGHT" || ch === "d") menuIdx = (menuIdx + 1) % 10;
            else if (nm === "LEFT" || ch === "a") menuIdx = (menuIdx + 9) % 10;
            else if (nm === "DOWN" || ch === "s") menuIdx = (menuIdx + 2 < 10) ? (menuIdx + 2) : (menuIdx % 2);
            else if (nm === "UP" || ch === "w") menuIdx = (menuIdx >= 2) ? (menuIdx - 2) : (8 + (menuIdx % 2));
            else if (nm === "ENTER" || ch === "\n" || nm === "SPACE" || ch === " " || ch === "5") {
                getMenuItems()[menuIdx].act();
                playSfx("click");
            } else if (nm === "BACKSPACE" || ch === "\b") {
                menuOpen = false;
            } else if (ch === "q" || ch === "Q") {
                appRunning = false;
                return;
            }
            continue;
        }

        if (pendingPromoMoves) {
            if (nm === "LEFT" || ch === "a") promoIdx = (promoIdx + 3) % 4;
            else if (nm === "RIGHT" || ch === "d") promoIdx = (promoIdx + 1) % 4;
            else if (nm === "ENTER" || ch === "\n" || ch === "5") confirmPromotion(promoIdx);
            continue;
        }

        if (nm === "UP" || ch === "w") moveCursorByDir("UP");
        else if (nm === "DOWN" || ch === "s") moveCursorByDir("DOWN");
        else if (nm === "LEFT" || ch === "a") moveCursorByDir("LEFT");
        else if (nm === "RIGHT" || ch === "d") moveCursorByDir("RIGHT");
        else if (nm === "ENTER" || ch === "\n" || nm === "SPACE" || ch === " " || ch === "5") handleSquareSelect(cursorSq);
        else if (ch === "h" || ch === "H" || ch === "*") showHint();
        else if (ch === "g" || ch === "G") {
            if (gameMode === "2p") { show2PMoves = !show2PMoves; playSfx("click"); }
        }
        else if (ch === "#" || ch === "u" || ch === "U" || nm === "BACKSPACE" || ch === "\b") undoGameMove();
        else if (ch === "0" || ch === "v" || ch === "V") {
            toggleViewMode();
            playSfx("click");
        }
        else if (ch === "1") camState.userOffTheta -= 0.35;
        else if (ch === "3") camState.userOffTheta += 0.35;
        else if (ch === "7") camState.userOffRadius = Math.max(-4.2, camState.userOffRadius - 0.8);
        else if (ch === "9") camState.userOffRadius = Math.min(5.5, camState.userOffRadius + 0.8);
        else if (ch === "r" || ch === "R") {
            camState.userOffTheta = 0; camState.userOffPhi = 0; camState.userOffRadius = 0;
        }
    }
}

// ============================================================================
// MAIN LOOP
// ============================================================================
startNewGame();
var dt = 0.032;

while (appRunning) {
    var frameStartMs = (typeof System.millis === "function") ? System.millis() : 0;
    processTouch();
    processTrackball();
    processKeyboard();
    if (!appRunning) break;

    if (shake2DTicks > 0) {
        shake2DTicks--;
        dirty2D = true;
    }

    if (aiThinking && !combatAnim && !slideAnim && !menuOpen) {
        if (aiDelayTicks > 0) {
            aiDelayTicks--;
        } else {
            dirty2D = true;
            renderFrame();
            var aiMv = chooseBestMove(aiDepth, true);
            aiThinking = false;
            dirty2D = true;
            if (aiMv) executeGameMove(aiMv);
        }
    }

    if (slideAnim) {
        slideAnim.t += dt * 2.8;
        if (slideAnim.t >= 1.0) {
            var chkS = slideAnim.inChk;
            slideAnim = null;
            finishMoveFlow(chkS);
        }
    }

    if (combatAnim) {
        combatAnim.t += dt;
        if (combatAnim.t < 0.42) combatAnim.camTheta += dt * 0.35;
        if (combatAnim.t >= 0.42 && !combatAnim.clashed) {
            combatAnim.clashed = true;
            playSfx("fight");
            camState.shakeAmt = (combatAnim.attType === 5 || combatAnim.attType === 4 || combatAnim.attType === 2) ? 0.24 : 0.14;
            var cnt = (combatAnim.attType === 5 || combatAnim.attType === 2) ? 20 : 14;
            var sCol1 = (combatAnim.attType === 3) ? C_CYAN : C_GOLD_LT;
            var sCol2 = (combatAnim.attType === 5) ? C_RED : C_ORANGE;
            for (var si = 0; si < cnt; si++) {
                var ang = FastMath.random() * FastMath.TWO_PI;
                var spd = 1.8 + FastMath.random() * 2.8;
                sparks.push({
                    x: combatAnim.defX, y: 0.55, z: combatAnim.defZ,
                    vx: FastMath.cos(ang) * spd,
                    vy: 1.8 + FastMath.random() * 2.8,
                    vz: FastMath.sin(ang) * spd,
                    life: 0, maxLife: 0.52,
                    col: (si & 1) ? sCol1 : sCol2
                });
            }
        }
        if (combatAnim.t >= 1.48) {
            var chkC = combatAnim.inChk;
            combatAnim = null;
            finishMoveFlow(chkC);
        }
    }

    for (var pi2 = sparks.length - 1; pi2 >= 0; pi2--) {
        var sp = sparks[pi2];
        sp.life += dt;
        if (sp.life >= sp.maxLife) {
            sparks.splice(pi2, 1);
        } else {
            sp.vy -= 9.5 * dt;
            sp.x += sp.vx * dt;
            sp.y = Math.max(0.03, sp.y + sp.vy * dt);
            sp.z += sp.vz * dt;
        }
    }

    if (!menuOpen && !is2DMode) {
        updateSmartCamera();
    }

    renderFrame();
    if (typeof System.millis === "function") {
        var elapsedMs = System.millis() - frameStartMs;
        var targetMs = is2DMode ? 16 : 20;
        var waitMs = targetMs - elapsedMs;
        System.delay(waitMs > 1 ? waitMs : 1);
    } else {
        System.delay(16);
    }
}

if (k3dActive && HAS_K3D) {
    Kryon3D.end();
}
if (USE_SPRITE) {
    System.deleteSprite();
}