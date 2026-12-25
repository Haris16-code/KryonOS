
    // =========================================================================
    //  7. TOUCH INPUT MANAGER (single point resistive panel)
    // -------------------------------------------------------------------------
    //   Left half of the 3D viewport  = virtual movement stick (appears on tap)
    //   Right half of the 3D viewport = swipe to look around, quick tap fires
    //   Status bar control deck       = FIRE / USE / WPN / MAP / MENU buttons
    //   NOTE: the OS reserves the top-right 40x200 corner as a force-close
    //         gesture, so no game control is ever placed there.
    // =========================================================================
    var TOUCH_STICK_MAX = 42;

    var Touch = {
        down: false,
        px: 0, py: 0, ox: 0, oy: 0, lx: 0, ly: 0,
        age: 0,
        moved: false,
        zone: 0,                 // 0 none, 1 move stick, 2 look / fire
        moveFwd: 0,
        moveSide: 0,
        turnDelta: 0,
        tapFire: false,
        tapped: false,
        lastTapMs: 0,

        update: function (dtMs) {
            this.turnDelta = 0;
            this.tapFire = false;
            this.tapped = false;

            var t = null;
            try { t = System.getTouch(); } catch (e) { t = null; }

            if (!t || typeof t.touched === "undefined") {
                this.down = false;
                this.moveFwd = 0;
                this.moveSide = 0;
                return;
            }

            var tx = t.x | 0, ty = t.y | 0;

            if (t.touched) {
                if (!this.down) {
                    this.down = true;
                    this.moved = false;
                    this.age = 0;
                    this.px = tx; this.py = ty;
                    this.ox = tx; this.oy = ty;
                    this.lx = tx; this.ly = ty;
                    if (ty < VIEW_H) this.zone = (tx < (VIEW_W >> 1)) ? 1 : 2;
                    else this.zone = 0;                 // status deck owns the rest
                } else {
                    this.age += dtMs;
                    if (FM.abs(tx - this.ox) > 7 || FM.abs(ty - this.oy) > 7) this.moved = true;
                    if (this.zone === 2) {
                        this.turnDelta += (tx - this.lx) * 0.0035 * CFG.sensitivity;
                    }
                }
                this.px = tx; this.py = ty;
                this.lx = tx; this.ly = ty;

                if (this.zone === 1) {
                    this.moveSide = FM.clamp((tx - this.ox) / TOUCH_STICK_MAX, -1, 1);
                    this.moveFwd  = FM.clamp(-(ty - this.oy) / TOUCH_STICK_MAX, -1, 1);
                } else {
                    this.moveFwd = 0; this.moveSide = 0;
                }
            } else {
                if (this.down) {
                    var now = nowMs();
                    if (this.zone === 2 && !this.moved && this.age < 320) this.tapFire = true;
                    // Debounce: reject noisy electrical releases < 25ms and rate limit taps to >= 180ms
                    if (!this.moved && this.age >= 25 && (now - this.lastTapMs >= 180)) {
                        this.tapped = true;
                        this.lastTapMs = now;
                    }
                }
                this.down = false;
                this.zone = 0;
                this.moveFwd = 0;
                this.moveSide = 0;
            }
        },

        // Consume a latched short tap (every menu screen uses this).
        consumeTap: function () {
            if (this.tapped) { this.tapped = false; return true; }
            return false;
        },

        clearLatches: function () {
            this.tapFire = false;
            this.tapped = false;
            this.turnDelta = 0;
            this.lastTapMs = nowMs();
        }
    };
