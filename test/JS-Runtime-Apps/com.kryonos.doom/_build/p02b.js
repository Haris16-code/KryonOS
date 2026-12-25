
    // =========================================================================
    //  4. ON-SCREEN TEXT & PANEL HELPERS (hardware pixel font)
    //     font 1 = 6x8 px, font 2 = 10x14 px, font 4 = 16x24 px
    // =========================================================================
    function strWidth(text, font) {
        var cw = (font === 1) ? 6 : (font === 2) ? 10 : 16;
        return text.length * cw;
    }

    function drawText(text, x, y, col, font, bg) {
        if (bg === undefined || bg === null) System.setTextColor(col);
        else System.setTextColor(col, bg);
        System.drawString(text, x, y, font || 2);
    }

    // Draw a string horizontally centred around cx.
    function drawTextC(text, cx, y, col, font, bg) {
        var f = font || 2;
        drawText(text, cx - (strWidth(text, f) >> 1), y, col, f, bg);
    }

    // Zero padded number helper ("7" -> "007")
    function pad(num, len) {
        var s = "" + num;
        while (s.length < len) s = "0" + s;
        return s;
    }

    function pointInRect(px, py, x, y, w, h) {
        return (px >= x && px < x + w && py >= y && py < y + h);
    }

    // Doom style bevelled panel: dark body, light top/left, dark bottom/right.
    function bevelPanel(x, y, w, h, body, light, dark) {
        System.fillRect(x, y, w, h, body);
        System.drawFastHLine(x, y, w, light);
        System.drawFastVLine(x, y, h, light);
        System.drawFastHLine(x, y + h - 1, w, dark);
        System.drawFastVLine(x + w - 1, y, h, dark);
    }
