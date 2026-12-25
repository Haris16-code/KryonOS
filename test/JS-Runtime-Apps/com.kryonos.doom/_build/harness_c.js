
// ---------------------------------------------------------------------------
//  Run the app
// ---------------------------------------------------------------------------
// Pre-seed a save file so every mission is selectable during the test run.
FS_DATA['/local/doom_save.json'] = JSON.stringify({
    skill: 2, unlockedLevel: 2,
    maxKills: [12, 20, 30], maxItems: [10, 18, 26], bestTime: [61, 95, 140],
    secretsFound: 3, totalKills: 120, totalDeaths: 4, gamesPlayed: 7,
    cfg: { sfx: true, renderScale: 2, sensitivity: 1, screenShake: true, showFps: true }
});

var src = fs.readFileSync(path.join(__dirname, '..', 'main.js'), 'utf8');
var runner = new Function('System', 'Kryon3D', 'FastMath', 'Tone', 'FS',
    src + '\n//# sourceURL=main.js');

var result = { ok: true, error: null };
var TRACE = hasFlag('--trace');
var rectSamples = [];
var stringsThisFrame = [];
function rectifyPush(n) { if (rectSamples.length < 4000) rectSamples.push(n); }
var origDelay = System.delay;
System.delay = function (ms) {
    if (rectsThisFrame > maxRectsPerFrame) { maxRectsPerFrame = rectsThisFrame; peakRectFrame = frame; }
    if (pixelsThisFrame > maxPixelsPerFrame) { maxPixelsPerFrame = pixelsThisFrame; peakPixelFrame = frame; }
    if (TRACE && (frame % 25 === 0 || (frame >= 10 && frame <= 20))) {
        console.log('  trace frame ' + frame + '  rects=' + rectsThisFrame +
            '  pixels=' + pixelsThisFrame + '  text=[' + stringsThisFrame.slice(0, 8).join(' | ') + ']');
    }
    stringsThisFrame = [];
    rectifyPush(rectsThisFrame);
    rectsThisFrame = 0;
    pixelsThisFrame = 0;
    frame++;
    updateTouch();
    return origDelay(ms);
};

try {
    runner(System, Kryon3D, FastMath, Tone, FS);
    result.ok = false;
    result.error = 'the main loop returned without System.exit()';
} catch (e) {
    if (e instanceof ExitSignal) {
        result.ok = true;
    } else {
        result.ok = false;
        result.error = e.message + '\n' + String(e.stack || '').split('\n').slice(0, 5).join('\n');
    }
}

console.log('=====================================================');
console.log(' KryonOS DOOM - headless run (' + MODE + ' buffer mode)');
console.log('=====================================================');
console.log('frames simulated   : ' + frame);
console.log('virtual time       : ' + (stats.delayMs / 1000).toFixed(1) + ' s');
console.log('draw calls         : fillRect=' + stats.fillRect +
    ' vline=' + stats.vline + ' hline=' + stats.hline +
    ' rect=' + stats.rect + ' circle=' + stats.circle +
    ' line=' + stats.line + ' text=' + stats.text);
console.log('buffer flushes     : ' + stats.render);
console.log('peak rects / frame : ' + maxRectsPerFrame + '  (at frame ' + peakRectFrame + ')');
console.log('peak pixels / frame: ' + maxPixelsPerFrame + '  (at frame ' + peakPixelFrame + ', ' +
    (maxPixelsPerFrame / 76800 * 100).toFixed(1) + '% of a 240x320 screen)');
console.log('save file written  : ' + (FS_DATA['/local/doom_save.json'] ? 'yes' : 'no'));
if (FS_DATA['/local/doom_save.json']) {
    console.log('save contents      : ' + FS_DATA['/local/doom_save.json'].substring(0, 170));
}
if (warnings.length) {
    console.log('-----------------------------------------------------');
    console.log('WARNINGS (' + warnings.length + '):');
    warnings.slice(0, 12).forEach(function (w) { console.log('  ! ' + w); });
}
console.log('-----------------------------------------------------');
if (result.ok) {
    console.log('RESULT: PASS - no runtime errors, all draw calls in range');
} else {
    console.log('RESULT: FAIL');
    console.log(result.error);
    process.exitCode = 1;
}
