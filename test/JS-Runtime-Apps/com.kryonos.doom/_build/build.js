// ============================================================================
//  KryonOS DOOM - build script
//  Concatenates the numbered source parts in _build/ into ../main.js
//  Usage:  node build.js
// ============================================================================
var fs = require('fs');
var path = require('path');

var dir = __dirname;
var out = path.join(dir, '..', 'main.js');

function sortKey(name) {
    // p07.js -> [7, ' '] ; p08b.js -> [8, 'b'] ; p22b.js -> [22, 'b']
    var m = /^p(\d+)([a-z]?)\.js$/.exec(name);
    if (!m) return null;
    return [parseInt(m[1], 10), m[2] || ' '];
}

var files = fs.readdirSync(dir).filter(function (f) {
    return sortKey(f) !== null;
}).sort(function (a, b) {
    var ka = sortKey(a), kb = sortKey(b);
    if (ka[0] !== kb[0]) return ka[0] - kb[0];
    return ka[1] < kb[1] ? -1 : (ka[1] > kb[1] ? 1 : 0);
});

var parts = [];
var total = 0;
files.forEach(function (f) {
    var src = fs.readFileSync(path.join(dir, f), 'utf8');
    total += src.length;
    parts.push(src);
});

var combined = parts.join('\n');
fs.writeFileSync(out, combined, 'utf8');

console.log('parts    : ' + files.length);
console.log('order    : ' + files.join(' '));
console.log('source   : ' + total + ' bytes');
console.log('output   : ' + out);
console.log('expected : ' + 0);
