
    // =========================================================================
    // 39. ON-SCREEN CONTROL DECK
    // =========================================================================
    var BTN_TURN_L = 0, BTN_TURN_R = 1, BTN_FIRE = 2, BTN_USE = 3;
    var BTN_WPN = 4, BTN_MAP = 5, BTN_MENU = 6, NUM_BUTTONS = 7;

    var BTN = new Array(NUM_BUTTONS);
    var Btn = { held: [false, false, false, false, false, false, false] };

    function HUD_layoutButtons() {
        if (IS_LANDSCAPE) {
            // T-Deck Plus landscape: quick touch pads on right edge
            for (var k = 0; k < NUM_BUTTONS; k++) BTN[k] = [0, 0, 0, 0, ""];
            BTN[BTN_WPN]  = [162, PANEL_Y, 44, PANEL_H, "WPN"];
            BTN[BTN_MAP]  = [276, PANEL_Y, 20, PANEL_H, "M"];
            BTN[BTN_MENU] = [298, PANEL_Y, 20, PANEL_H, "P"];
            return;
        }

        var y = PANEL_Y + PANEL_H + 2;
        var h = SCREEN_H - y - 2;
        if (h < 20) h = 20;
        var hh = Math.floor(h / 2) - 1;
        BTN[BTN_TURN_L] = [2, y, 40, h, "<"];
        BTN[BTN_TURN_R] = [46, y, 40, h, ">"];
        BTN[BTN_FIRE]   = [90, y, 62, h, "FIRE"];
        BTN[BTN_USE]    = [156, y, 40, hh, "USE"];
        BTN[BTN_WPN]    = [200, y, 38, hh, "WPN"];
        BTN[BTN_MAP]    = [156, y + hh + 2, 40, h - hh - 2, "MAP"];
        BTN[BTN_MENU]   = [200, y + hh + 2, 38, h - hh - 2, "MENU"];
    }

    function HUD_drawButton(i, pressed) {
        var b = BTN[i];
        if (!b || b[2] <= 0 || b[3] <= 0) return;
        var body = pressed ? PAL[C_GOLD] : PAL[C_GRAY];
        var light = pressed ? PAL[C_CREAM] : PAL[C_LTGRAY];
        var dark = pressed ? PAL[C_BROWN] : PAL[C_DKGRAY];
        var txt = pressed ? PAL[C_BLACK] : PAL[C_WHITE];
        if (i === BTN_FIRE) {
            body = pressed ? PAL[C_BRIGHTRED] : PAL[C_MAROON];
            light = pressed ? PAL[C_PINK] : PAL[C_RED];
            dark = PAL[C_DKRED];
        }
        bevelPanel(b[0], b[1], b[2], b[3], body, light, dark);
        var f = (i === BTN_FIRE) ? 2 : (b[2] < 40 ? 1 : 2);
        var th = (f === 2) ? 14 : 8;
        drawTextC(b[4], b[0] + (b[2] >> 1), b[1] + ((b[3] - th) >> 1), txt, f);
    }

    var lastBtnHeld = [false, false, false, false, false, false, false];
    var ctrlDirty = true;

    function HUD_drawControls() {
        if (IS_LANDSCAPE) return; // Landscape status bar already has full controls
        var i, changed = ctrlDirty;
        if (!changed) {
            for (i = 0; i < NUM_BUTTONS; i++) {
                if (Btn.held[i] !== lastBtnHeld[i]) { changed = true; break; }
            }
        }
        if (!changed) return;
        ctrlDirty = false;
        hudPushedThisFrame = true;
        for (i = 0; i < NUM_BUTTONS; i++) {
            lastBtnHeld[i] = Btn.held[i];
            HUD_drawButton(i, Btn.held[i]);
        }
    }

    function HUD_buttonAt(x, y) {
        for (var i = 0; i < NUM_BUTTONS; i++) {
            var b = BTN[i];
            if (b && b[2] > 0 && b[3] > 0 && pointInRect(x, y, b[0], b[1], b[2], b[3])) return i;
        }
        return -1;
    }

    // =========================================================================
    // 40. GAMEPLAY INPUT ROUTING (Keyboard + Trackball + Touch)
    // =========================================================================
    var GameInput = {
        fireDown: false,
        usePressed: false,
        turnLeft: false,
        turnRight: false,
        turnDelta: 0,
        moveFwd: 0,
        moveSide: 0,
        weaponSelect: -1,
        weaponCycle: 0,
        mapToggle: false,
        menuRequest: false
    };
    var prevBtn = -1;

    function HUD_updateInput() {
        var i;
        for (i = 0; i < NUM_BUTTONS; i++) Btn.held[i] = false;
        GameInput.turnLeft = false;
        GameInput.turnRight = false;
        GameInput.fireDown = false;
        GameInput.moveFwd = 0;
        GameInput.moveSide = 0;

        // 1. Modern Keyboard HAL (T-Deck Plus / Hardware Keyboard)
        if (typeof Keyboard !== "undefined" && Keyboard.getKey) {
            var k = Keyboard.getKey();
            while (k !== null) {
                if (k === "w" || k === "W") GameInput.moveFwd = 1.0;
                else if (k === "s" || k === "S") GameInput.moveFwd = -1.0;
                else if (k === "a" || k === "A") GameInput.moveSide = -1.0;
                else if (k === "d" || k === "D") GameInput.moveSide = 1.0;
                else if (k === " " || k === "\r" || k === "\n") GameInput.fireDown = true;
                else if (k === "e" || k === "E") GameInput.usePressed = true;
                else if (k === "q" || k === "Q") GameInput.weaponCycle = 1;
                else if (k === "m" || k === "M" || k === "\t") GameInput.mapToggle = true;
                else if (k === "p" || k === "P" || k === "\x1b") GameInput.menuRequest = true;
                else if (k >= "1" && k <= "5") GameInput.weaponSelect = (k.charCodeAt(0) - 49);
                k = Keyboard.getKey();
            }
        }

        // 2. Modern Trackball HAL (T-Deck Plus 5-way Trackball Aiming & Shooting)
        if (typeof Trackball !== "undefined" && Trackball.getDelta) {
            var delta = Trackball.getDelta();
            if (delta && delta.dx !== 0) {
                GameInput.turnDelta += delta.dx * 0.05 * CFG.sensitivity;
            }
            if (delta && delta.dy !== 0) {
                GameInput.moveFwd += (delta.dy < 0 ? 0.9 : -0.9);
            }
            if (Trackball.isClicked && Trackball.isClicked()) {
                GameInput.fireDown = true;
            }
        }

        // 3. Touch Screen Controls
        var pressed = Touch.down && Touch.py >= SB_Y;
        var b = -1;
        if (pressed) b = HUD_buttonAt(Touch.px, Touch.py);

        if (b >= 0) {
            Btn.held[b] = true;
            if (b === BTN_TURN_L) GameInput.turnLeft = true;
            else if (b === BTN_TURN_R) GameInput.turnRight = true;
            else if (b === BTN_FIRE) GameInput.fireDown = true;
            else if (b !== prevBtn) {
                if (b === BTN_USE) GameInput.usePressed = true;
                else if (b === BTN_WPN) GameInput.weaponCycle = 1;
                else if (b === BTN_MAP) GameInput.mapToggle = true;
                else if (b === BTN_MENU) GameInput.menuRequest = true;
            }
            prevBtn = b;
        } else {
            prevBtn = -1;
        }

        // Tapping the weapon or ammo panel also cycles the weapon
        if (tapNow && PAN_WEAPON && pointInRect(tapX, tapY, PAN_WEAPON[0], PAN_WEAPON[1], PAN_WEAPON[2], PAN_WEAPON[3])) {
            GameInput.weaponCycle = 1;
        } else if (tapNow && PAN_AMMO && pointInRect(tapX, tapY, PAN_AMMO[0], PAN_AMMO[1], PAN_AMMO[2], PAN_AMMO[3])) {
            GameInput.weaponCycle = 1;
        }
    }

    // Menu / map buttons work in every in-game state, so they are handled once
    // per frame before the frame is drawn.
    function Game_handleMenuButtons() {
        if (!World.loaded) return;

        if (GameInput.mapToggle) {
            GameInput.mapToggle = false;
            sbDirty = true;
            ctrlDirty = true;
            if (Game_state === ST_PLAY) Game_state = ST_MAP;
            else if (Game_state === ST_MAP) Game_state = ST_PLAY;
        }
        if (GameInput.menuRequest) {
            GameInput.menuRequest = false;
            sbDirty = true;
            ctrlDirty = true;
            if (Game_state === ST_PLAY) Game_state = ST_PAUSE;
            else if (Game_state === ST_MAP) Game_state = ST_PAUSE;
            else if (Game_state === ST_PAUSE) Game_state = ST_PLAY;
            else if (Game_state === ST_OPTS_PAUSE) Game_state = ST_PAUSE;
        }
        // tapping anywhere on the automap resumes play
        if (Game_state === ST_MAP && tapNow && HUD_buttonAt(tapX, tapY) < 0) {
            sbDirty = true;
            ctrlDirty = true;
            Game_state = ST_PLAY;
        }
    }
