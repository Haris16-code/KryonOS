// For tools/board_test.py, which reads the screen before, during and after each notification.
//
// A notification has to be seen whole over whatever the app draws and however it draws it, and the picture has to be
// complete again when it is gone. A tap anywhere goes on to the next step. The same as a WebAssembly app:
// com.kryonos.notificationtest.wasm.
(function () {
    var SW = System.screenWidth();
    var SH = System.screenHeight();
    var TITLE = 72; // rows above a sprite that does not fill the screen: the notification fits in there
    var HERE = "/local/apps/com.kryonos.notificationtest/";
    var way; // the one that is tested

    function say(text) { console.log("[NotificationTest] " + text); }

    // No two squares beside each other are the same, so a picture that has moved is noticed too.
    function squares(height, shade) {
        for (var y = 0; y < height; y += 8) {
            for (var x = 0; x < SW; x += 16) {
                System.fillRect(x, y, 16, 8, System.color((x * 5 + shade) & 255, (y * 7 + 40) & 255, ((x + y) * 3) & 255));
            }
        }
    }

    function picture(shade) {
        System.fillScreen(System.color(20, 40, 90));
        squares(96, shade);
        System.setTextSize(1);
        System.setTextColor(System.color(255, 255, 255), System.color(20, 40, 90));
        System.drawString("THIS IS A TEST", 10, 120, 4); // for whoever looks at the board meanwhile
        System.drawString(way.name, 10, 150, 2);
    }

    function sprite(top, shade) {
        System.fillScreen(0);
        squares(TITLE, 0);
        if (!System.createSprite(SW, SH - top)) return false;
        System.bindSprite(true);
        picture(shade);
        System.pushSprite(0, top);
    }

    function smallSprite() {
        picture(0);
        if (!System.createSprite(40, 24)) return false;
        System.bindSprite(true);
        System.fillScreen(System.color(255, 200, 0));
        System.fillRect(8, 6, 24, 12, System.color(200, 0, 0));
        System.bindSprite(false);
        System.pushSprite(60, 16);
    }

    // prepare: draws the picture, false if there is no memory for it. round: what the app does in its main loop; it is
    // told how often it was called since the notification came, and 0 when the picture has to be as it was before.
    // over: it draws straight over the notification, which is there again a moment later. So it stops before the screen
    // is read.
    var ways = [
        { name: "Shapes and text", prepare: function () { picture(0); } },
        { name: "A picture file", prepare: function () { picture(0); return System.drawPNG(HERE + "picture.png", 16, 14); } },
        { name: "Text that changes below it", over: true, prepare: function () { picture(0); },
          round: function (count) { System.setTextColor(System.color(255, 255, 255), 0); System.drawString("" + count % 10, 40, 20, 2); } },
        { name: "A sprite, pushed once", prepare: function () { return sprite(0, 128); } },
        { name: "A sprite, pushed all the time", prepare: function () { return sprite(0, 128); },
          round: function () { System.pushSprite(0, 0); } },
        { name: "A sprite below a title, pushed once", prepare: function () { return sprite(TITLE, 128); } },
        { name: "A sprite below a title, pushed all the time", prepare: function () { return sprite(TITLE, 128); },
          round: function () { System.pushSprite(0, TITLE); } },
        { name: "A sprite that covers half of it", prepare: function () { return sprite(26, 128); },
          round: function () { System.pushSprite(0, 26); } },
        { name: "A small sprite over a picture", prepare: smallSprite },
        { name: "A small sprite that moves", over: true, prepare: smallSprite,
          round: function (count) { System.fillRect(100, 16, 60, 24, 0); System.pushSprite(100 + count % 20, 16); } },
        { name: "Something drawn over a sprite", prepare: function () {
            if (sprite(0, 128) === false) return false;
            System.bindSprite(false);
            System.fillRect(30, 12, 60, 20, System.color(255, 0, 0));
        } },
        { name: "A 3D picture, sent all the time", prepare: function () {
            if (!Kryon3D.begin(SW, SH)) return false;
            picture(64);
            Kryon3D.render(0, 0);
        }, round: function () { Kryon3D.render(0, 0); }, end: function () { Kryon3D.end(); } }
    ];

    function round(count) {
        if (way.round && (count > 0 || !way.over)) way.round(count);
        var touched = System.getTouch().touched;
        System.delay(20);
        return touched;
    }

    function waitForTap() {
        while (round(0)) { }
        while (!round(0)) { }
        while (round(0)) { }
    }

    for (var i = 0; i < ways.length; i++) {
        way = ways[i];
        if (way.prepare() === false) {
            say("no memory for: " + way.name);
        } else {
            if (way.over) way.round(0);
            say("picture: " + way.name);
            waitForTap();

            // The first one goes by itself, the others are sent away after the tap
            var id = System.notify("Notification", "It is seen over everything", "info", i === 0 ? 5000 : 15000, false);
            for (var count = 1, start = System.millis(); System.millis() - start < 700; count++) round(count);
            if (way.over) way.round(0);
            for (; System.millis() - start < 900;) round(0);
            say("shown");
            waitForTap();
            if (i > 0) System.notify.dismiss(id);

            while (System.notify.isActive()) round(0);
            for (start = System.millis(); System.millis() - start < 200;) round(0);
            say("over");
            waitForTap();
        }
        if (way.end) way.end();
        System.deleteSprite();
    }

    // It comes and goes while the app waits, not when the app has waited
    way = { name: "An app that waits for two seconds" };
    picture(0);
    say("picture: " + way.name);
    waitForTap();
    System.notify("Notification", "It is seen over everything", "info", 500, false);
    System.delay(2000);
    say("waited");
    waitForTap();
    say("done");
})();
