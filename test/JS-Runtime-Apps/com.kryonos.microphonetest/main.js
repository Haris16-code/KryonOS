// ============================================================================
// KryonOS Voice Recorder
//
// Records five seconds from the microphone and plays them again. The bar shows
// how loud it is now. TONE gives the microphone something to hear.
//
// tools/board_test.py presses the same buttons and looks into the recording.
// ============================================================================

(function () {
    var SW = System.screenWidth();
    var SH = System.screenHeight();
    var RECORDING = "/local/apps/com.kryonos.microphonetest/recording.wav";
    var SECONDS = 5;

    var BLACK = System.color(0, 0, 0);
    var WHITE = System.color(255, 255, 255);
    var GREEN = System.color(0, 180, 60);
    var GREY = System.color(50, 54, 60);

    var BUTTONS = [
        { label: "RECORD", color: System.color(190, 30, 30) }, { label: "PLAY", color: System.color(20, 90, 190) },
        { label: "STOP", color: GREY }, { label: "TONE", color: GREY },
        { label: "EXIT", color: GREY }
    ];
    var ROW = 46;
    var TOP = SH - 3 * ROW;                     // of the buttons
    var allowed = false;
    var shownState = "", shownWidth = 0;
    var highest = 0;                            // level since the recording began

    for (var i = 0; i < BUTTONS.length; i++) {
        BUTTONS[i].w = SW / 2 - 12;
        BUTTONS[i].h = ROW - 8;
        BUTTONS[i].x = 8 + (i % 2) * (SW / 2);
        BUTTONS[i].y = TOP + Math.floor(i / 2) * ROW;
    }

    function draw() {
        System.fillScreen(BLACK);
        System.setTextSize(1);
        System.setTextColor(WHITE, BLACK);
        System.drawString("Voice Recorder", 10, 10, 2);
        for (var i = 0; i < BUTTONS.length; i++) {
            var b = BUTTONS[i];
            System.fillRoundRect(b.x, b.y, b.w, b.h, 4, b.color);
            System.setTextColor(WHITE, b.color);
            System.drawString(b.label, b.x + 14, b.y + 11, 2);
        }
        System.drawRect(9, 79, SW - 18, 26, WHITE);
        shownState = "";
        shownWidth = 0;
    }

    function showState(text) {
        if (text === shownState) return;
        if (shownState === "Recording") console.log("[Recorder] highest level: " + highest);
        shownState = text;
        System.fillRect(0, 44, SW, 18, BLACK);
        System.setTextColor(WHITE, BLACK);
        System.drawString(text, 10, 44, 2);
        console.log("[Recorder] " + text);
    }

    // Only the part that has changed is drawn
    function showLevel(level) {
        var width = Math.round(level * (SW - 20) / 100);
        if (width > shownWidth) System.fillRect(10 + shownWidth, 80, width - shownWidth, 24, GREEN);
        else if (width < shownWidth) System.fillRect(10 + width, 80, shownWidth - width, 24, BLACK);
        shownWidth = width;
    }

    function pressed(touch) {
        for (var i = 0; i < BUTTONS.length; i++) {
            var b = BUTTONS[i];
            if (touch.x >= b.x && touch.x < b.x + b.w && touch.y >= b.y && touch.y < b.y + b.h) return b.label;
        }
        return "";
    }

    function allow() {
        allowed = Microphone.startStream();     // asks the first time
        Microphone.stopStream();
        draw();                                 // the question has covered the screen
        if (!allowed) {
            showState("Not allowed to listen");
            console.log("[Recorder] level without permission: " + Microphone.getLevel());
        }
    }

    function record() {
        Speaker.stop();
        var started = Microphone.record(RECORDING, SECONDS);  // asks if the answer was "Deny" before
        if (!allowed) draw();
        highest = 0;
        if (started) allowed = true;
        else showState("Not recorded");
    }

    draw();
    console.log("[Recorder] microphone: " + Device.hasMicrophone());
    if (!Device.hasMicrophone()) {
        showState("This board has no microphone");
        System.delay(3000);
        return;
    }
    allow();

    var wasTouched = true;                      // by the finger that started the app
    while (true) {
        var touch = System.getTouch();
        var button = (touch.touched && !wasTouched) ? pressed(touch) : "";
        wasTouched = touch.touched;

        if (button === "EXIT") break;
        if (button === "TONE") Speaker.playTone(3000, 1000, 60);
        if (button === "PLAY" && !Microphone.isRecording()) Speaker.playWav(RECORDING);
        if (button === "STOP") {
            Microphone.stop();
            Speaker.stop();
        }
        if (button === "RECORD") record();

        if (allowed || Microphone.isRecording()) {
            var level = Microphone.getLevel();
            highest = Math.max(highest, level);
            showLevel(level);
            showState(Microphone.isRecording() ? "Recording" : Speaker.isPlaying() ? "Playing" : "Ready");
        }
        System.delay(20);
    }
    Speaker.stop();
})();
