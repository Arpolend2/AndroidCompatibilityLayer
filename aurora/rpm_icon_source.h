#ifndef ANDROID_COMPATIBILITY_LAYER_AURORA_RPM_ICON_SOURCE_H
#define ANDROID_COMPATIBILITY_LAYER_AURORA_RPM_ICON_SOURCE_H

#include "../core/include/megler.h"
#include "rpm_icon.h"

#include <QByteArray>
#include <QImage>
#include <QString>
#include <limits>

namespace RpmIcon {

inline bool adaptiveLayers(const QString &apk, const QString &splits, QImage *foreground, QImage *background)
{
    *foreground = QImage();
    *background = QImage();
    uint8_t *fg = nullptr, *bg = nullptr;
    size_t fgSize = 0, bgSize = 0;
    const QByteArray apkPath = apk.toUtf8(), splitsPath = splits.toUtf8();
    const bool found = megler_apk_adaptive_icon_splits(apkPath.constData(), splitsPath.constData(),
                                                       &fg, &fgSize, &bg, &bgSize);
    if (found && fg && bg && fgSize <= size_t(std::numeric_limits<int>::max()) &&
        bgSize <= size_t(std::numeric_limits<int>::max())) {
        foreground->loadFromData(fg, int(fgSize), "PNG");
        background->loadFromData(bg, int(bgSize), "PNG");
    }
    if (fg) megler_free(fg);
    if (bg) megler_free(bg);
    if (!found || foreground->isNull() || background->isNull()) {
        if (found) diagnostic("RPM icon style: adaptive layer decode failed; using original", true);
        *foreground = QImage();
        *background = QImage();
        return false;
    }
    return true;
}

}
#endif
