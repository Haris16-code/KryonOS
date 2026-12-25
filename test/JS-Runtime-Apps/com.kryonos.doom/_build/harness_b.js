
var System = {
    screenWidth: function () { return 240; },
    screenHeight: function () { return 320; },
    millis: function () { return Date.now(); },
    micros: function () { return Date.now() * 1000; },
    delay: function (ms) {
        stats.delayMs += ms;
        if (frame >= MAX_FRAMES) throw new ExitSignal();
    },
    delayMicroseconds: function () { },
    print: function (s) { process.stdout.write('[DEVICE] ' + s + '\n'); },
    getTouch: function () { return touchState; },
    getInfo: function () {
        return {
            totalRAM: 320000, freeRAM: 180000, minFreeRAM: 120000,
            maxAllocRAM: 60000, cpuFreqMHz: 240, chipModel: 'ESP32-S3',
            chipCores: 2, chipRevision: 2, flashSize: 8000000, uptimeMs: 1000
        };
    },
    color: function (r, g, b) {
        r = Math.max(0, Math.min(255, Math.round(r)));
        g = Math.max(0, Math.min(255, Math.round(g)));
        b = Math.max(0, Math.min(255, Math.round(b)));
        return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
    },
    exit: function () { throw new ExitSignal(); },
    fillScreen: function (c) {
        stats.fillScreen++;
        if (typeof c !== 'number' || isNaN(c)) fail('fillScreen bad colour ' + c);
    },
    drawPixel: function () { },
    drawLine: function (x1, y1, x2, y2) {
        stats.line++;
        if (isNaN(x1) || isNaN(y1) || isNaN(x2) || isNaN(y2)) fail('drawLine NaN coords');
    },
    drawRect: function (x, y, w, h) {
        stats.rect++;
        if (w <= 0 || h <= 0) fail('drawRect empty ' + w + 'x' + h);
    },
    fillRect: function (x, y, w, h, c) {
        stats.fillRect++;
        rectsThisFrame++;
        if (isNaN(x) || isNaN(y) || isNaN(w) || isNaN(h)) fail('fillRect NaN ' + x + ',' + y + ' ' + w + 'x' + h);
        if (w <= 0 || h <= 0) fail('fillRect empty ' + w + 'x' + h + ' at ' + x + ',' + y);
        if (typeof c !== 'number' || isNaN(c)) fail('fillRect bad colour ' + c);
        if (x < 0) fail('fillRect x<0 ' + x);
        if (y < 0) fail('fillRect y<0 ' + y);
        if (x + w > 240) warn('fillRect x overflow ' + x + '+' + w);
        if (y + h > 320) warn('fillRect y overflow ' + y + '+' + h);
        pixelsThisFrame += w * h;
    },
    drawFastVLine: function (x, y, h, c) {
        stats.vline++;
        rectsThisFrame++;
        if (isNaN(x) || isNaN(y) || isNaN(h)) fail('vline NaN');
        if (h <= 0) fail('drawFastVLine h=' + h);
        if (typeof c !== 'number' || isNaN(c)) fail('vline bad colour');
        if (x < 0 || y < 0) fail('vline negative ' + x + ',' + y);
        pixelsThisFrame += h;
    },
    drawFastHLine: function (x, y, w, c) {
        stats.hline++;
        rectsThisFrame++;
        if (isNaN(x) || isNaN(y) || isNaN(w)) fail('hline NaN');
        if (w <= 0) fail('drawFastHLine w=' + w);
        if (typeof c !== 'number' || isNaN(c)) fail('hline bad colour');
        if (x < 0 || y < 0) fail('hline negative ' + x + ',' + y);
        pixelsThisFrame += w;
    },
    drawCircle: function () { stats.circle++; },
    fillCircle: function (x, y, r) {
        stats.circle++;
        if (r <= 0) fail('fillCircle r=' + r);
    },
    setTextColor: function (fg) {
        if (typeof fg !== 'number' || isNaN(fg)) fail('setTextColor fg ' + fg);
    },
    setTextSize: function () { },
    drawString: function (s, x, y, f) {
        stats.text++;
        if (typeof s !== 'string') fail('drawString non string ' + s);
        if (!(f === 1 || f === 2 || f === 4)) fail('drawString bad font ' + f);
        if (isNaN(x) || isNaN(y)) fail('drawString NaN pos');
        if (x < 0 || y < 0) fail('drawString negative ' + x + ',' + y);
        if (stringsThisFrame.length < 40) stringsThisFrame.push(s);
    },
    createSprite: function () { return false; },
    bindSprite: function () { },
    pushSprite: function () { stats.push++; },
    deleteSprite: function () { },
    collectGarbage: function () { }
};
