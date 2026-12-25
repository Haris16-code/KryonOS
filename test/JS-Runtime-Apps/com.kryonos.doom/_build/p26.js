
    // =========================================================================
    // 26. HARDWARE 3D ENGINE CONTROLLER  (Kryon3D Native C++ Integration)
    // -------------------------------------------------------------------------
    //  All 3D geometric transformations, backface culling, depth sorting, and
    //  rasterization are handled natively by the ESP32 kernel.
    // =========================================================================
    var RS = 1;
    var RW = VIEW_W;
    var RH = VIEW_H;

    function Renderer_setup() {
        RS = CFG.renderScale | 0;
        if (RS < 1) RS = 1;
        if (RS > 3) RS = 3;
        RW = Math.ceil(VIEW_W / RS);
        RH = Math.ceil(VIEW_H / RS);
        if (G3D && G3D.setViewport) {
            try { G3D.setViewport(0, 0, SCREEN_W, VIEW_H); } catch (e) { }
        }
        if (G3D && G3D.setLight) {
            try { G3D.setLight(0.5, 1.0, -0.7, 0.35, 0.65); } catch (e2) { }
        }
        if (G3D && G3D.setFog) {
            try { G3D.setFog(true, PAL[C_INK], 6.0, 18.0); } catch (e3) { }
        }
    }

    var camDirX = 0, camDirZ = -1;

    function Renderer_setupCamera() {
        if (!G3D || !G3D.setCamera) return;
        var ang = Player.angle + Player.shakeAngle;
        var cx = Player.x;
        var cz = -Player.y;
        var cy = 0.5 + (Player.bobCos * 0.08) + (Player.shakeY * 0.02);
        camDirX = FM.cos(ang);
        camDirZ = -FM.sin(ang);
        var tx = cx + camDirX * 4.0;
        var ty = cy;
        var tz = cz + camDirZ * 4.0;
        var fov = IS_LANDSCAPE ? 72 : 62;
        G3D.setCamera(cx, cy, cz, tx, ty, tz, fov);
    }
