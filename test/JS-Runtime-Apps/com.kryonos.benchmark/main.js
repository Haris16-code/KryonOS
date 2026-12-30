// KryonOS Hardware Benchmark Suite - Duktape JS Edition
// Interactive Menu + FastMath + 2D DMA + 3D Cube + Multi-Cube + Complex 3D Scene (Knot + Orbiting Octahedrons)

(function () {
    var FM = (typeof FastMath !== "undefined") ? FastMath : Math;

    var C_BLACK   = 0x0000;
    var C_WHITE   = 0xFFFF;
    var C_GRAY    = 0x7BEF;
    var C_DARK    = 0x2104;
    var C_CARD    = 0x18C3;
    var C_BORDER  = 0x39E7;
    var C_GREEN   = 0x07E0;
    var C_BTN_GRN = 0x2664;
    var C_BTN_BLU = 0x1B3F;
    var C_RED     = 0xF800;
    var C_CYAN    = 0x07FF;
    var C_YELLOW  = 0xFFE0;
    var C_ORANGE  = 0xFD20;

    var ST_MENU    = 0;
    var ST_RESULTS = 1;

    var SW = System.screenWidth() || 320;
    var SH = System.screenHeight() || 240;

    var scoreMath    = 0;
    var score2D      = 0;
    var scoreCube    = 0;
    var scoreMulti   = 0;
    var scoreComplex = 0;
    var fpsCube      = 0;
    var fpsMulti     = 0;
    var fpsComplex   = 0;

    var CUBE_VERTS = [
        [-1.0, -1.0, -1.0], [ 1.0, -1.0, -1.0],
        [ 1.0,  1.0, -1.0], [-1.0,  1.0, -1.0],
        [-1.0, -1.0,  1.0], [ 1.0, -1.0,  1.0],
        [ 1.0,  1.0,  1.0], [-1.0,  1.0,  1.0]
    ];

    var CUBE_FACES = [
        [0, 1, 2, 3], [5, 4, 7, 6], [4, 0, 3, 7],
        [1, 5, 6, 2], [3, 2, 6, 7], [4, 5, 1, 0]
    ];

    var FACE_COLORS = [0xF800, 0x07E0, 0x001F, 0xFFE0, 0x07FF, 0xF81F];

    var rv = [
        [0,0,0], [0,0,0], [0,0,0], [0,0,0],
        [0,0,0], [0,0,0], [0,0,0], [0,0,0]
    ];

    function hit(tx, ty, x, y, w, h) {
        return (tx >= x && tx <= x + w && ty >= y && ty <= y + h);
    }

    function drawHeader(title) {
        System.fillRect(0, 0, SW, 30, C_CARD);
        System.setTextColor(C_WHITE, C_CARD);
        System.drawString(title, 10, 7, 2);
        System.fillRoundRect(SW - 36, 3, 32, 24, 4, C_RED);
        System.setTextColor(C_WHITE, C_RED);
        System.drawString("X", SW - 24, 7, 2);
    }

    function drawBtn(x, y, w, h, lbl, bg, border) {
        System.fillRoundRect(x, y, w, h, 5, bg);
        System.drawRoundRect(x, y, w, h, 5, border);
        System.setTextColor(C_WHITE, bg);
        System.drawString(lbl, x + 10, y + ((h - 14) >> 1), 2);
    }

    function drawSolidCube(cx, cy, cz, scale, rx, ry, rz, camZ) {
        Kryon3D.drawCube(cx, cy, cz, scale * 2.0, scale * 2.0, scale * 2.0, rx, ry, rz, 0x07FF, true);
    }

    function runMathBench() {
        System.fillScreen(C_BLACK);
        drawHeader("1/4: FastMath FPU");
        System.setTextColor(C_WHITE, C_BLACK);
        System.drawString("Running 50,000 trig/sqrt...", 10, 50, 2);

        var start = System.millis();
        var sum = 0.0;
        for (var i = 0; i < 50000; i++) {
            var x = i * 0.01;
            sum += (FM.sin(x) * FM.cos(x)) + FM.sqrt(i);
            if ((i & 4095) === 4095) System.delay(0);
        }

        var dur = System.millis() - start;
        if (dur <= 0) dur = 1;
        scoreMath = (1000000 / dur) | 0;

        System.fillScreen(C_BLACK);
        drawHeader("1/4: FastMath FPU");
        System.setTextColor(C_WHITE, C_BLACK);
        System.drawString("Time: " + dur + "ms", 10, 80, 2);
        System.drawString("Score: " + scoreMath, 10, 104, 2);
        System.delay(800);
    }

    function run2DBench() {
        System.fillScreen(C_BLACK);
        drawHeader("2/4: 2D DMA Fill");
        var start = System.millis();
        for (var i = 0; i < 2000; i++) {
            var x = (Math.random() * SW) | 0;
            var y = (30 + Math.random() * (SH - 30)) | 0;
            var w = (10 + Math.random() * 50) | 0;
            var h = (10 + Math.random() * 50) | 0;
            System.fillRect(x, y, w, h, (Math.random() * 65535) | 0);
            if ((i & 255) === 255) System.delay(0);
        }
        var dur = System.millis() - start;
        if (dur <= 0) dur = 1;
        score2D = (1000000 / dur) | 0;

        System.fillScreen(C_BLACK);
        drawHeader("2/4: 2D DMA Fill");
        System.setTextColor(C_WHITE, C_BLACK);
        System.drawString("Time: " + dur + "ms", 10, 80, 2);
        System.drawString("Score: " + score2D, 10, 104, 2);
        System.delay(800);
    }

    function runSingleCubeBench() {
        System.fillScreen(C_BLACK);
        drawHeader("3/4: Solid 3D Cube");
        if (!Kryon3D.begin(160, 160, 16)) {
            System.setTextColor(C_RED, C_BLACK);
            System.drawString("begin3D failed!", 10, 60, 2);
            System.delay(1200);
            return;
        }
        Kryon3D.enableZBuffer(true);
        Kryon3D.setCamera(0.0, 0.0, -4.0, 0.0, 0.0, 0.0, 60.0);
        var dx = ((SW - 160) / 2) | 0;
        var dy = (38 + (SH - 38 - 160) / 2) | 0;

        var start = System.millis();
        var a = 0.0;
        for (var f = 0; f < 150; f++) {
            Kryon3D.clear(0x0841);
            a += 0.08;
            drawSolidCube(0.0, 0.0, 0.0, 1.0, a * 0.7, a, a * 0.35, -4.0);
            Kryon3D.render(dx, dy);
            System.delay(0);
        }
        var dur = System.millis() - start;
        if (dur <= 0) dur = 1;
        Kryon3D.end();

        fpsCube = ((1000 * 150) / dur) | 0;
        scoreCube = fpsCube * 150;

        System.fillScreen(C_BLACK);
        drawHeader("3/4: Solid 3D Cube");
        System.setTextColor(C_WHITE, C_BLACK);
        System.drawString("Avg FPS: " + fpsCube, 10, 80, 2);
        System.drawString("Score: " + scoreCube, 10, 104, 2);
        System.delay(800);
    }

    function runMultiCubeBench() {
        System.fillScreen(C_BLACK);
        drawHeader("4/4: Multi-Cube (9x)");
        if (!Kryon3D.begin(160, 160, 16)) {
            System.setTextColor(C_RED, C_BLACK);
            System.drawString("begin3D failed!", 10, 60, 2);
            System.delay(1200);
            return;
        }
        Kryon3D.setCamera(0.0, 0.0, -4.8, 0.0, 0.0, 0.0, 60.0);
        var dx = ((SW - 160) / 2) | 0;
        var dy = (38 + (SH - 38 - 160) / 2) | 0;

        var start = System.millis();
        var a = 0.0;
        for (var f = 0; f < 150; f++) {
            Kryon3D.clear(0x0841);
            a += 0.10;
            for (var cx = -1; cx <= 1; cx++) {
                for (var cy = -1; cy <= 1; cy++) {
                    drawSolidCube(cx * 1.25, cy * 1.25, 0.0, 0.42,
                                  a * 0.7, a, a * 0.35, -4.8);
                }
            }
            Kryon3D.render(dx, dy);
            System.delay(0);
        }
        var dur = System.millis() - start;
        if (dur <= 0) dur = 1;
        Kryon3D.end();

        fpsMulti = ((1000 * 150) / dur) | 0;
        scoreMulti = fpsMulti * 150;

        System.fillScreen(C_BLACK);
        drawHeader("4/5: Multi-Cube (9x)");
        System.setTextColor(C_WHITE, C_BLACK);
        System.drawString("Avg FPS: " + fpsMulti, 10, 80, 2);
        System.drawString("Score: " + scoreMulti, 10, 104, 2);
        System.delay(800);
    }

    // =========================================================================
    // 5/5: Complex 3D Scene (Z-Sorted Trefoil Torus Knot + Orbiting Octahedrons)
    // =========================================================================
    var KNOT_U = 24;
    var KNOT_V = 8;
    var TWO_PI = 6.2831853;
    var OCT_VERTS = [
        [0, 1, 0], [1, 0, 0], [0, 0, 1], [-1, 0, 0], [0, 0, -1], [0, -1, 0]
    ];
    var OCT_FACES = [
        [0, 1, 2], [0, 2, 3], [0, 3, 4], [0, 4, 1],
        [5, 2, 1], [5, 3, 2], [5, 4, 3], [5, 1, 4]
    ];

    function runComplex3DBench() {
        System.fillScreen(C_BLACK);
        drawHeader("5/5: Complex 3D Scene");
        if (!Kryon3D.begin(180, 180, 16)) {
            System.setTextColor(C_RED, C_BLACK);
            System.drawString("begin3D failed!", 10, 60, 2);
            System.delay(1200);
            return;
        }
        var camZ = -5.6;
        Kryon3D.setCamera(0.0, 0.0, camZ, 0.0, 0.0, 0.0, 58.0);
        var dx = ((SW - 180) / 2) | 0;
        var dy = (34 + (SH - 34 - 180) / 2) | 0;

        // Build Trefoil Torus Knot mesh once
        var totalV = KNOT_U * KNOT_V;
        var kX = new Array(totalV), kY = new Array(totalV), kZ = new Array(totalV);
        var rX = new Array(totalV), rY = new Array(totalV), rZ = new Array(totalV);
        var prevNx = 0.0, prevNy = 0.0, prevNz = 1.0;

        for (var i = 0; i < KNOT_U; i++) {
            var u = (i / KNOT_U) * TWO_PI;
            var u2 = u + 0.02;
            var cx = 0.50 * (FM.sin(u) + 2.0 * FM.sin(2.0 * u));
            var cy = 0.50 * (FM.cos(u) - 2.0 * FM.cos(2.0 * u));
            var cz = -0.78 * FM.sin(3.0 * u);

            var tx = 0.50 * (FM.sin(u2) + 2.0 * FM.sin(2.0 * u2)) - cx;
            var ty = 0.50 * (FM.cos(u2) - 2.0 * FM.cos(2.0 * u2)) - cy;
            var tz = -0.78 * FM.sin(3.0 * u2) - cz;
            var tLen = FM.sqrt(tx * tx + ty * ty + tz * tz) || 1.0;
            tx /= tLen; ty /= tLen; tz /= tLen;

            var nx, ny, nz;
            if (i === 0) {
                var ax = (tz > 0.9 || tz < -0.9) ? 1.0 : 0.0;
                var az = (ax === 1.0) ? 0.0 : 1.0;
                nx = ty * az; ny = tz * ax - tx * az; nz = -ty * ax;
            } else {
                var dot = prevNx * tx + prevNy * ty + prevNz * tz;
                nx = prevNx - dot * tx; ny = prevNy - dot * ty; nz = prevNz - dot * tz;
            }
            var nLen = FM.sqrt(nx * nx + ny * ny + nz * nz) || 1.0;
            nx /= nLen; ny /= nLen; nz /= nLen;
            var bx = ty * nz - tz * ny, by = tz * nx - tx * nz, bz = tx * ny - ty * nx;
            prevNx = nx; prevNy = ny; prevNz = nz;

            for (var j = 0; j < KNOT_V; j++) {
                var v = (j / KNOT_V) * TWO_PI;
                var cv = FM.cos(v), sv = FM.sin(v);
                var idx = i * KNOT_V + j;
                kX[idx] = cx + 0.25 * (cv * nx + sv * bx);
                kY[idx] = cy + 0.25 * (cv * ny + sv * by);
                kZ[idx] = cz + 0.25 * (cv * nz + sv * bz);
            }
        }

        var ringR = new Array(KNOT_U), ringG = new Array(KNOT_U), ringB = new Array(KNOT_U);
        for (var ri = 0; ri < KNOT_U; ri++) {
            var ang = ri * (TWO_PI / KNOT_U);
            ringR[ri] = 128.0 + 127.0 * FM.sin(ang);
            ringG[ri] = 128.0 + 127.0 * FM.sin(ang + 2.0944);
            ringB[ri] = 128.0 + 127.0 * FM.sin(ang + 4.1888);
        }

        var lx = 0.45, ly = -0.65, lz = -0.60;
        var tris = [];
        var start = System.millis();
        var a = 0.0;

        for (var f = 0; f < 60; f++) {
            a += 0.08;
            var crx = FM.cos(a * 0.65), srx = FM.sin(a * 0.65);
            var cry = FM.cos(a),        sry = FM.sin(a);

            for (var vi = 0; vi < totalV; vi++) {
                var x = kX[vi], y = kY[vi], z = kZ[vi];
                var y1 = y * crx - z * srx, z1 = y * srx + z * crx;
                rX[vi] = x * cry + z1 * sry;
                rY[vi] = y1;
                rZ[vi] = -x * sry + z1 * cry;
            }

            tris.length = 0;
            for (var ki = 0; ki < KNOT_U; ki++) {
                var kiNext = (ki + 1) % KNOT_U;
                var bR = ringR[ki], bG = ringG[ki], bB = ringB[ki];
                for (var kj = 0; kj < KNOT_V; kj++) {
                    var kjNext = (kj + 1) % KNOT_V;
                    var i00 = ki * KNOT_V + kj, i10 = kiNext * KNOT_V + kj;
                    var i11 = kiNext * KNOT_V + kjNext, i01 = ki * KNOT_V + kjNext;

                    var p00x = rX[i00], p00y = rY[i00], p00z = rZ[i00];
                    var p10x = rX[i10], p10y = rY[i10], p10z = rZ[i10];
                    var p11x = rX[i11], p11y = rY[i11], p11z = rZ[i11];
                    var p01x = rX[i01], p01y = rY[i01], p01z = rZ[i01];

                    var nx = (p10y - p00y) * (p11z - p00z) - (p10z - p00z) * (p11y - p00y);
                    var ny = (p10z - p00z) * (p11x - p00x) - (p10x - p00x) * (p11z - p00z);
                    var nz = (p10x - p00x) * (p11y - p00y) - (p10y - p00y) * (p11x - p00x);
                    var vrx = -p00x, vry = -p00y, vrz = camZ - p00z;
                    if (nx * vrx + ny * vry + nz * vrz <= 0.0) continue;

                    var nLen = FM.sqrt(nx * nx + ny * ny + nz * nz);
                    if (nLen < 1e-6) continue;
                    nx /= nLen; ny /= nLen; nz /= nLen;
                    var ndotl = nx * lx + ny * ly + nz * lz;
                    if (ndotl < 0.0) ndotl = 0.0;
                    var shade = 0.22 + 0.78 * ndotl;

                    var r = (bR * shade) | 0, g = (bG * shade) | 0, b = (bB * shade) | 0;
                    if (r > 255) r = 255; if (g > 255) g = 255; if (b > 255) b = 255;
                    var col = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
                    var az = (p00z + p10z + p11z + p01z) * 0.25;

                    tris.push({ x0: p00x, y0: p00y, z0: p00z, x1: p10x, y1: p10y, z1: p10z, x2: p11x, y2: p11y, z2: p11z, z: az, c: col });
                    tris.push({ x0: p00x, y0: p00y, z0: p00z, x1: p11x, y1: p11y, z1: p11z, x2: p01x, y2: p01y, z2: p01z, z: az, c: col });
                }
            }

            // 3 Orbiting 3D Octahedrons around the knot
            for (var oi = 0; oi < 3; oi++) {
                var oAng = a * 1.4 + oi * 2.0944;
                var ox = FM.cos(oAng) * 2.15, oy = FM.sin(oAng * 1.3) * 0.85, oz = FM.sin(oAng) * 2.15;
                var ov = [];
                var oc = FM.cos(a * 2.0), os = FM.sin(a * 2.0);
                for (var ovi = 0; ovi < 6; ovi++) {
                    var vx0 = OCT_VERTS[ovi][0] * 0.36, vy0 = OCT_VERTS[ovi][1] * 0.36, vz0 = OCT_VERTS[ovi][2] * 0.36;
                    ov.push([ox + vx0 * oc - vz0 * os, oy + vy0, oz + vx0 * os + vz0 * oc]);
                }
                for (var ofi = 0; ofi < 8; ofi++) {
                    var v0 = ov[OCT_FACES[ofi][0]], v1 = ov[OCT_FACES[ofi][1]], v2 = ov[OCT_FACES[ofi][2]];
                    var fnx = (v1[1] - v0[1]) * (v2[2] - v0[2]) - (v1[2] - v0[2]) * (v2[1] - v0[1]);
                    var fny = (v1[2] - v0[2]) * (v2[0] - v0[0]) - (v1[0] - v0[0]) * (v2[2] - v0[2]);
                    var fnz = (v1[0] - v0[0]) * (v2[1] - v0[1]) - (v1[1] - v0[1]) * (v2[0] - v0[0]);
                    if (fnx * (-v0[0]) + fny * (-v0[1]) + fnz * (camZ - v0[2]) <= 0.0) continue;
                    var fl = FM.sqrt(fnx * fnx + fny * fny + fnz * fnz) || 1.0;
                    var fd = (fnx * lx + fny * ly + fnz * lz) / fl;
                    if (fd < 0.0) fd = 0.0;
                    var sh2 = 0.25 + 0.75 * fd;
                    var cr = (255 * sh2) | 0, cg = (210 * sh2) | 0, cb = (60 * sh2) | 0;
                    var oCol = ((cr & 0xF8) << 8) | ((cg & 0xFC) << 3) | (cb >> 3);
                    tris.push({ x0: v0[0], y0: v0[1], z0: v0[2], x1: v1[0], y1: v1[1], z1: v1[2], x2: v2[0], y2: v2[1], z2: v2[2], z: (v0[2] + v1[2] + v2[2]) / 3.0, c: oCol });
                }
            }

            Kryon3D.clear(0x0841);
            for (var ti = 0; ti < tris.length; ti++) {
                var tr = tris[ti];
                Kryon3D.fillTriangle(tr.x0, tr.y0, tr.z0, tr.x1, tr.y1, tr.z1, tr.x2, tr.y2, tr.z2, tr.c, false);
            }
            Kryon3D.render(dx, dy);
            System.delay(0);
        }

        var dur = System.millis() - start;
        if (dur <= 0) dur = 1;
        Kryon3D.end();

        fpsComplex = ((1000 * 60) / dur) | 0;
        scoreComplex = fpsComplex * 200;

        System.fillScreen(C_BLACK);
        drawHeader("5/5: Complex 3D Scene");
        System.setTextColor(C_WHITE, C_BLACK);
        System.drawString("Avg FPS: " + fpsComplex, 10, 80, 2);
        System.drawString("Score: " + scoreComplex, 10, 104, 2);
        System.delay(800);
    }

    function drawMenu() {
        System.fillScreen(C_BLACK);
        drawHeader("KryonBench 3D (JS)");

        var bw = SW - 32;
        drawBtn(16, 34,  bw, 24, "RUN ALL BENCHMARKS",       C_BTN_GRN, C_WHITE);
        drawBtn(16, 62,  bw, 22, "1. FastMath FPU",          C_CARD,    C_CYAN);
        drawBtn(16, 88,  bw, 22, "2. 2D DMA Fill",           C_CARD,    C_GREEN);
        drawBtn(16, 114, bw, 22, "3. Solid 3D Cube",         C_CARD,    C_ORANGE);
        drawBtn(16, 140, bw, 22, "4. Multi-Cube (9x)",       C_CARD,    C_RED);
        drawBtn(16, 166, bw, 22, "5. Complex 3D (Knot+Orbs)",C_CARD,    0xF81F);
        drawBtn(16, 194, bw, 26, "VIEW RESULTS",             C_BTN_BLU, C_WHITE);
    }

    function drawResults() {
        System.fillScreen(C_BLACK);
        drawHeader("JS Benchmark Results");

        var total = scoreMath + score2D + scoreCube + scoreMulti + scoreComplex;
        console.log("[KryonBench] FastMath " + scoreMath + ", 2D " + score2D + ", cube " + scoreCube +
                    ", cubes " + scoreMulti + ", scene " + scoreComplex + ", total " + total +
                    " (" + System.screenWidth() + "x" + System.screenHeight() + ")");

        System.setTextColor(C_CYAN, C_BLACK);
        System.drawString("FastMath FPU:", 12, 38, 2);
        System.drawString("" + scoreMath, 168, 38, 2);

        System.setTextColor(C_GREEN, C_BLACK);
        System.drawString("2D Graphics:", 12, 60, 2);
        System.drawString("" + score2D, 168, 60, 2);

        System.setTextColor(C_ORANGE, C_BLACK);
        System.drawString("Solid 3D Cube:", 12, 82, 2);
        System.drawString(scoreCube + " (" + fpsCube + "fps)", 168, 82, 2);

        System.setTextColor(C_RED, C_BLACK);
        System.drawString("Multi-Cube 9x:", 12, 104, 2);
        System.drawString(scoreMulti + " (" + fpsMulti + "fps)", 168, 104, 2);

        System.setTextColor(0xF81F, C_BLACK);
        System.drawString("Complex 3D:", 12, 126, 2);
        System.drawString(scoreComplex + " (" + fpsComplex + "fps)", 168, 126, 2);

        System.drawFastHLine(12, 152, SW - 24, C_WHITE);

        System.setTextColor(C_YELLOW, C_BLACK);
        System.drawString("TOTAL SCORE:", 12, 160, 2);
        System.drawString("" + total, 168, 160, 2);

        drawBtn(16, SH - 38, SW - 32, 28, "BACK TO MENU", C_BTN_BLU, C_WHITE);
    }

    var uiState = ST_MENU;
    var redraw = true;
    var wasTouched = false;

    while (true) {
        if (redraw) {
            if (uiState === ST_MENU) drawMenu();
            else drawResults();
            redraw = false;
        }

        var t = System.getTouch();
        var touched = !!(t && t.touched);
        var tap = (touched && !wasTouched);
        wasTouched = touched;

        if (typeof Keyboard !== "undefined" && Keyboard.hasKey && Keyboard.hasKey()) {
            var k = Keyboard.getKey();
            if (k === 'q' || k === 'Q' || k === 27) break;
        }

        if (tap) {
            var tx = t.x, ty = t.y;
            if (tx >= SW - 36 && ty <= 30) break;

            var bw = SW - 32;
            if (uiState === ST_MENU) {
                if (hit(tx, ty, 16, 34, bw, 24)) {
                    runMathBench(); run2DBench(); runSingleCubeBench(); runMultiCubeBench(); runComplex3DBench();
                    uiState = ST_RESULTS; redraw = true;
                } else if (hit(tx, ty, 16, 62, bw, 22)) {
                    runMathBench(); redraw = true;
                } else if (hit(tx, ty, 16, 88, bw, 22)) {
                    run2DBench(); redraw = true;
                } else if (hit(tx, ty, 16, 114, bw, 22)) {
                    runSingleCubeBench(); redraw = true;
                } else if (hit(tx, ty, 16, 140, bw, 22)) {
                    runMultiCubeBench(); redraw = true;
                } else if (hit(tx, ty, 16, 166, bw, 22)) {
                    runComplex3DBench(); redraw = true;
                } else if (hit(tx, ty, 16, 194, bw, 26)) {
                    uiState = ST_RESULTS; redraw = true;
                }
            } else if (uiState === ST_RESULTS) {
                if (hit(tx, ty, 16, SH - 38, bw, 28)) {
                    uiState = ST_MENU; redraw = true;
                }
            }
        }
        System.delay(20);
    }
})();
