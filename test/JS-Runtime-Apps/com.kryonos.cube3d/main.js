// KryonOS 3D Cube (Upgraded Kryon3D Engine: Z-Buffer + Textured Cube + Sky Gradient)

var SW = System.screenWidth() || 320;
var SH = System.screenHeight() || 240;

var STATE_MENU = 0;
var STATE_PLAYING = 1;
var state = STATE_MENU;

var angleX = 0.4;
var angleY = 0.0;
var angleZ = 0.2;

var lastTouchX = 0;
var lastTouchY = 0;
var isDragging = false;

var fpsFrameCount = 0;
var fpsLastTime = System.millis();
var currentFPS = 60;
var texId = -1;

function buildCubeTexture() {
    var tex = new Uint16Array(32 * 32);
    for (var y = 0; y < 32; y++) {
        for (var x = 0; x < 32; x++) {
            var border = (x < 2 || x >= 30 || y < 2 || y >= 30);
            var diag = (x === y || x === 31 - y);
            var check = (((x >> 2) ^ (y >> 2)) & 1);
            if (border) tex[y * 32 + x] = CYAN;
            else if (diag) tex[y * 32 + x] = YELLOW;
            else tex[y * 32 + x] = check ? 0x2128 : 0x18E5;
        }
    }
    return Kryon3D.createTexture(32, 32, tex);
}

function drawMenu() {
    System.fillScreen(BLACK);
    System.drawRect(10, 10, SW - 20, SH - 20, CYAN);
    System.drawRect(12, 12, SW - 24, SH - 24, BLUE);

    System.setTextColor(GREEN, BLACK);
    System.drawString("3D Cube", ((SW - 130) * 0.5) | 0, (SH * 0.18) | 0, 4);

    System.setTextColor(WHITE, BLACK);
    System.drawString("Kryon3D Z-Buffer + UV", ((SW - 170) * 0.5) | 0, (SH * 0.32) | 0, 2);

    var btnW = 140;
    var btnH = 46;
    var btnX = ((SW - btnW) * 0.5) | 0;
    var btnY = (SH * 0.54) | 0;

    System.fillRoundRect(btnX, btnY, btnW, btnH, 8, RED);
    System.drawRoundRect(btnX, btnY, btnW, btnH, 8, WHITE);
    System.setTextColor(WHITE, RED);
    System.drawString("START", btnX + 34, btnY + 12, 4);

    System.setTextColor(DARKGREY, BLACK);
    System.drawString("Drag finger to rotate", ((SW - 160) * 0.5) | 0, (SH * 0.82) | 0, 2);
}

function start3D() {
    if (!Kryon3D.begin(SW, SH, 16)) {
        System.fillScreen(BLACK);
        System.setTextColor(RED, BLACK);
        System.drawString("Kryon3D begin failed!", 20, 100, 2);
        System.delay(1500);
        return false;
    }
    Kryon3D.enableZBuffer(true);
    Kryon3D.setCamera(0, 0, -4.2, 0, 0, 0, 60);
    Kryon3D.setLight(0.45, 0.70, -0.55, 0.35, 0.65);
    Kryon3D.setShadingMode(1);
    texId = buildCubeTexture();
    return true;
}

drawMenu();

while (true) {
    var frameStart = System.millis();
    var t = System.getTouch();

    if (t.touched && t.x < (SW - 40)) {
        if (state === STATE_MENU) {
            var btnW = 140;
            var btnH = 46;
            var btnX = ((SW - btnW) * 0.5) | 0;
            var btnY = (SH * 0.54) | 0;

            if (t.x >= btnX && t.x <= (btnX + btnW) && t.y >= btnY && t.y <= (btnY + btnH)) {
                if (start3D()) {
                    state = STATE_PLAYING;
                    fpsLastTime = System.millis();
                    fpsFrameCount = 0;
                }
                System.delay(200);
            }
        } else if (state === STATE_PLAYING) {
            if (!isDragging) {
                isDragging = true;
                lastTouchX = t.x;
                lastTouchY = t.y;
            } else {
                var dx = t.x - lastTouchX;
                var dy = t.y - lastTouchY;
                if (FastMath.hypot(dx, dy) < 113.13) {
                    angleY += dx * 0.02;
                    angleX += dy * 0.02;
                }
                lastTouchX = t.x;
                lastTouchY = t.y;
            }
        }
    } else {
        isDragging = false;
    }

    if (state === STATE_PLAYING) {
        if (!isDragging) {
            angleX += 0.035;
            angleY += 0.025;
            angleZ += 0.010;
        }

        Kryon3D.clear(0x0841);
        Kryon3D.drawSkyGradient(0x0011, 0x0842, 0x10A4);
        if (texId >= 0) {
            Kryon3D.drawTexturedCube(0, 0, 0, 1.9, 1.9, 1.9, angleX, angleY, angleZ, texId, 0x3F);
        } else {
            Kryon3D.drawCube(0, 0, 0, 1.9, 1.9, 1.9, angleX, angleY, angleZ, CYAN, true);
        }

        System.setTextColor(GREEN, BLACK);
        System.drawString("FPS: " + currentFPS + " ", 10, 8, 2);
        System.setTextColor(CYAN, BLACK);
        System.drawString("Kryon3D", SW - 76, 8, 2);

        Kryon3D.render(0, 0);

        fpsFrameCount++;
        var now = System.millis();
        var elapsed = now - fpsLastTime;
        if (elapsed >= 500) {
            currentFPS = ((fpsFrameCount * 1000) / elapsed) | 0;
            fpsFrameCount = 0;
            fpsLastTime = now;
        }
    }

    var frameDuration = System.millis() - frameStart;
    if (frameDuration < 16) System.delay(16 - frameDuration);
    else System.delay(1);
}
