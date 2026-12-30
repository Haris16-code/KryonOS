// For tools/board_test.py: what goes wrong in an app has to end in an error, or in nothing, but never in a system that stands
// still. Each start does one of the parts below. The tool writes its name into part.txt, and it leaves the app where that has
// to work.
(function () {
    var ABSURD = [1 / 0, -1 / 0, 0 / 0, 2147483647, -2147483648, 1000000, 65536];
    var GREEN = 0x07E0;
    var W = System.screenWidth();
    var H = System.screenHeight();

    function say(text) {
        console.log("[MistakeTest] " + text);
    }

    function refused(action) {
        try {
            action();
        } catch (error) {
            return true;
        }
        return false;
    }

    function dialog(ask) {
        say("asks");
        say("answer " + JSON.stringify(ask()));
        for (var i = 0; i < 25; i++) { // the button that has closed the dialog must not end the app as well
            System.delay(40);
            System.getTouch();
        }
        say("goes on");
    }

    var DRAWINGS = {
        drawLine: function (v) { System.drawLine(5, 5, v, H, GREEN); System.drawLine(v, 70, 20, v, GREEN); },
        drawFastHLine: function (v) { System.drawFastHLine(5, 80, v, GREEN); System.drawFastHLine(v, 80, v, GREEN); },
        drawFastVLine: function (v) { System.drawFastVLine(80, 5, v, GREEN); System.drawFastVLine(80, v, v, GREEN); },
        drawRect: function (v) { System.drawRect(5, 100, v, v, GREEN); System.drawRect(v, v, 20, 20, GREEN); },
        fillRect: function (v) { System.fillRect(5, 100, v, 10, GREEN); System.fillRect(v, v, v, v, GREEN); },
        drawRoundRect: function (v) { System.drawRoundRect(9, 90, 90, v, v, GREEN); },
        fillRoundRect: function (v) { System.fillRoundRect(9, 90, v, 20, v, GREEN); },
        drawCircle: function (v) { System.drawCircle(W / 2, H / 2, v, GREEN); System.drawCircle(v, v, 20, GREEN); },
        fillCircle: function (v) { System.fillCircle(W / 2, H / 2, v, GREEN); System.fillCircle(v, v, 20, GREEN); },
        drawTriangle: function (v) { System.drawTriangle(0, 0, v, 50, 50, v, GREEN); },
        fillTriangle: function (v) { System.fillTriangle(0, 0, v, 50, 50, v, GREEN); },
        drawString: function (v) { System.drawString("THIS IS A TEST", v, v, 2); },
        createSprite: function (v) { Display.createSprite(v, 1); Display.deleteSprite(); }
    };

    function repeated(piece, times) {
        var text = "";
        for (var i = 0; i < times; i++) text += piece;
        return text;
    }

    // Each of these takes some of the stack for every step, and has thousands of steps or no end
    var DEPTHS = {
        function: function () { (function again() { [1].forEach(again); })(); },
        text: function () { var o = { toString: function () { return "" + o; } }; return "" + o; },
        stringify: function () { for (var a = [], i = 0; i < 5000; i++) a = [a]; JSON.stringify(a); },
        parse: function () { JSON.parse(repeated("[", 5000)); },
        pattern: function () { new RegExp(repeated("(", 3000) + "a" + repeated(")", 3000)); },
        words: function () { /^(?:[a-z]+ )*$/.test(repeated("word ", 5000)); },
        garbage: function () { // the search for free memory goes from one object to the next, wherever it begins
            for (var list = null, i = 0; i < 20000; i++) list = { next: list };
            var looked = 0;
            (function again() {
                try {
                    [1].forEach(again);
                } catch (error) {
                    if (looked++ < 3) Duktape.gc();
                    throw error;
                }
            })();
        }
    };

    var PARTS = {
        // How long does each drawing function take with numbers that are far outside of every display?
        numbers: function () {
            var longest = 0, name = "";
            for (var drawing in DRAWINGS) {
                say("draws " + drawing); // the last one that is named is the one that does not come back
                for (var i = 0; i < ABSURD.length; i++) {
                    var start = System.millis();
                    refused(function () { DRAWINGS[drawing](ABSURD[i]); });
                    var took = System.millis() - start;
                    if (took >= longest) {
                        longest = took;
                        name = drawing;
                    }
                }
            }
            say("longest " + longest + " ms, " + name);
        },

        // More calls within calls than the stack can hold
        depths: function () {
            var refusals = 0, count = 0;
            for (var depth in DEPTHS) {
                say("tries " + depth); // the last one that is named is the one that stops the board
                count++;
                if (refused(DEPTHS[depth])) refusals++;
            }
            say("depths " + count + ", errors " + refusals);
        },

        // Pins that no chip has. 286 is the lowest eight bits of 30, where the flash of an ESP32-S3 is. And the pins of the memory
        pins: function () {
            var chip = String(System.getInfo().chipModel);
            var pins = [-5, 200, 286, 1000].concat(/S3/.test(chip) ? [26, 30, 32] : /^ESP32(-D0|-PICO|$)/.test(chip) ? [6, 11] : []);
            var taken = pins.filter(function (pin) {
                return !refused(function () { System.gpio.pinMode(pin, System.gpio.OUTPUT); }) ||
                       !refused(function () { System.gpio.analogWrite(pin, 5); }) || PWM.setup(pin, 1000, 8) !== -1;
            });
            say("pins " + pins.length + ", taken " + (taken.join() || "none"));
        },

        // Waits that never end. They have to be left
        delay: function () { say("waits"); System.delay(2147483647); say("over"); },
        delayMicroseconds: function () { say("waits"); System.delayMicroseconds(2147483647); say("over"); },
        loop: function () { say("waits"); while (true) System.delay(10); },

        // Endless loops that never wait. In the second one an error alone does not end the app
        compute: function () { say("waits"); while (true) {} },
        computeAndCatch: function () { say("waits"); while (true) { try { while (true) {} } catch (error) {} } },

        // More memory than there is
        memory: function () {
            var piece = "0123456789", all = [];
            while (piece.length < 20000) piece += piece;
            say("fills the memory");
            while (true) all.push(piece + all.length);
        },

        // Sockets before WiFi was ever on
        network: function () {
            var socket = new WebSocket("ws://127.0.0.1:9/");
            var works = HttpServer.listen(8080) && HttpServer.isRunning();
            for (var i = 0; i < 20; i++) System.delay(20);
            HttpServer.stop();
            socket.close();
            say("server " + works);
        },

        file: function () { dialog(function () { return FS.pickFile({ title: "THIS IS A TEST" }); }); },
        text: function () { dialog(function () { return System.prompt("THIS IS A TEST", "kept"); }); },
        permission: function () { dialog(function () { return GPS.requestPermission(); }); }
    };

    System.fillScreen(0);
    System.setTextColor(0xFFFF, 0);
    System.drawString("THIS IS A TEST", 10, 60, 2); // for whoever looks at the board meanwhile
    var part = String(FS.readTextFile("/local/apps/com.kryonos.mistaketest/part.txt")).trim();
    if (PARTS[part]) PARTS[part]();
    else say("no such part: " + part);
})();
