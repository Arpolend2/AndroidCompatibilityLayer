.pragma library

var lastBody = ""
var lastTime = 0

// Several notices can be bound to the same error; publish it once.
function claim(body, now) {
    if (body === lastBody && now - lastTime < 3000)
        return false
    lastBody = body
    lastTime = now
    return true
}
