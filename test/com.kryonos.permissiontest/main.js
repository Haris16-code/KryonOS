// For tools/board_test.py, which presses WRITE and then answers the system's question in different ways.
//
// WRITE is where "Always Allow" appears in the question. The finger that presses it must not answer it.
(function () {
    var SW = System.screenWidth();
    var SH = System.screenHeight();
    var small = SH < 260;
    var middle = Math.floor((SH - (small ? 200 : 220)) / 2) + (small ? 131 : 146);
    var blue = System.color(20, 90, 190);

    System.fillScreen(0);
    System.fillRect(SW / 2 - 90, middle - 14, 180, 28, blue);
    System.setTextSize(1);
    System.setTextColor(System.color(255, 255, 255), blue);
    System.drawString("WRITE", SW / 2 - 20, middle - 8, 2);

    while (System.getTouch().touched) System.delay(10);  // the finger that started the app
    console.log("[PermissionTest] button " + Math.floor(SW / 2) + " " + middle);
    while (!System.getTouch().touched) System.delay(10);
    var written = FS.writeTextFile("/local/permission_test.txt", "written by the permission test");
    if (written) FS.deleteFile("/local/permission_test.txt");
    while (System.getTouch().touched) System.delay(10);  // or the home screen would take this finger
    console.log("[PermissionTest] storage " + (written ? "allowed" : "denied"));
})();
