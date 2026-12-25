/**
 * TTF Font Viewer — Streaming TrueType (.ttf) Parser & Rasterizer for KryonOS
 * Pure ES5.1 (Duktape compatible) | Opens & renders any .ttf file from /sd or /local
 */

(function () {
    var SW = System.screenWidth();
    var SH = System.screenHeight();
    var IS_LANDSCAPE = (SW > SH);

    var HAS_KBD = (typeof Keyboard !== "undefined");
    var HAS_TB = (typeof Trackball !== "undefined");
    var USE_SPRITE = System.createSprite(SW, SH);

    function getFs() {
        if (typeof FS !== "undefined") return FS;
        if (typeof System !== "undefined" && System.fs) return System.fs;
        return null;
    }

    var THEMES = [
        {
            name: "Dark",
            bg: System.color(10, 10, 12),
            surface: System.color(22, 22, 26),
            surfaceHi: System.color(38, 38, 44),
            border: System.color(54, 54, 64),
            fg: System.color(245, 245, 247),
            muted: System.color(142, 142, 154),
            accent: System.color(0, 112, 243),
            accentText: System.color(255, 255, 255),
            danger: System.color(229, 72, 77)
        },
        {
            name: "Light",
            bg: System.color(250, 250, 250),
            surface: System.color(236, 236, 240),
            surfaceHi: System.color(218, 218, 226),
            border: System.color(192, 192, 204),
            fg: System.color(18, 18, 22),
            muted: System.color(96, 96, 108),
            accent: System.color(0, 112, 243),
            accentText: System.color(255, 255, 255),
            danger: System.color(220, 56, 62)
        }
    ];
    var themeIdx = 0;

    // App Views
    var VIEW_BROWSER = 0;
    var VIEW_PREVIEW = 1;
    var VIEW_TYPE = 2;
    var VIEW_GLYPHS = 3;
    var activeView = VIEW_BROWSER;

    // Browser State
    var ttfFiles = [];
    var selectedFileIdx = 0;
    var browserScroll = 0;
    var maxVisibleFiles = IS_LANDSCAPE ? 4 : 5;
    var statusMsg = "";

    // Viewer State
    var loadedFont = null;
    var sampleSize = 24;
    var customText = "Geist Sans 4.0";
    var presets = ["Geist Sans 4.0", "The quick brown fox", "0123456789", "KryonOS TTF!", "AaBbCcDdEeFf"];
    var presetIdx = 0;
    var GLYPH_CHARS = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789!?.,:;-+/()&#@";
    var selectedGlyphIdx = 6;

    var running = true;
    var dirty = true;
    var hitRegions = [];

    // =========================================================================
    // STREAMING BINARY READER (Uses FS.readChunk - works for any .ttf file size)
    // =========================================================================
    function readBytes(path, offset, length) {
        var fsObj = getFs();
        if (!fsObj || length <= 0) return null;
        if (typeof fsObj.readChunk === "function") {
            if (length <= 16384) {
                return fsObj.readChunk(path, offset, length, true);
            }
            // Stitch chunks if > 16 KB
            var out = new Uint8Array(length);
            var pos = 0;
            while (pos < length) {
                var take = Math.min(16384, length - pos);
                var ch = fsObj.readChunk(path, offset + pos, take, true);
                if (!ch || ch.length === 0) break;
                out.set(ch, pos);
                pos += ch.length;
            }
            return out;
        }
        return null;
    }

    function u16(buf, o) { return (buf[o] << 8) | buf[o + 1]; }
    function i16(buf, o) { var v = (buf[o] << 8) | buf[o + 1]; return (v & 0x8000) ? (v - 0x10000) : v; }
    function u32(buf, o) { return (((buf[o] << 24) | (buf[o + 1] << 16) | (buf[o + 2] << 8) | buf[o + 3]) >>> 0); }

    // =========================================================================
    // TRUETYPE (.TTF) PARSER
    // =========================================================================
    function parseTTF(path) {
        var hdr = readBytes(path, 0, 12);
        if (!hdr || hdr.length < 12) return null;
        var numTables = u16(hdr, 4);
        if (numTables === 0 || numTables > 64) return null;

        var dirBuf = readBytes(path, 12, numTables * 16);
        if (!dirBuf || dirBuf.length < numTables * 16) return null;

        var tables = {};
        for (var i = 0; i < numTables; i++) {
            var base = i * 16;
            var tag = String.fromCharCode(dirBuf[base], dirBuf[base + 1], dirBuf[base + 2], dirBuf[base + 3]);
            tables[tag] = { offset: u32(dirBuf, base + 8), length: u32(dirBuf, base + 12) };
        }

        if (!tables.head || !tables.maxp || !tables.cmap || !tables.loca || !tables.glyf || !tables.hhea || !tables.hmtx) {
            return null;
        }

        // 1. head
        var headBuf = readBytes(path, tables.head.offset, 54);
        if (!headBuf || headBuf.length < 54) return null;
        var unitsPerEm = u16(headBuf, 18) || 1000;
        var locaFmt = i16(headBuf, 50); // 0 = short (u16*2), 1 = long (u32)

        // 2. maxp
        var maxpBuf = readBytes(path, tables.maxp.offset, 6);
        var numGlyphs = maxpBuf ? u16(maxpBuf, 4) : 0;

        // 3. hhea
        var hheaBuf = readBytes(path, tables.hhea.offset, 36);
        var ascender = hheaBuf ? i16(hheaBuf, 4) : Math.round(unitsPerEm * 0.8);
        var descender = hheaBuf ? i16(hheaBuf, 6) : Math.round(-unitsPerEm * 0.2);
        var numHMetrics = hheaBuf ? u16(hheaBuf, 34) : 1;

        // 4. name (extract font family name if present)
        var fontName = path.substring(path.lastIndexOf("/") + 1);
        if (tables.name) {
            var nameLen = Math.min(tables.name.length, 4096);
            var nameBuf = readBytes(path, tables.name.offset, nameLen);
            if (nameBuf && nameBuf.length >= 6) {
                var nCount = u16(nameBuf, 2);
                var strOff = u16(nameBuf, 4);
                for (var ni = 0; ni < nCount; ni++) {
                    var rec = 6 + ni * 12;
                    if (rec + 12 > nameBuf.length) break;
                    var platId = u16(nameBuf, rec);
                    var nameId = u16(nameBuf, rec + 6);
                    var sLen = u16(nameBuf, rec + 8);
                    var sOf = strOff + u16(nameBuf, rec + 10);
                    if ((nameId === 4 || nameId === 1) && sOf + sLen <= nameBuf.length && sLen > 0) {
                        var parsed = "";
                        if (platId === 3 || platId === 0) {
                            for (var k = 1; k < sLen; k += 2) {
                                var chCode = nameBuf[sOf + k];
                                if (chCode >= 32 && chCode < 127) parsed += String.fromCharCode(chCode);
                            }
                        } else {
                            for (var k2 = 0; k2 < sLen; k2++) {
                                var c2 = nameBuf[sOf + k2];
                                if (c2 >= 32 && c2 < 127) parsed += String.fromCharCode(c2);
                            }
                        }
                        if (parsed.length > 0) {
                            fontName = parsed;
                            if (nameId === 4) break;
                        }
                    }
                }
            }
        }

        // 5. cmap (find Unicode BMP Format 4 or Format 12 subtable)
        var cmapHdr = readBytes(path, tables.cmap.offset, 4);
        var cmapTables = cmapHdr ? u16(cmapHdr, 2) : 0;
        var cmapSubOff = 0;
        var cmapSubFmt = 0;
        if (cmapTables > 0) {
            var cRecs = readBytes(path, tables.cmap.offset + 4, Math.min(cmapTables, 16) * 8);
            for (var ci = 0; ci < cmapTables && cRecs; ci++) {
                var cr = ci * 8;
                var pid = u16(cRecs, cr);
                var subRel = u32(cRecs, cr + 4);
                var subHdr = readBytes(path, tables.cmap.offset + subRel, 4);
                if (!subHdr) continue;
                var fmt = u16(subHdr, 0);
                if ((pid === 3 || pid === 0) && (fmt === 4 || fmt === 12)) {
                    cmapSubOff = tables.cmap.offset + subRel;
                    cmapSubFmt = fmt;
                    if (fmt === 4) break;
                }
            }
        }

        var charToGlyph = {};
        if (cmapSubOff > 0 && cmapSubFmt === 4) {
            var f4Hdr = readBytes(path, cmapSubOff, 14);
            var f4Len = u16(f4Hdr, 2);
            var f4Buf = readBytes(path, cmapSubOff, Math.min(f4Len, 16384));
            if (f4Buf && f4Buf.length >= 14) {
                var segCount = u16(f4Buf, 6) >> 1;
                var endOff = 14;
                var startOff = endOff + segCount * 2 + 2;
                var deltaOff = startOff + segCount * 2;
                var rangeOff = deltaOff + segCount * 2;
                for (var sg = 0; sg < segCount; sg++) {
                    var eCode = u16(f4Buf, endOff + sg * 2);
                    var sCode = u16(f4Buf, startOff + sg * 2);
                    if (sCode > 127) continue; // Pre-index ASCII 0..127
                    var delta = i16(f4Buf, deltaOff + sg * 2);
                    var rVal = u16(f4Buf, rangeOff + sg * 2);
                    var maxC = Math.min(127, eCode);
                    for (var ch = Math.max(32, sCode); ch <= maxC; ch++) {
                        var gid = 0;
                        if (rVal === 0) {
                            gid = (ch + delta) & 0xFFFF;
                        } else {
                            var idxOff = rangeOff + sg * 2 + rVal + (ch - sCode) * 2;
                            if (idxOff + 1 < f4Buf.length) {
                                gid = u16(f4Buf, idxOff);
                                if (gid !== 0) gid = (gid + delta) & 0xFFFF;
                            }
                        }
                        charToGlyph[ch] = gid;
                    }
                }
            }
        } else if (cmapSubOff > 0 && cmapSubFmt === 12) {
            var f12Hdr = readBytes(path, cmapSubOff, 16);
            var nGroups = u32(f12Hdr, 12);
            var gBuf = readBytes(path, cmapSubOff + 16, Math.min(nGroups, 256) * 12);
            for (var gi = 0; gi < nGroups && gBuf && (gi * 12 + 12) <= gBuf.length; gi++) {
                var go = gi * 12;
                var sc = u32(gBuf, go);
                var ec = u32(gBuf, go + 4);
                var sgid = u32(gBuf, go + 8);
                if (sc > 127) break;
                for (var cc = Math.max(32, sc); cc <= Math.min(127, ec); cc++) {
                    charToGlyph[cc] = sgid + (cc - sc);
                }
            }
        }

        return {
            path: path,
            name: fontName,
            unitsPerEm: unitsPerEm,
            ascender: ascender,
            descender: descender,
            numGlyphs: numGlyphs,
            numHMetrics: numHMetrics,
            locaFmt: locaFmt,
            tables: tables,
            charToGlyph: charToGlyph,
            glyphCache: {},
            spanCache: {}
        };
    }

    function getGlyphAdvance(font, gid) {
        var idx = Math.min(gid, font.numHMetrics - 1);
        var buf = readBytes(font.path, font.tables.hmtx.offset + idx * 4, 2);
        return buf ? u16(buf, 0) : Math.round(font.unitsPerEm * 0.5);
    }

    function getGlyphRange(font, gid) {
        if (gid >= font.numGlyphs) return null;
        var entrySize = (font.locaFmt === 0) ? 2 : 4;
        var buf = readBytes(font.path, font.tables.loca.offset + gid * entrySize, entrySize * 2);
        if (!buf || buf.length < entrySize * 2) return null;
        var o0 = (font.locaFmt === 0) ? (u16(buf, 0) * 2) : u32(buf, 0);
        var o1 = (font.locaFmt === 0) ? (u16(buf, 2) * 2) : u32(buf, 4);
        if (o1 <= o0) return { offset: o0, length: 0 };
        return { offset: o0, length: o1 - o0 };
    }

    function loadGlyphOutlines(font, gid, depth) {
        if (depth > 4) return null;
        if (font.glyphCache[gid]) return font.glyphCache[gid];

        var adv = getGlyphAdvance(font, gid);
        var rng = getGlyphRange(font, gid);
        if (!rng || rng.length < 10) {
            var empty = { adv: adv, contours: [] };
            font.glyphCache[gid] = empty;
            return empty;
        }

        var gBuf = readBytes(font.path, font.tables.glyf.offset + rng.offset, Math.min(rng.length, 16384));
        if (!gBuf || gBuf.length < 10) return { adv: adv, contours: [] };

        var numContours = i16(gBuf, 0);
        var contours = [];

        if (numContours > 0) {
            var endPts = [];
            var p = 10;
            for (var c = 0; c < numContours; c++) {
                endPts.push(u16(gBuf, p));
                p += 2;
            }
            var numPts = endPts[numContours - 1] + 1;
            var instrLen = u16(gBuf, p);
            p += 2 + instrLen;

            var flags = [];
            while (flags.length < numPts && p < gBuf.length) {
                var fl = gBuf[p++];
                flags.push(fl);
                if (fl & 0x08) {
                    var rep = gBuf[p++];
                    for (var r = 0; r < rep && flags.length < numPts; r++) flags.push(fl);
                }
            }

            var xs = [], curX = 0;
            for (var xi = 0; xi < numPts; xi++) {
                var fx = flags[xi] || 0;
                if (fx & 0x02) {
                    var dx = gBuf[p++] || 0;
                    curX += (fx & 0x10) ? dx : -dx;
                } else if (!(fx & 0x10)) {
                    curX += i16(gBuf, p);
                    p += 2;
                }
                xs.push(curX);
            }

            var ys = [], curY = 0;
            for (var yi = 0; yi < numPts; yi++) {
                var fy = flags[yi] || 0;
                if (fy & 0x04) {
                    var dy = gBuf[p++] || 0;
                    curY += (fy & 0x20) ? dy : -dy;
                } else if (!(fy & 0x20)) {
                    curY += i16(gBuf, p);
                    p += 2;
                }
                ys.push(curY);
            }

            var startPt = 0;
            for (var ci = 0; ci < numContours; ci++) {
                var endPt = endPts[ci];
                var pts = [];
                for (var k = startPt; k <= endPt; k++) {
                    pts.push({ x: xs[k], y: ys[k], on: (flags[k] & 1) !== 0 });
                }
                contours.push(pts);
                startPt = endPt + 1;
            }
        } else if (numContours < 0) {
            // Composite glyph
            var cp = 10;
            var more = true;
            while (more && cp + 4 <= gBuf.length) {
                var cFlags = u16(gBuf, cp);
                var subGid = u16(gBuf, cp + 2);
                cp += 4;
                var arg1 = 0, arg2 = 0;
                if (cFlags & 0x0001) {
                    arg1 = i16(gBuf, cp); arg2 = i16(gBuf, cp + 2); cp += 4;
                } else {
                    arg1 = (gBuf[cp] & 0x80) ? (gBuf[cp] - 256) : gBuf[cp];
                    arg2 = (gBuf[cp + 1] & 0x80) ? (gBuf[cp + 1] - 256) : gBuf[cp + 1];
                    cp += 2;
                }
                var dxOff = (cFlags & 0x0002) ? arg1 : 0;
                var dyOff = (cFlags & 0x0002) ? arg2 : 0;
                if (cFlags & 0x0008) cp += 2;
                else if (cFlags & 0x0040) cp += 4;
                else if (cFlags & 0x0080) cp += 8;

                var subG = loadGlyphOutlines(font, subGid, depth + 1);
                if (subG) {
                    for (var sc = 0; sc < subG.contours.length; sc++) {
                        var sPts = subG.contours[sc];
                        var shifted = [];
                        for (var sp = 0; sp < sPts.length; sp++) {
                            shifted.push({ x: sPts[sp].x + dxOff, y: sPts[sp].y + dyOff, on: sPts[sp].on });
                        }
                        contours.push(shifted);
                    }
                }
                more = (cFlags & 0x0020) !== 0;
            }
        }

        var res = { adv: adv, contours: contours };
        font.glyphCache[gid] = res;
        return res;
    }

    // =========================================================================
    // QUADRATIC BEZIER SCANLINE RASTERIZER (Even-Odd Rule with Span Caching)
    // =========================================================================
    function buildGlyphSpans(font, gid, sizePx) {
        var key = gid + "_" + sizePx;
        if (font.spanCache[key]) return font.spanCache[key];

        var g = loadGlyphOutlines(font, gid, 0);
        if (!g) return { advPx: Math.round(sizePx * 0.5), spans: [] };

        var sc = sizePx / font.unitsPerEm;
        var baseY = font.ascender * sc;
        var advPx = Math.max(2, Math.round(g.adv * sc));

        if (!g.contours || g.contours.length === 0) {
            var spEmpty = { advPx: advPx, spans: [] };
            font.spanCache[key] = spEmpty;
            return spEmpty;
        }

        var edges = [];
        var minY = 9999, maxY = -9999;

        function addEdge(x0, y0, x1, y1) {
            if (Math.abs(y1 - y0) < 0.001) return;
            var ey0 = Math.min(y0, y1), ey1 = Math.max(y0, y1);
            if (ey0 < minY) minY = ey0;
            if (ey1 > maxY) maxY = ey1;
            edges.push({ x0: x0, y0: y0, x1: x1, y1: y1 });
        }

        for (var ci = 0; ci < g.contours.length; ci++) {
            var pts = g.contours[ci];
            if (pts.length < 2) continue;

            // Expand TrueType implied on-curve midpoints
            var norm = [];
            for (var i = 0; i < pts.length; i++) {
                var cur = pts[i];
                var nxt = pts[(i + 1) % pts.length];
                norm.push(cur);
                if (!cur.on && !nxt.on) {
                    norm.push({ x: (cur.x + nxt.x) * 0.5, y: (cur.y + nxt.y) * 0.5, on: true });
                }
            }

            // Rotate so first point is on-curve
            var startIdx = 0;
            for (var j = 0; j < norm.length; j++) {
                if (norm[j].on) { startIdx = j; break; }
            }

            var p0 = norm[startIdx];
            var idx = (startIdx + 1) % norm.length;
            var count = 0;
            while (count < norm.length) {
                var p1 = norm[idx];
                if (p1.on) {
                    addEdge(p0.x * sc, baseY - p0.y * sc, p1.x * sc, baseY - p1.y * sc);
                    p0 = p1;
                    idx = (idx + 1) % norm.length;
                    count++;
                } else {
                    var p2 = norm[(idx + 1) % norm.length];
                    var ax = p0.x * sc, ay = baseY - p0.y * sc;
                    var bx = p1.x * sc, by = baseY - p1.y * sc;
                    var cx = p2.x * sc, cy = baseY - p2.y * sc;
                    var steps = sizePx >= 28 ? 6 : 4;
                    var px = ax, py = ay;
                    for (var st = 1; st <= steps; st++) {
                        var t = st / steps;
                        var mt = 1 - t;
                        var nx = mt * mt * ax + 2 * mt * t * bx + t * t * cx;
                        var ny = mt * mt * ay + 2 * mt * t * by + t * t * cy;
                        addEdge(px, py, nx, ny);
                        px = nx; py = ny;
                    }
                    p0 = p2;
                    idx = (idx + 2) % norm.length;
                    count += 2;
                }
            }
        }

        var spans = [];
        var yStart = Math.floor(minY);
        var yEnd = Math.ceil(maxY);
        for (var y = yStart; y <= yEnd; y++) {
            var sy = y + 0.5;
            var xs = [];
            for (var ei = 0; ei < edges.length; ei++) {
                var e = edges[ei];
                if ((e.y0 <= sy && e.y1 > sy) || (e.y1 <= sy && e.y0 > sy)) {
                    var ix = e.x0 + ((sy - e.y0) / (e.y1 - e.y0)) * (e.x1 - e.x0);
                    xs.push(ix);
                }
            }
            if (xs.length < 2) continue;
            xs.sort(function (a, b) { return a - b; });
            for (var k = 0; k + 1 < xs.length; k += 2) {
                var xL = Math.round(xs[k]);
                var xR = Math.round(xs[k + 1]);
                var w = xR - xL;
                if (w < 1) w = 1;
                spans.push([y, xL, w]);
            }
        }

        var out = { advPx: advPx, spans: spans };
        font.spanCache[key] = out;
        return out;
    }

    function drawTTFText(font, text, x, y, sizePx, col) {
        if (!font) return 0;
        var cx = Math.round(x);
        var cy = Math.round(y);
        for (var i = 0; i < text.length; i++) {
            var code = text.charCodeAt(i);
            var gid = font.charToGlyph[code] || 0;
            var gData = buildGlyphSpans(font, gid, sizePx);
            var spans = gData.spans;
            for (var s = 0; s < spans.length; s++) {
                var sp = spans[s];
                System.drawFastHLine(cx + sp[1], cy + sp[0], sp[2], col);
            }
            cx += gData.advPx;
        }
        return cx - Math.round(x);
    }

    function measureTTFText(font, text, sizePx) {
        if (!font) return 0;
        var sc = sizePx / font.unitsPerEm;
        var total = 0;
        for (var i = 0; i < text.length; i++) {
            var gid = font.charToGlyph[text.charCodeAt(i)] || 0;
            total += Math.max(2, Math.round(getGlyphAdvance(font, gid) * sc));
        }
        return total;
    }

    // =========================================================================
    // FILE SCANNER & NATIVE PICKER
    // =========================================================================
    function scanTTFFolder(folder) {
        try {
            var fsObj = getFs();
            if (!fsObj || (typeof fsObj.exists === "function" && !fsObj.exists(folder))) return;
            var files = typeof fsObj.listDir === "function" ? fsObj.listDir(folder) : null;
            if (!files || !files.length) return;
            for (var i = 0; i < files.length; i++) {
                var raw = typeof files[i] === "string" ? files[i] : (files[i].name || "");
                if (!raw) continue;
                var lower = raw.toLowerCase();
                if (lower.length > 4 && lower.substring(lower.length - 4) === ".ttf") {
                    var fullPath = raw.charAt(0) === "/" ? raw : (folder + "/" + raw);
                    var fName = raw.substring(raw.lastIndexOf("/") + 1);
                    var dup = false;
                    for (var j = 0; j < ttfFiles.length; j++) {
                        if (ttfFiles[j].path === fullPath) { dup = true; break; }
                    }
                    if (!dup) ttfFiles.push({ path: fullPath, name: fName });
                }
            }
        } catch (e) { }
    }

    function refreshTTFFiles() {
        ttfFiles = [];
        var fsObj = getFs();
        var sdOk = fsObj && typeof fsObj.isSDMounted === "function" ? fsObj.isSDMounted() : (fsObj && fsObj.exists && fsObj.exists("/sd"));
        if (sdOk) {
            scanTTFFolder("/sd/fonts");
            scanTTFFolder("/sd");
        }
        scanTTFFolder("/local/fonts");
        scanTTFFolder("/local");
        if (selectedFileIdx >= ttfFiles.length) selectedFileIdx = 0;
    }

    function openTTFFile(path) {
        statusMsg = "Loading " + path.substring(path.lastIndexOf("/") + 1) + "...";
        renderUI();
        var f = parseTTF(path);
        if (!f) {
            statusMsg = "Invalid or unsupported .ttf file!";
            dirty = true;
            return false;
        }
        loadedFont = f;
        statusMsg = "";
        activeView = VIEW_PREVIEW;
        dirty = true;
        return true;
    }

    function pickTTFWithDialog() {
        var fsObj = getFs();
        if (fsObj && typeof fsObj.pick === "function") {
            var picked = fsObj.pick({
                title: "Open .ttf Font File",
                extensions: [".ttf"],
                allowDrives: true
            });
            if (picked) {
                openTTFFile(picked);
            } else {
                dirty = true;
            }
        }
    }

    // =========================================================================
    // UI RENDERING
    // =========================================================================
    function addBtn(x, y, w, h, label, act, active, isDanger) {
        var th = THEMES[themeIdx];
        var bg = isDanger ? th.danger : (active ? th.accent : th.surfaceHi);
        var fg = (active || isDanger) ? th.accentText : th.fg;
        var bd = active ? th.accent : th.border;
        System.fillRoundRect(x, y, w, h, 4, bg);
        System.drawRoundRect(x, y, w, h, 4, bd);
        System.setTextColor(fg, bg);
        var tx = x + Math.max(2, Math.floor((w - label.length * 6) / 2));
        var ty = y + Math.floor((h - 8) / 2);
        System.drawString(label, tx, ty, 1);
        hitRegions.push({ x: x, y: y, w: w, h: h, act: act });
    }

    function renderUI() {
        var th = THEMES[themeIdx];
        hitRegions = [];

        if (USE_SPRITE) System.bindSprite(true);
        System.fillScreen(th.bg);

        // Top Bar (26px)
        System.fillRect(0, 0, SW, 26, th.surface);
        System.drawFastHLine(0, 26, SW, th.border);
        System.setTextColor(th.fg, th.surface);
        var titleTxt = (activeView === VIEW_BROWSER || !loadedFont) ? "TTF Viewer" : loadedFont.name;
        if (titleTxt.length > 14) titleTxt = titleTxt.substring(0, 12) + "..";
        System.drawString(titleTxt, 8, 9, 1);

        var closeX = SW - 26;
        var thmX = closeX - 40;
        addBtn(thmX, 3, 36, 20, th.name, "THEME", false, false);
        addBtn(closeX, 3, 22, 20, "X", "EXIT", false, true);

        if (activeView === VIEW_BROWSER) {
            addBtn(98, 3, 66, 20, "Open .ttf", "PICK", true, false);
            addBtn(168, 3, 52, 20, "Scan", "REFRESH", false, false);

            if (ttfFiles.length === 0) {
                System.fillRoundRect(12, 38, SW - 24, 140, 6, th.surface);
                System.drawRoundRect(12, 38, SW - 24, 140, 6, th.border);
                System.setTextColor(th.fg, th.surface);
                System.drawString("No .ttf fonts found in /sd/fonts or /local/fonts", 20, 56, 1);
                System.setTextColor(th.muted, th.surface);
                System.drawString("Tap [Open .ttf] above to browse any folder.", 20, 76, 1);
                addBtn(Math.floor((SW - 110) / 2), 110, 110, 28, "Browse .ttf", "PICK", true, false);
            } else {
                var cardH = 38;
                for (var fi = 0; fi < maxVisibleFiles; fi++) {
                    var idx = browserScroll + fi;
                    if (idx >= ttfFiles.length) break;
                    var fItem = ttfFiles[idx];
                    var fy = 32 + fi * (cardH + 4);
                    var isSel = (idx === selectedFileIdx);
                    var cbg = isSel ? th.surfaceHi : th.surface;
                    System.fillRoundRect(8, fy, SW - 16, cardH, 5, cbg);
                    System.drawRoundRect(8, fy, SW - 16, cardH, 5, isSel ? th.accent : th.border);
                    System.setTextColor(th.fg, cbg);
                    System.drawString(fItem.name, 16, fy + 8, 1);
                    System.setTextColor(th.muted, cbg);
                    System.drawString(fItem.path, 16, fy + 22, 1);
                    hitRegions.push({ x: 8, y: fy, w: SW - 16, h: cardH, act: "OPEN_FILE", idx: idx });
                }
            }
        } else if (loadedFont) {
            var tabW = IS_LANDSCAPE ? 44 : 38;
            var tStart = IS_LANDSCAPE ? 98 : 86;
            addBtn(tStart, 3, tabW, 20, "Files", "VIEW_0", false, false);
            addBtn(tStart + tabW + 2, 3, tabW, 20, "Prev", "VIEW_1", activeView === VIEW_PREVIEW, false);
            addBtn(tStart + (tabW + 2) * 2, 3, tabW, 20, "Type", "VIEW_2", activeView === VIEW_TYPE, false);
            addBtn(tStart + (tabW + 2) * 3, 3, tabW, 20, "Gly", "VIEW_3", activeView === VIEW_GLYPHS, false);

            if (activeView === VIEW_PREVIEW) {
                // Hero TTF Render Card
                System.fillRoundRect(8, 32, SW - 16, 60, 6, th.surface);
                System.drawRoundRect(8, 32, SW - 16, 60, 6, th.border);
                drawTTFText(loadedFont, loadedFont.name.substring(0, 14), 16, 38, 28, th.fg);
                System.setTextColor(th.muted, th.surface);
                System.drawString("UPEM: " + loadedFont.unitsPerEm + "  |  Glyphs: " + loadedFont.numGlyphs, 16, 76, 1);

                // Sample Rows rendered directly from TTF outlines
                var samples = [
                    { sz: 20, txt: "AaBbCc KryonOS 4.0" },
                    { sz: 18, txt: "The quick brown fox" },
                    { sz: 18, txt: "0123456789 !@#$&" }
                ];
                var sy = 98;
                for (var si = 0; si < samples.length; si++) {
                    var ch = 36;
                    if (sy + ch > SH - 22) break;
                    System.fillRoundRect(8, sy, SW - 16, ch, 5, th.surface);
                    System.drawRoundRect(8, sy, SW - 16, ch, 5, th.border);
                    drawTTFText(loadedFont, samples[si].txt, 16, sy + 7, samples[si].sz, th.fg);
                    sy += ch + 4;
                }
            } else if (activeView === VIEW_TYPE) {
                addBtn(8, 32, 28, 22, "-", "SZ_DN", false, false);
                addBtn(40, 32, 28, 22, "+", "SZ_UP", false, false);
                addBtn(74, 32, 66, 22, "Preset", "PRESET", false, false);
                addBtn(144, 32, 54, 22, "Clear", "CLEAR", false, false);

                var boxY = 60, boxH = SH - boxY - 24;
                System.fillRoundRect(8, boxY, SW - 16, boxH, 6, th.surface);
                System.drawRoundRect(8, boxY, SW - 16, boxH, 6, th.border);
                System.setTextColor(th.muted, th.surface);
                System.drawString(sampleSize + "px  |  Type on keyboard", 16, boxY + 6, 1);

                var txt = customText.length > 0 ? customText : "Type text...";
                var tCol = customText.length > 0 ? th.fg : th.muted;
                var maxW = SW - 36;
                var lineY = boxY + 22;
                var curLine = "";
                for (var ci = 0; ci < txt.length; ci++) {
                    var c2 = txt.charAt(ci);
                    if (measureTTFText(loadedFont, curLine + c2, sampleSize) > maxW && curLine.length > 0) {
                        drawTTFText(loadedFont, curLine, 16, lineY, sampleSize, tCol);
                        lineY += Math.round(sampleSize * 1.25);
                        curLine = c2;
                        if (lineY + sampleSize > boxY + boxH - 4) break;
                    } else {
                        curLine += c2;
                    }
                }
                if (curLine.length > 0 && lineY + sampleSize <= boxY + boxH) {
                    drawTTFText(loadedFont, curLine, 16, lineY, sampleSize, tCol);
                }
            } else if (activeView === VIEW_GLYPHS) {
                var inspW = IS_LANDSCAPE ? 96 : SW - 16;
                var inspH = IS_LANDSCAPE ? (SH - 58) : 72;
                System.fillRoundRect(8, 32, inspW, inspH, 6, th.surface);
                System.drawRoundRect(8, 32, inspW, inspH, 6, th.border);

                var selCh = GLYPH_CHARS.charAt(selectedGlyphIdx);
                var bigSz = IS_LANDSCAPE ? 56 : 44;
                var gw = measureTTFText(loadedFont, selCh, bigSz);
                drawTTFText(loadedFont, selCh, 8 + Math.floor((inspW - gw) / 2), 42, bigSz, th.fg);

                var gid = loadedFont.charToGlyph[selCh.charCodeAt(0)] || 0;
                System.setTextColor(th.muted, th.surface);
                System.drawString("Char: '" + selCh + "'", 14, IS_LANDSCAPE ? 126 : 44, 1);
                System.drawString("GID: " + gid, 14, IS_LANDSCAPE ? 140 : 58, 1);

                var gx = IS_LANDSCAPE ? (8 + inspW + 6) : 8;
                var gy = IS_LANDSCAPE ? 32 : (32 + inspH + 6);
                var gW = SW - gx - 8;
                var cols = IS_LANDSCAPE ? 8 : 9;
                var cellW = Math.floor(gW / cols);
                var cellH = 22;
                for (var gi = 0; gi < GLYPH_CHARS.length; gi++) {
                    var gr = Math.floor(gi / cols), gc = gi % cols;
                    var cx = gx + gc * cellW, cy2 = gy + gr * cellH;
                    if (cy2 + cellH > SH - 22) break;
                    var isSel2 = (gi === selectedGlyphIdx);
                    System.fillRoundRect(cx + 1, cy2 + 1, cellW - 2, cellH - 2, 3, isSel2 ? th.accent : th.surface);
                    var gch = GLYPH_CHARS.charAt(gi);
                    var gchw = measureTTFText(loadedFont, gch, 12);
                    drawTTFText(loadedFont, gch, cx + Math.floor((cellW - gchw) / 2), cy2 + 4, 12, isSel2 ? th.accentText : th.fg);
                    hitRegions.push({ x: cx, y: cy2, w: cellW, h: cellH, act: "GLYPH", idx: gi });
                }
            }
        }

        // Footer Bar
        System.fillRect(0, SH - 20, SW, 20, th.surface);
        System.drawFastHLine(0, SH - 20, SW, th.border);
        System.setTextColor(statusMsg ? th.danger : th.muted, th.surface);
        System.drawString(statusMsg || "[ESC/X] Exit  [Tap] Open & Inspect .ttf", 8, SH - 14, 1);

        if (USE_SPRITE) {
            System.bindSprite(false);
            System.pushSprite(0, 0);
        }
    }

    // =========================================================================
    // INPUT HANDLING
    // =========================================================================
    function handleAction(rg) {
        if (rg.act === "EXIT") running = false;
        else if (rg.act === "THEME") { themeIdx = (themeIdx + 1) % THEMES.length; dirty = true; }
        else if (rg.act === "PICK") pickTTFWithDialog();
        else if (rg.act === "REFRESH") { refreshTTFFiles(); dirty = true; }
        else if (rg.act === "OPEN_FILE") {
            if (selectedFileIdx === rg.idx) openTTFFile(ttfFiles[rg.idx].path);
            else { selectedFileIdx = rg.idx; dirty = true; }
        }
        else if (rg.act === "VIEW_0") { activeView = VIEW_BROWSER; dirty = true; }
        else if (rg.act === "VIEW_1") { activeView = VIEW_PREVIEW; dirty = true; }
        else if (rg.act === "VIEW_2") { activeView = VIEW_TYPE; dirty = true; }
        else if (rg.act === "VIEW_3") { activeView = VIEW_GLYPHS; dirty = true; }
        else if (rg.act === "SZ_UP") { sampleSize = Math.min(48, sampleSize + 4); dirty = true; }
        else if (rg.act === "SZ_DN") { sampleSize = Math.max(12, sampleSize - 4); dirty = true; }
        else if (rg.act === "PRESET") { presetIdx = (presetIdx + 1) % presets.length; customText = presets[presetIdx]; dirty = true; }
        else if (rg.act === "CLEAR") { customText = ""; dirty = true; }
        else if (rg.act === "GLYPH") { selectedGlyphIdx = rg.idx; dirty = true; }
    }

    var touchWasDown = false;
    function pollInputs() {
        if (System.getTouch) {
            var t = System.getTouch();
            if (t && t.touched) {
                if (!touchWasDown) {
                    touchWasDown = true;
                    for (var i = hitRegions.length - 1; i >= 0; i--) {
                        var rg = hitRegions[i];
                        if (t.x >= rg.x && t.x <= rg.x + rg.w && t.y >= rg.y && t.y <= rg.y + rg.h) {
                            handleAction(rg);
                            break;
                        }
                    }
                }
            } else touchWasDown = false;
        }

        if (HAS_KBD) {
            while (true) {
                var ev = Keyboard.getEvent();
                if (!ev) break;
                var nm = ev.name || "", ch = ev.char || "";
                if (nm === "ESC" || (activeView !== VIEW_TYPE && (ch === "q" || ch === "Q"))) {
                    running = false; return;
                }
                if (activeView === VIEW_BROWSER) {
                    if (nm === "UP" && selectedFileIdx > 0) {
                        selectedFileIdx--;
                        if (selectedFileIdx < browserScroll) browserScroll = selectedFileIdx;
                        dirty = true;
                    } else if (nm === "DOWN" && selectedFileIdx < ttfFiles.length - 1) {
                        selectedFileIdx++;
                        if (selectedFileIdx >= browserScroll + maxVisibleFiles) browserScroll = selectedFileIdx - maxVisibleFiles + 1;
                        dirty = true;
                    } else if ((nm === "ENTER" || ch === "\n") && ttfFiles.length > 0) {
                        openTTFFile(ttfFiles[selectedFileIdx].path);
                    }
                } else if (activeView === VIEW_TYPE) {
                    if (nm === "BACKSPACE" || ch === "\b") {
                        if (customText.length > 0) { customText = customText.substring(0, customText.length - 1); dirty = true; }
                    } else if (nm === "TAB") {
                        activeView = VIEW_PREVIEW; dirty = true;
                    } else if (ch && ch.length === 1 && ch.charCodeAt(0) >= 32 && ch.charCodeAt(0) < 127) {
                        if (customText.length < 40) { customText += ch; dirty = true; }
                    }
                } else if (activeView === VIEW_GLYPHS) {
                    if (nm === "LEFT") { selectedGlyphIdx = (selectedGlyphIdx + GLYPH_CHARS.length - 1) % GLYPH_CHARS.length; dirty = true; }
                    else if (nm === "RIGHT") { selectedGlyphIdx = (selectedGlyphIdx + 1) % GLYPH_CHARS.length; dirty = true; }
                    else if (nm === "TAB") { activeView = VIEW_PREVIEW; dirty = true; }
                } else if (nm === "TAB") {
                    activeView = VIEW_TYPE; dirty = true;
                }
            }
        }

        if (HAS_TB && typeof Trackball.getDelta === "function") {
            var d = Trackball.getDelta();
            if (d && (Math.abs(d.dx) >= 2 || Math.abs(d.dy) >= 2)) {
                if (activeView === VIEW_BROWSER && ttfFiles.length > 0) {
                    if (d.dy < 0 && selectedFileIdx > 0) { selectedFileIdx--; if (selectedFileIdx < browserScroll) browserScroll = selectedFileIdx; dirty = true; }
                    else if (d.dy > 0 && selectedFileIdx < ttfFiles.length - 1) { selectedFileIdx++; if (selectedFileIdx >= browserScroll + maxVisibleFiles) browserScroll = selectedFileIdx - maxVisibleFiles + 1; dirty = true; }
                } else if (activeView === VIEW_GLYPHS) {
                    var step = (Math.abs(d.dx) >= Math.abs(d.dy)) ? (d.dx > 0 ? 1 : -1) : (d.dy > 0 ? 8 : -8);
                    selectedGlyphIdx = (selectedGlyphIdx + step + GLYPH_CHARS.length) % GLYPH_CHARS.length;
                    dirty = true;
                }
            }
            if (typeof Trackball.isClicked === "function" && Trackball.isClicked() && activeView === VIEW_BROWSER && ttfFiles.length > 0) {
                openTTFFile(ttfFiles[selectedFileIdx].path);
            }
        }
    }

    // Boot: check if launched with a .ttf filePath, else scan storage
    refreshTTFFiles();
    if (typeof System.getLaunchArgs === "function") {
        var args = System.getLaunchArgs();
        if (args && args.filePath) {
            openTTFFile(args.filePath);
        }
    }

    while (running) {
        pollInputs();
        if (!running) break;
        if (dirty) {
            dirty = false;
            renderUI();
        }
        System.delay(20);
    }

    if (USE_SPRITE) System.deleteSprite();
})();
