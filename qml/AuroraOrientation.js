.pragma library

function allowedOrientations(systemOrientationLock, defaultAllowedOrientations,
                             portrait, landscape, portraitInverted, landscapeInverted) {
    switch (systemOrientationLock) {
    case "portrait": return portrait
    case "landscape": return landscape
    case "portrait-inverted": return portraitInverted
    case "landscape-inverted": return landscapeInverted
    case "dynamic":
    case undefined:
    case null:
        return defaultAllowedOrientations
    default:
        console.warn("Unknown system orientation lock:", systemOrientationLock)
        return defaultAllowedOrientations
    }
}
