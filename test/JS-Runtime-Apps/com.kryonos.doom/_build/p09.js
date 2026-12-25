
    // =========================================================================
    //  9. SPRITE SYSTEM  (palette indexed bitmaps, index 255 = transparent)
    // =========================================================================
    var SPR_TRANS = 255;

    function sprNew(w, h) {
        var s = { w: w, h: h, d: new Uint8Array(w * h) };
        var i, n = w * h;
        for (i = 0; i < n; i++) s.d[i] = SPR_TRANS;
        return s;
    }

    function sSet(s, x, y, c) {
        x = x | 0; y = y | 0;
        if (x < 0 || y < 0 || x >= s.w || y >= s.h) return;
        s.d[y * s.w + x] = c;
    }

    function sGet(s, x, y) {
        if (x < 0 || y < 0 || x >= s.w || y >= s.h) return SPR_TRANS;
        return s.d[y * s.w + x];
    }

    function sClearAll(s, c) {
        for (var i = 0; i < s.d.length; i++) s.d[i] = c;
    }

    function sRect(s, x0, y0, x1, y1, c) {
        var x, y;
        for (y = y0; y <= y1; y++) for (x = x0; x <= x1; x++) sSet(s, x, y, c);
    }

    function sEllipse(s, cx, cy, rx, ry, c) {
        if (rx < 0.6) rx = 0.6;
        if (ry < 0.6) ry = 0.6;
        var x, y, dx, dy;
        for (y = Math.ceil(cy - ry); y <= Math.floor(cy + ry); y++) {
            for (x = Math.ceil(cx - rx); x <= Math.floor(cx + rx); x++) {
                dx = (x - cx) / rx;
                dy = (y - cy) / ry;
                if (dx * dx + dy * dy <= 1.0) sSet(s, x, y, c);
            }
        }
    }

    // Mirror the left half of the sprite onto the right half (X symmetry).
    function sMirrorX(s, axisX) {
        var x, y;
        for (y = 0; y < s.h; y++) {
            for (x = 0; x < axisX; x++) {
                sSet(s, 2 * axisX - 1 - x, y, sGet(s, x, y));
            }
        }
    }

    // Flip the sprite horizontally (used to build left facing views).
    function sFlipX(s) {
        var out = sprNew(s.w, s.h), x, y;
        for (y = 0; y < s.h; y++) {
            for (x = 0; x < s.w; x++) out.d[y * s.w + (s.w - 1 - x)] = s.d[y * s.w + x];
        }
        return out;
    }

    // Add a 1px dark silhouette outline - makes sprites readable on any wall.
    function sOutline(s, c) {
        var copy = new Uint8Array(s.d.length), i, x, y, n;
        for (i = 0; i < s.d.length; i++) copy[i] = s.d[i];
        for (y = 0; y < s.h; y++) {
            for (x = 0; x < s.w; x++) {
                i = y * s.w + x;
                if (copy[i] !== SPR_TRANS) continue;
                n = 0;
                if (x > 0 && copy[i - 1] !== SPR_TRANS) n = 1;
                else if (x < s.w - 1 && copy[i + 1] !== SPR_TRANS) n = 1;
                else if (y > 0 && copy[i - s.w] !== SPR_TRANS) n = 1;
                else if (y < s.h - 1 && copy[i + s.w] !== SPR_TRANS) n = 1;
                if (n) s.d[i] = c;
            }
        }
    }

    // Vertically compress a sprite into a corpse pile and add a blood pool.
    function sSquash(src, keepFrac, bloodA, bloodB) {
        var w = src.w, h = src.h;
        var out = sprNew(w, h);
        var newH = Math.round(h * keepFrac);
        if (newH < 4) newH = 4;
        var top = h - newH;
        var x, y, sy, c;

        // blood pool behind the corpse
        sEllipse(out, (w >> 1), h - 2, (w >> 1), 2.4, bloodB);
        sEllipse(out, (w >> 1) - 2, h - 3, 2.2, 1.4, bloodA);
        sEllipse(out, (w >> 1) + 3, h - 4, 1.8, 1.2, bloodA);

        for (y = 0; y < newH; y++) {
            sy = Math.floor((y / newH) * h);
            for (x = 0; x < w; x++) {
                c = src.d[sy * w + x];
                if (c !== SPR_TRANS) out.d[(top + y) * w + x] = c;
            }
        }
        return out;
    }
