var fs = new ActiveXObject("Scripting.FileSystemObject")
var source = fs.OpenTextFile(WScript.Arguments(0), 1)
var code = source.ReadAll()
source.Close()
code = code.replace(/^\s*\.pragma library\s*/, "")

var warnings = []
var console = { warn: function(message) { warnings.push(message) } }
eval(code)

var fallback = 17
var cases = [
    ["dynamic", 1, 2, 4, 8, fallback],
    ["portrait", 1, 2, 4, 8, 1],
    ["landscape", 1, 2, 4, 8, 2],
    ["portrait-inverted", 1, 2, 4, 8, 4],
    ["landscape-inverted", 1, 2, 4, 8, 8],
    ["unknown-lock", 1, 2, 4, 8, fallback]
]
for (var i = 0; i < cases.length; ++i) {
    var test = cases[i]
    var actual = allowedOrientations(test[0], fallback, test[1], test[2], test[3], test[4])
    if (actual !== test[5])
        throw new Error(test[0] + ": expected " + test[5] + ", got " + actual)
}
if (allowedOrientations(undefined, fallback, 1, 2, 4, 8) !== fallback ||
        allowedOrientations(null, fallback, 1, 2, 4, 8) !== fallback)
    throw new Error("Missing orientation lock did not use Aurora's default")
if (warnings.length !== 1)
    throw new Error("Unknown orientation lock was not diagnosed")

WScript.Echo("Aurora orientation policy tests passed")
