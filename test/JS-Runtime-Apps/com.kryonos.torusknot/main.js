// True 3D Rotating Trefoil Torus Knot (Cached Mesh + Z-Buffer + UV Texture + Point Light)
// Duktape JS Edition using Upgraded Kryon3D Engine

(function () {
    var FM = (typeof FastMath !== "undefined") ? FastMath : Math;

    var TFT_BLACK  = 0x0000;
    var TFT_WHITE  = 0xFFFF;
    var TFT_CYAN   = 0x07FF;
    var TFT_GREEN  = 0x07E0;
    var TFT_RED    = 0xF800;
    var TFT_DARKBG = 0x0841;

    var U_STEPS = 48;
    var V_STEPS = 10;
    var TOTAL_V = U_STEPS * V_STEPS;
    var TOTAL_IDX = U_STEPS * V_STEPS * 6;
    var TWO_PI  = 6.2831853;

    var sw = System.screenWidth() || 320;
    var sh = System.screenHeight() || 240;
    var hudH = 34;
    var viewH = sh - hudH;

    var verts = new Float32Array(TOTAL_V * 3);
    var uvs   = new Float32Array(TOTAL_V * 2);
    var idxs  = new Uint16Array(TOTAL_IDX);
    var tex   = new Uint16Array(64 * 8);

    function trefoilCenter(u) {
        return {
            x: 0.56 * (FM.sin(u) + 2.0 * FM.sin(2.0 * u)),
            y: 0.56 * (FM.cos(u) - 2.0 * FM.cos(2.0 * u)),
            z: -0.88 * FM.sin(3.0 * u)
        };
    }

    function buildTorusKnotMesh() {
        var tubeR = 0.28;
        var prevNx = 0.0, prevNy = 0.0, prevNz = 1.0;

        for (var i = 0; i < U_STEPS; i++) {
            var u = (i / U_STEPS) * TWO_PI;
            var c  = trefoilCenter(u);
            var c2 = trefoilCenter(u + 0.015);

            var tx = c2.x - c.x, ty = c2.y - c.y, tz = c2.z - c.z;
            var tLen = FM.sqrt(tx * tx + ty * ty + tz * tz) || 1.0;
            tx /= tLen; ty /= tLen; tz /= tLen;

            var nx, ny, nz;
            if (i === 0) {
                var ax = 0.0, ay = 0.0, az = 1.0;
                if (tz > 0.9 || tz < -0.9) { ax = 1.0; az = 0.0; }
                nx = ty * az - tz * ay;
                ny = tz * ax - tx * az;
                nz = tx * ay - ty * ax;
            } else {
                var dot = prevNx * tx + prevNy * ty + prevNz * tz;
                nx = prevNx - dot * tx;
                ny = prevNy - dot * ty;
                nz = prevNz - dot * tz;
            }
            var nLen = FM.sqrt(nx * nx + ny * ny + nz * nz) || 1.0;
            nx /= nLen; ny /= nLen; nz /= nLen;

            var bx = ty * nz - tz * ny;
            var by = tz * nx - tx * nz;
            var bz = tx * ny - ty * nx;
            prevNx = nx; prevNy = ny; prevNz = nz;

            for (var j = 0; j < V_STEPS; j++) {
                var v = (j / V_STEPS) * TWO_PI;
                var cv = FM.cos(v), sv = FM.sin(v);
                var idx = i * V_STEPS + j;
                verts[idx * 3 + 0] = c.x + tubeR * (cv * nx + sv * bx);
                verts[idx * 3 + 1] = c.y + tubeR * (cv * ny + sv * by);
                verts[idx * 3 + 2] = c.z + tubeR * (cv * nz + sv * bz);
                uvs[idx * 2 + 0] = i / U_STEPS;
                uvs[idx * 2 + 1] = j / V_STEPS;
            }
        }

        var k = 0;
        for (var i = 0; i < U_STEPS; i++) {
            var iNext = (i + 1) % U_STEPS;
            for (var j = 0; j < V_STEPS; j++) {
                var jNext = (j + 1) % V_STEPS;
                var i00 = i * V_STEPS + j;
                var i10 = iNext * V_STEPS + j;
                var i11 = iNext * V_STEPS + jNext;
                var i01 = i * V_STEPS + jNext;
                idxs[k++] = i00; idxs[k++] = i10; idxs[k++] = i11;
                idxs[k++] = i00; idxs[k++] = i11; idxs[k++] = i01;
            }
        }

        for (var y = 0; y < 8; y++) {
            var stripe = (y === 0 || y === 4) ? 1.0 : 0.72;
            for (var x = 0; x < 64; x++) {
                var ang = (x / 64.0) * TWO_PI;
                var r = ((128.0 + 127.0 * FM.sin(ang)) * stripe) | 0;
                var g = ((128.0 + 127.0 * FM.sin(ang + 2.0944)) * stripe) | 0;
                var b = ((128.0 + 127.0 * FM.sin(ang + 4.1888)) * stripe) | 0;
                tex[y * 64 + x] = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
            }
        }
    }

    System.fillScreen(TFT_BLACK);
    System.fillRect(0, 0, sw, hudH, TFT_BLACK);
    System.setTextColor(TFT_CYAN, TFT_BLACK);
    System.drawString("3D Torus Knot", 8, 8, 2);

    System.fillRoundRect(sw - 38, 4, 34, 26, 4, TFT_RED);
    System.setTextColor(TFT_WHITE, TFT_RED);
    System.drawString("X", sw - 25, 9, 2);

    if (!Kryon3D.begin(sw, viewH, 16)) {
        System.setTextColor(TFT_RED, TFT_BLACK);
        System.drawString("Kryon3D begin failed!", 20, 100, 2);
        System.delay(2000);
        return;
    }

    buildTorusKnotMesh();
    Kryon3D.enableZBuffer(true);
    Kryon3D.setCamera(0.0, 0.0, -5.4, 0.0, 0.0, 0.0, 58.0);
    Kryon3D.setLight(0.45, -0.65, -0.60, 0.25, 0.75);
    Kryon3D.setPointLight(0, 1.8, 1.2, -2.5, TFT_CYAN, 6.0, 0.8);
    Kryon3D.setShadingMode(1);

    var meshId = Kryon3D.createMesh(verts, uvs, idxs, 1);
    var texId  = Kryon3D.createTexture(64, 8, tex);

    var rx = 0.35, ry = 0.0, rz = 0.1;
    var vx = 0.018, vy = 0.032, vz = 0.008;
    var baseVx = 0.018, baseVy = 0.032, baseVz = 0.008;

    var lastTx = 0, lastTy = 0, wasTouched = false;
    var frames = 0;
    var lastFpsMs = System.millis();

    System.setTextColor(TFT_GREEN, TFT_BLACK);
    System.drawString("FPS: 0  ", (sw >> 1) - 10, 8, 2);

    while (true) {
        var t = System.getTouch();
        if (t.touched) {
            if (t.x >= sw - 42 && t.y <= hudH + 4) break;
            if (wasTouched) {
                vy += (t.x - lastTx) * 0.0035;
                vx -= (t.y - lastTy) * 0.0035;
            }
            lastTx = t.x;
            lastTy = t.y;
        }
        wasTouched = t.touched;

        if (typeof Trackball !== "undefined") {
            var tb = Trackball.getDelta();
            if (tb.dx !== 0 || tb.dy !== 0) {
                vy += tb.dx * 0.025;
                vx -= tb.dy * 0.025;
            }
        }

        if (typeof Keyboard !== "undefined" && Keyboard.hasKey && Keyboard.hasKey()) {
            var k = Keyboard.getKey();
            if (k === "q" || k === "Q" || k === 27) break;
        }

        vx = vx * 0.96 + baseVx * 0.04;
        vy = vy * 0.96 + baseVy * 0.04;
        vz = vz * 0.96 + baseVz * 0.04;
        rx += vx; ry += vy; rz += vz;

        Kryon3D.clear(TFT_DARKBG);
        Kryon3D.drawSkyGradient(0x0008, 0x0842, 0x0000);
        if (meshId >= 0) {
            Kryon3D.drawModel(meshId, 0, 0, 0, rx, ry, rz, 1.0, texId, 0, 0, 0.0);
        }
        Kryon3D.render(0, hudH);

        frames++;
        var now = System.millis();
        var dt = now - lastFpsMs;
        if (dt >= 250) {
            var fps = ((frames * 1000) / dt) | 0;
            System.fillRect((sw >> 1) - 12, 4, 96, 26, TFT_BLACK);
            System.setTextColor(TFT_GREEN, TFT_BLACK);
            System.drawString("FPS: " + fps, (sw >> 1) - 10, 8, 2);
            frames = 0;
            lastFpsMs = now;
        }

        System.delay(0);
    }

    if (meshId >= 0) Kryon3D.freeMesh(meshId);
    if (texId >= 0) Kryon3D.freeTexture(texId);
    Kryon3D.end();
})();
