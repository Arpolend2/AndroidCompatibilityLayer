#include "../rpm_icon.h"

#include <QColor>
#include <QCoreApplication>
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QProcess>
#include <QRadialGradient>
#include <cmath>
#include <cstdio>
#include <cstdlib>

static QStringList iconMessages;
static void captureIconMessage(QtMsgType, const QMessageLogContext &, const QString &message)
{
    iconMessages.append(message);
}

static void check(bool result, const char *message)
{
    if (!result) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}

static QImage render(const QImage &source, int size)
{
    const QImage icon = QImage::fromData(RpmIcon::png(source, size), "PNG");
    check(icon.size() == QSize(size, size), "PNG dimensions");
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x)
            check(icon.pixelColor(x, y).alpha() == 255, "opaque background and edges");
    return icon;
}

static double foregroundOpacity(const QColor &pixel, const QColor &background)
{
    const double pixelLuma = 0.2126 * pixel.red() + 0.7152 * pixel.green() + 0.0722 * pixel.blue();
    const double backgroundLuma = 0.2126 * background.red() +
                                  0.7152 * background.green() +
                                  0.0722 * background.blue();
    return (pixelLuma - backgroundLuma) / (255.0 - backgroundLuma);
}

static double relativeLuminance(const QColor &color)
{
    const auto linear = [](int channel) {
        const double value = channel / 255.0;
        return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * linear(color.red()) + 0.7152 * linear(color.green()) + 0.0722 * linear(color.blue());
}

static int previousGradientRange(int hue, bool lightBackground, int size)
{
    QImage old(size, size, QImage::Format_ARGB32_Premultiplied);
    QPainter painter(&old);
    QRadialGradient gradient(QPointF(size * 0.2, size * 0.2), size * 1.15);
    gradient.setColorAt(0, QColor::fromHsv(hue, lightBackground ? 38 : 145,
                                           lightBackground ? 248 : 185));
    gradient.setColorAt(1, QColor::fromHsv(hue, lightBackground ? 55 : 175,
                                           lightBackground ? 222 : 135));
    painter.fillRect(old.rect(), gradient);
    painter.end();
    return old.pixelColor(0, 0).lightness() - old.pixelColor(size - 1, size - 1).lightness();
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (app.arguments().value(1) == QLatin1String("--build-standalone") ||
        app.arguments().value(1) == QLatin1String("--diagnostic-direct")) {
        RpmIcon::diagnostic("RPM icon style: translucent white artwork rendered");
        return 0;
    }

    for (const QString &argument : {QStringLiteral("--build-standalone"), QStringLiteral("--diagnostic-direct")}) {
        QProcess child;
        child.start(app.applicationFilePath(), QStringList() << argument);
        check(child.waitForFinished(10000) && child.exitStatus() == QProcess::NormalExit &&
              child.exitCode() == 0, "diagnostic child completed");
        const QList<QByteArray> lines = child.readAllStandardError().split('\n');
        const QByteArray protocol("ANDROID_COMPATIBILITY_LAYER_RPM_ICON:RPM icon style: translucent white artwork rendered");
        check(lines.count(protocol) == (argument == QLatin1String("--build-standalone") ? 1 : 0),
              "standalone diagnostic protocol emitted only by builder");
    }

    QImage wide(200, 100, QImage::Format_ARGB32);
    wide.fill(Qt::red);
    QImage tall(100, 200, QImage::Format_ARGB32);
    tall.fill(Qt::blue);
    QImage square(100, 100, QImage::Format_ARGB32);
    square.fill(Qt::green);
    const int sizes[] = {86, 108, 128, 172};
    for (int size : sizes) {
        for (const QImage &source : {wide, tall, square}) {
            const QImage icon = render(source, size);
            const QColor center = icon.pixelColor(size / 2, size / 2);
            check(center.hsvSaturation() < source.pixelColor(0, 0).hsvSaturation() &&
                  center.lightness() > 100, "colored artwork becomes translucent white");
            check(icon.pixelColor(size / 10, size / 2) != center &&
                  icon.pixelColor(size / 2, size / 10) != center, "safe margins");
            if (source.width() > source.height()) {
                check(icon.pixelColor(size * 3 / 10, size / 2).lightness() >
                      icon.pixelColor(size / 2, size / 10).lightness(), "wide artwork retained");
            } else if (source.height() > source.width()) {
                check(icon.pixelColor(size / 2, size * 3 / 10).lightness() >
                      icon.pixelColor(size / 10, size / 2).lightness(), "tall artwork retained");
            }
        }

        QImage padded(100, 100, QImage::Format_ARGB32);
        padded.fill(Qt::transparent);
        for (int y = 35; y < 65; ++y)
            for (int x = 20; x < 80; ++x)
                padded.setPixelColor(x, y, QColor(100, 100, 100));
        const QImage transparent = render(padded, size);
        const QColor whiteCenter = transparent.pixelColor(size / 2, size / 2);
        check(whiteCenter.lightness() > 200,
              "translucent neutral artwork remains visibly light");
        check(transparent.pixelColor(size * 3 / 10, size / 2).lightness() > 200,
              "transparent padding removed");
        check(transparent.pixelColor(size / 2, size / 10) != whiteCenter,
              "artwork kept inside safe area");

        QImage black(20, 20, QImage::Format_ARGB32);
        black.fill(Qt::transparent);
        for (int y = 5; y < 15; ++y)
            for (int x = 5; x < 15; ++x)
                black.setPixelColor(x, y, Qt::black);
        const QImage darkArtwork = render(black, size);
        const QColor darkCenter = darkArtwork.pixelColor(size / 2, size / 2);
        QImage noArtwork(20, 20, QImage::Format_ARGB32);
        noArtwork.fill(Qt::transparent);
        const QImage darkBackdrop = render(noArtwork, size);
        check(darkCenter.lightness() > darkBackdrop.pixelColor(size / 2, size / 2).lightness(),
              "dark artwork becomes visible translucent white");

        QImage colored(100, 100, QImage::Format_ARGB32);
        colored.fill(Qt::transparent);
        for (int y = 10; y < 90; ++y) {
            for (int x = 10; x < 90; ++x)
                colored.setPixelColor(x, y, x < 50 ? QColor(255, 0, 0) : QColor(0, 0, 255));
        }
        const QImage multicolor = render(colored, size);
        const QColor redWhite = multicolor.pixelColor(size * 3 / 8, size / 2);
        const QColor blueWhite = multicolor.pixelColor(size * 5 / 8, size / 2);
        check(redWhite.hsvSaturation() < QColor(Qt::red).hsvSaturation() &&
              blueWhite.hsvSaturation() < QColor(Qt::blue).hsvSaturation() &&
              redWhite.red() > blueWhite.red(),
              "color detail becomes opacity variation in white");

        QImage translucent(10, 10, QImage::Format_ARGB32);
        translucent.fill(QColor(100, 100, 100, 128));
        const QImage blended = render(translucent, size);
        const QColor center = blended.pixelColor(size / 2, size / 2);
        check(center.lightness() > blended.pixelColor(0, 0).lightness(),
              "partial alpha is retained in white artwork");

        QImage sharp(101, 101, QImage::Format_ARGB32);
        for (int y = 0; y < sharp.height(); ++y)
            for (int x = 0; x < sharp.width(); ++x)
                sharp.setPixelColor(x, y, x < 50 ? Qt::black : Qt::white);
        const QImage smooth = render(sharp, size);
        bool intermediate = false;
        for (int x = size * 2 / 5; x < size * 3 / 5; ++x) {
            const int value = smooth.pixelColor(x, size / 2).red();
            intermediate |= value > 0 && value < 250;
        }
        check(intermediate, "downscaled artwork edges retain tonal opacity");
    }

    QImage empty(5, 5, QImage::Format_ARGB32);
    empty.fill(Qt::transparent);
    render(empty, 86);
    render(square, 1);

    QImage threeColors(100, 100, QImage::Format_ARGB32);
    threeColors.fill(Qt::transparent);
    for (int y = 8; y < 92; ++y) {
        for (int x = 8; x < 92; ++x) {
            const QColor color = y < 40 ? QColor(255, 176, 0) :
                    x < 50 ? QColor(24, 180, 24) : QColor(0, 109, 255);
            threeColors.setPixelColor(x, y, color);
        }
    }
    const QImage threeColorResult = render(threeColors, 172);
    const QColor yellowField = threeColorResult.pixelColor(86, 8);
    const QColor greenField = threeColorResult.pixelColor(8, 163);
    const QColor blueField = threeColorResult.pixelColor(163, 163);
    check(yellowField.red() > yellowField.blue() + 40 && yellowField.green() > yellowField.blue() + 40 &&
          greenField.green() > greenField.red() + 40 && blueField.blue() > blueField.red() + 40,
          "multicolor background retains yellow, green, and blue");

    QImage cameraTones(100, 100, QImage::Format_ARGB32);
    cameraTones.fill(Qt::transparent);
    for (int y = 10; y < 90; ++y) {
        for (int x = 10; x < 90; ++x) {
            QColor color = y < 50 ? QColor(99, 99, 99) : QColor(81, 81, 81);
            if (x >= 40 && x < 60 && y >= 35 && y < 65) color = Qt::white;
            if (x >= 45 && x < 55 && y >= 40 && y < 60) color = QColor(66, 133, 244);
            cameraTones.setPixelColor(x, y, color);
        }
    }
    const QImage cameraResult = render(cameraTones, 172);
    check(cameraResult.pixelColor(52, 60).red() > cameraResult.pixelColor(52, 112).red() + 15,
          "nearby gray halves remain distinguishable");

    QImage flat(100, 100, QImage::Format_ARGB32);
    flat.fill(Qt::white);
    for (int y = 30; y < 70; ++y)
        for (int x = 30; x < 70; ++x)
            flat.setPixelColor(x, y, Qt::red);
    const QImage flatOriginal = flat.copy();
    QtMessageHandler previousHandler = qInstallMessageHandler(captureIconMessage);
    const QImage flatResult = render(flat, 172);
    check(iconMessages.contains(QStringLiteral("RPM icon style: opacity levels applied")),
          "opacity levels emit a diagnostic");
    check(iconMessages.contains(QStringLiteral("RPM icon style: white backing zoomed")),
          "white backing zoom emits a diagnostic");
    check(iconMessages.contains(QStringLiteral("RPM icon style: white elements removed")),
          "white backing removal emits a diagnostic");
    iconMessages.clear();
    render(empty, 172);
    check(!iconMessages.contains(QStringLiteral("RPM icon style: white elements removed")),
          "transparent icon does not emit a white backing diagnostic");
    check(!iconMessages.contains(QStringLiteral("RPM icon style: white backing zoomed")),
          "transparent icon does not emit a white backing zoom diagnostic");
    qInstallMessageHandler(previousHandler);
    check(flat == flatOriginal, "render does not mutate input");
    const QColor flatCenter = flatResult.pixelColor(86, 86);
    check(flatCenter.hsvSaturation() < QColor(Qt::red).hsvSaturation(),
          "logo is rendered as translucent white");
    check(flatResult.pixelColor(0, 0) != flatCenter, "gradient backing surrounds icon");
    check(flatResult.pixelColor(0, 0).hsvHue() <= 2 &&
          flatResult.pixelColor(0, 0).hsvSaturation() > 200,
          "single-color artwork supplies a saturated red background");

    QImage antialiased(100, 100, QImage::Format_ARGB32);
    antialiased.fill(Qt::white);
    {
        QPainter painter(&antialiased);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(Qt::red);
        painter.drawEllipse(QRect(25, 25, 50, 50));
    }
    const QImage antialiasedResult = render(antialiased, 172);
    const QColor antialiasedCorner = antialiasedResult.pixelColor(30, 30);
    check(qAbs(antialiasedCorner.red() - antialiasedResult.pixelColor(0, 0).red()) < 15,
          "white border is replaced by the gradient");

    QImage offCenter(100, 100, QImage::Format_ARGB32);
    offCenter.fill(QColor(253, 253, 253));
    for (int y = 25; y < 75; ++y)
        for (int x = 10; x < 40; ++x)
            offCenter.setPixelColor(x, y, x >= 20 && x < 30 && y >= 40 && y < 60
                    ? QColor(Qt::white) : QColor(40, 104, 170));
    const QImage offCenterResult = render(offCenter, 172);
    check(qAbs(offCenterResult.pixelColor(116, 86).red() -
               offCenterResult.pixelColor(116, 10).red()) < 15,
          "white backing is removed");
    check(offCenterResult.pixelColor(20, 86).red() > offCenterResult.pixelColor(86, 86).red() + 20,
          "off-center artwork stays in its original position");
    check(offCenterResult.pixelColor(20, 86).red() > offCenterResult.pixelColor(35, 86).red() + 20,
          "enclosed white detail is removed");
    check(offCenterResult.pixelColor(20, 86) == QColor(Qt::white),
          "single color is fully opaque white");
    QImage rectangle(120, 60, QImage::Format_ARGB32);
    rectangle.fill(Qt::white);
    for (int y = 20; y < 40; ++y)
        for (int x = 40; x < 80; ++x)
            rectangle.setPixelColor(x, y, QColor(40, 104, 170));
    const QImage rectResult = render(rectangle, 172);
    check(rectResult.pixelColor(35, 86) == QColor(Qt::white) &&
          rectResult.pixelColor(86, 60) == QColor(Qt::white) &&
          rectResult.pixelColor(10, 86) != QColor(Qt::white) &&
          rectResult.pixelColor(86, 35) != QColor(Qt::white),
          "rectangular zoom stops at backing edge while preserving aspect ratio and center");
    QImage smallOnMatte(100, 100, QImage::Format_ARGB32);
    smallOnMatte.fill(Qt::white);
    for (int y = 40; y < 60; ++y)
        for (int x = 45; x < 55; ++x)
            smallOnMatte.setPixelColor(x, y, QColor(40, 104, 170));
    const QImage smallOnMatteResult = render(smallOnMatte, 172);
    check(smallOnMatteResult.pixelColor(86, 72) == QColor(Qt::white) &&
          smallOnMatteResult.pixelColor(86, 65) != QColor(Qt::white) &&
          smallOnMatteResult.pixelColor(50, 86) != QColor(Qt::white),
          "small artwork does not enlarge past backing boundaries");
    QImage wideMatte(120, 60, QImage::Format_ARGB32);
    wideMatte.fill(Qt::white);
    for (int y = 20; y < 40; ++y)
        for (int x = 1; x < 119; ++x)
            wideMatte.setPixelColor(x, y, QColor(40, 104, 170));
    const QImage wideMatteResult = render(wideMatte, 172);
    check(wideMatteResult.pixelColor(5, 86) == QColor(Qt::white) &&
          wideMatteResult.pixelColor(166, 86) == QColor(Qt::white) &&
          wideMatteResult.pixelColor(0, 86) != QColor(Qt::white) &&
          wideMatteResult.pixelColor(171, 86) != QColor(Qt::white),
          "zoom preserves both edges of wide artwork on a rectangular backing");
    QImage shifted(100, 100, QImage::Format_ARGB32);
    shifted.fill(Qt::white);
    for (int y = 40; y < 60; ++y)
        for (int x = 30; x < 40; ++x)
            shifted.setPixelColor(x, y, QColor(40, 104, 170));
    const QImage shiftedResult = render(shifted, 172);
    check(shiftedResult.pixelColor(55, 86) == QColor(Qt::white) &&
          shiftedResult.pixelColor(86, 86) != QColor(Qt::white),
          "zoom preserves the original center for an off-center drawing");
    QImage roundedBacking(100, 100, QImage::Format_ARGB32);
    roundedBacking.fill(Qt::transparent);
    for (int y = 0; y < 100; ++y)
        for (int x = 0; x < 100; ++x) {
            if ((x - 50) * (x - 50) + (y - 50) * (y - 50) <= 46 * 46)
                roundedBacking.setPixelColor(x, y, Qt::white);
            if (x >= 42 && x < 58 && y >= 40 && y < 60)
                roundedBacking.setPixelColor(x, y, QColor(40, 104, 170));
        }
    iconMessages.clear();
    QtMessageHandler roundedHandler = qInstallMessageHandler(captureIconMessage);
    const QImage roundedResult = render(roundedBacking, 172);
    qInstallMessageHandler(roundedHandler);
    check(iconMessages.contains(QStringLiteral("RPM icon style: white backing zoomed")) &&
          roundedResult.pixelColor(75, 86) == QColor(Qt::white) &&
          roundedResult.pixelColor(97, 86) == QColor(Qt::white) &&
          roundedResult.pixelColor(35, 86) != QColor(Qt::white),
          "rounded white backing with transparent corners is zoomed");
    QImage shadowBacking(100, 100, QImage::Format_ARGB32);
    shadowBacking.fill(Qt::transparent);
    for (int y = 8; y < 92; ++y)
        for (int x = 8; x < 92; ++x)
            shadowBacking.setPixelColor(x, y, QColor(0, 0, 0, 32));
    for (int y = 10; y < 90; ++y)
        for (int x = 10; x < 90; ++x)
            shadowBacking.setPixelColor(x, y, QColor(253, 253, 253));
    for (int y = 40; y < 60; ++y)
        for (int x = 42; x < 58; ++x)
            shadowBacking.setPixelColor(x, y, QColor(40, 104, 170));
    iconMessages.clear();
    QtMessageHandler shadowHandler = qInstallMessageHandler(captureIconMessage);
    const QImage shadowResult = render(shadowBacking, 172);
    qInstallMessageHandler(shadowHandler);
    check(iconMessages.contains(QStringLiteral("RPM icon style: white backing zoomed")) &&
          shadowResult.pixelColor(75, 86) == QColor(Qt::white) &&
          shadowResult.pixelColor(97, 86) == QColor(Qt::white) &&
          shadowResult.pixelColor(35, 86) != QColor(Qt::white),
          "translucent neutral backing shadow does not prevent zoom");
    QImage visibleFrame = shadowBacking;
    for (int y = 8; y < 92; ++y)
        for (int x = 8; x < 92; ++x)
            if (x < 10 || x >= 90 || y < 10 || y >= 90)
                visibleFrame.setPixelColor(x, y, QColor(0, 0, 0, 128));
    const QImage frameResult = render(visibleFrame, 172);
    check(frameResult.pixelColor(35, 86) != QColor(Qt::white),
          "visible translucent frame is not cropped as a backing shadow");
    QImage translucentDiagonal(100, 100, QImage::Format_ARGB32);
    translucentDiagonal.fill(Qt::transparent);
    for (int y = 8; y < 92; ++y)
        for (int x = 8; x < 92; ++x)
            translucentDiagonal.setPixelColor(x, y, QColor(0, 0, 0, 32));
    for (int y = 10; y < 90; ++y)
        for (int x = 10; x < 90; ++x)
            translucentDiagonal.setPixelColor(x, y, QColor(253, 253, 253));
    for (int i = 11; i < 89; ++i)
        translucentDiagonal.setPixelColor(i, i, QColor(0, 0, 0, 32));
    const QImage diagonalResult = render(translucentDiagonal, 172);
    check(diagonalResult.pixelColor(52, 52).red() > diagonalResult.pixelColor(52, 58).red() + 5,
          "translucent artwork crossing the interior is not removed as a backing shadow");
    for (int groups : {2, 3}) {
        QImage steps(100, 100, QImage::Format_ARGB32);
        steps.fill(Qt::white);
        for (int group = 0; group < groups; ++group)
            for (int y = 25; y < 75; ++y)
                for (int x = 10 + group * 25; x < 35 + group * 25; ++x) {
                    const int value = 64 + group * 48;
                    steps.setPixelColor(x, y, QColor(value, value, value));
                }
        const QImage stepped = render(steps, 172);
        for (int group = 0; group < groups; ++group) {
            const int x = 50 + group * 30;
            const double actual = foregroundOpacity(stepped.pixelColor(x, 86), stepped.pixelColor(x, 20));
            const double expected = (group + 1.0) / groups;
            check(std::abs(actual - expected) < 0.06, "color group opacity level");
        }
    }
    QImage mixedContrast(100, 100, QImage::Format_ARGB32);
    mixedContrast.fill(Qt::transparent);
    for (int y = 25; y < 75; ++y)
        for (int x = 10; x < 85; ++x) {
            const int value = x < 35 ? 74 : x < 60 ? 81 : 220;
            mixedContrast.setPixelColor(x, y, QColor(value, value, value));
        }
    const QImage mixedContrastResult = render(mixedContrast, 172);
    double mixedOpacity[3];
    for (int group = 0; group < 3; ++group) {
        const int x = 46 + group * 40;
        mixedOpacity[group] = foregroundOpacity(mixedContrastResult.pixelColor(x, 86),
                                                 mixedContrastResult.pixelColor(x, 20));
    }
    check(mixedOpacity[1] - mixedOpacity[0] > 0.01 &&
          mixedOpacity[1] - mixedOpacity[0] < 0.08 &&
          mixedOpacity[2] - mixedOpacity[1] > 0.35,
          "similar colors have less contrast than distant colors");
    QImage gradientElement(256, 256, QImage::Format_ARGB32);
    gradientElement.fill(Qt::transparent);
    for (int y = 40; y < 216; ++y) {
        for (int x = 20; x < 150; ++x)
            gradientElement.setPixelColor(x, y, QColor(30 + x - 20, 30, 200 - x + 20));
        for (int x = 180; x < 236; ++x)
            gradientElement.setPixelColor(x, y, QColor(0, 200, 0));
    }
    const QImage gradientOriginal = gradientElement.copy();
    iconMessages.clear();
    QtMessageHandler gradientHandler = qInstallMessageHandler(captureIconMessage);
    const QImage gradientResult = render(gradientElement, 172);
    qInstallMessageHandler(gradientHandler);
    const double gradientLeft = foregroundOpacity(gradientResult.pixelColor(34, 86), gradientResult.pixelColor(34, 10));
    const double gradientRight = foregroundOpacity(gradientResult.pixelColor(87, 86), gradientResult.pixelColor(87, 10));
    const double separateDetail = foregroundOpacity(gradientResult.pixelColor(132, 86), gradientResult.pixelColor(132, 10));
    check(iconMessages.contains(QStringLiteral("RPM icon style: gradient grouped")) &&
          iconMessages.contains(QStringLiteral("RPM icon style: independent components")) &&
          gradientElement == gradientOriginal &&
          std::abs(gradientLeft - gradientRight) < 0.1 &&
          gradientLeft > 0.9 && separateDetail > 0.9,
          "separate single-color elements are each opaque");
    for (int steps : {5, 16}) {
        QImage coarseGradient(128, 128, QImage::Format_ARGB32);
        coarseGradient.fill(Qt::transparent);
        for (int y = 32; y < 96; ++y)
            for (int x = 8; x < 120; ++x) {
                const int shade = 32 + (x - 8) * steps / 112 * 8;
                coarseGradient.setPixelColor(x, y, QColor(shade, shade, shade));
            }
        iconMessages.clear();
        QtMessageHandler coarseHandler = qInstallMessageHandler(captureIconMessage);
        const QImage coarseResult = render(coarseGradient, 172);
        qInstallMessageHandler(coarseHandler);
        check(iconMessages.contains(QStringLiteral("RPM icon style: gradient grouped")) &&
              coarseResult.pixelColor(32, 86) == QColor(Qt::white) &&
              coarseResult.pixelColor(138, 86) == QColor(Qt::white),
              "coarse or low-range gradient remains a single opacity level");
    }
    QImage separated(100, 100, QImage::Format_ARGB32);
    separated.fill(Qt::transparent);
    for (int y = 20; y < 80; ++y) {
        for (int x = 10; x < 40; ++x)
            separated.setPixelColor(x, y, x < 25 ? QColor(64, 64, 64) : QColor(128, 128, 128));
        for (int x = 60; x < 90; ++x)
            separated.setPixelColor(x, y, QColor(40, 40, 200));
    }
    const QImage separatedResult = render(separated, 172);
    check(separatedResult.pixelColor(60, 86) == QColor(Qt::white) &&
          separatedResult.pixelColor(125, 86) == QColor(Qt::white) &&
          separatedResult.pixelColor(35, 86) != QColor(Qt::white),
          "separate element is opaque while connected shades retain distinct levels");

    QImage youtube(100, 100, QImage::Format_ARGB32);
    youtube.fill(Qt::white);
    for (int y = 20; y < 80; ++y)
        for (int x = 15; x < 85; ++x)
            youtube.setPixelColor(x, y, Qt::red);
    for (int y = 38; y < 63; ++y) {
        for (int x = 43; x < 67; ++x) {
            if (x <= 45 + (y < 50 ? y - 38 : 62 - y))
                youtube.setPixelColor(x, y, Qt::white);
        }
    }
    const QImage youtubeResult = render(youtube, 172);
    const QColor playMark = youtubeResult.pixelColor(86, 86);
    check(youtubeResult.pixelColor(0, 0).hsvHue() <= 2 &&
          youtubeResult.pixelColor(0, 0).hsvSaturation() > 200,
          "white artwork detail does not contaminate the red background");
    check(playMark.red() > 200 && playMark.hsvSaturation() > 150 &&
          youtubeResult.pixelColor(65, 86).lightness() > 240,
          "white play detail is removed and the single colored element is opaque white");

    QImage rainbow(100, 100, QImage::Format_ARGB32);
    rainbow.fill(Qt::white);
    for (int y = 14; y < 86; ++y) {
        for (int x = 14; x < 86; ++x) {
            QColor color;
            if (x < 50 && y < 50) color = Qt::red;
            else if (x >= 50 && y < 50) color = Qt::yellow;
            else if (x < 50) color = Qt::green;
            else color = Qt::blue;
            const int distanceSquared = (x - 50) * (x - 50) + (y - 50) * (y - 50);
            if (distanceSquared >= 12 * 12 && distanceSquared <= 36 * 36)
                rainbow.setPixelColor(x, y, color);
        }
    }
    const QImage rainbowResult = render(rainbow, 172);
    const QColor leftField = rainbowResult.pixelColor(10, 130);
    const QColor rightField = rainbowResult.pixelColor(161, 130);
    check(leftField.hsvSaturation() > 150 && rightField.hsvSaturation() > 150 &&
          qAbs(leftField.hsvHue() - rightField.hsvHue()) > 60,
          "spatially distinct colors remain distributed across the background");
    check(rainbowResult.pixelColor(30, 30).lightness() < 200,
          "white outer backing is removed");
    QImage rainbowHole = rainbow.copy();
    for (int y = 45; y < 55; ++y)
        for (int x = 45; x < 55; ++x)
            rainbowHole.setPixelColor(x, y, Qt::transparent);
    check(qAbs(rainbowResult.pixelColor(86, 86).red() - render(rainbowHole, 172).pixelColor(86, 86).red()) < 5,
          "white interior detail is removed");

    const QColor blueBackground(8, 33, 78);
    QImage blueWithGoldArtwork(100, 100, QImage::Format_ARGB32);
    blueWithGoldArtwork.fill(blueBackground);
    for (int y = 30; y < 70; ++y)
        for (int x = 15; x < 85; ++x)
            blueWithGoldArtwork.setPixelColor(x, y, QColor(255, 180, 25));
    const QImage blueBackgroundResult = render(blueWithGoldArtwork, 172);
    for (const QPoint &point : {QPoint(0, 0), QPoint(171, 171)}) {
        const QColor sampledBackground = blueBackgroundResult.pixelColor(point);
        check(qAbs(sampledBackground.hsvHue() - blueBackground.hsvHue()) <= 1 &&
              qAbs(sampledBackground.hsvSaturation() - blueBackground.hsvSaturation()) <= 2,
              "gradient color comes from the background rather than the gold artwork");
    }

    QImage blueDisk(100, 100, QImage::Format_ARGB32);
    blueDisk.fill(Qt::transparent);
    {
        QPainter painter(&blueDisk);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(35, 155, 220));
        painter.drawEllipse(QRectF(0, 0, 100, 100));
        painter.setBrush(Qt::white);
        QPainterPath paperPlane;
        paperPlane.moveTo(20, 50);
        paperPlane.lineTo(80, 35);
        paperPlane.lineTo(64, 65);
        paperPlane.lineTo(44, 55);
        paperPlane.closeSubpath();
        painter.drawPath(paperPlane);
    }
    const QImage blueDiskResult = render(blueDisk, 172);
    const QColor extractedDiskBackground = blueDiskResult.pixelColor(0, 0);
    check(qAbs(extractedDiskBackground.hsvHue() - QColor(35, 155, 220).hsvHue()) <= 2 &&
          extractedDiskBackground.hsvSaturation() > 150,
          "transparent colored disk supplies the background color");
    check(blueDiskResult.pixelColor(45, 60).lightness() > extractedDiskBackground.lightness() + 20,
          "colored disk remains part of the original artwork");
    check(blueDiskResult.pixelColor(86, 86).lightness() + 20 < blueDiskResult.pixelColor(45, 60).lightness(),
          "white artwork enclosed by a colored disk is removed");
    check(blueDiskResult.pixelColor(0, 0).alpha() == 255,
          "transparent APK silhouette keeps the square background without an external mask");
    QImage hollowDisk = blueDisk.copy();
    for (int y = 47; y < 53; ++y)
        for (int x = 47; x < 53; ++x)
            hollowDisk.setPixelColor(x, y, Qt::transparent);
    check(qAbs(render(hollowDisk, 172).pixelColor(86, 86).lightness() -
               blueDiskResult.pixelColor(86, 86).lightness()) < 5,
          "removed white detail matches a transparent hole");
    for (int size : sizes) {
        const QImage diskResult = render(blueDisk, size);
        const QImage holeResult = render(hollowDisk, size);
        check(qAbs(diskResult.pixelColor(size / 2, size / 2).lightness() -
                   holeResult.pixelColor(size / 2, size / 2).lightness()) < 5,
              "removed white detail matches a hole at each launcher size");
        check(diskResult.pixelColor(size / 4, size / 2).lightness() >
                  diskResult.pixelColor(0, 0).lightness() + 10,
              "colored disk survives each launcher size");
    }

    QImage layered(100, 100, QImage::Format_ARGB32);
    layered.fill(Qt::transparent);
    const QColor edgeBlue(0, 40, 180);
    for (int y = 0; y < 100; ++y) {
        for (int x = 0; x < 100; ++x) {
            if (x < 12 || x >= 88 || y < 12 || y >= 88) {
                layered.setPixelColor(x, y, edgeBlue);
            }
        }
    }
    for (int y = 46; y < 54; ++y) {
        for (int x = 30; x < 48; ++x)
            layered.setPixelColor(x, y, QColor(70, 0, 0));
        for (int x = 52; x < 70; ++x)
            layered.setPixelColor(x, y, QColor(255, 240, 240));
    }
    const QImage layeredResult = render(layered, 100);
    const QColor subtleLayer = layeredResult.pixelColor(41, 49);
    const QColor strongLayer = layeredResult.pixelColor(58, 49);
    check(subtleLayer == QColor(Qt::white) && strongLayer == QColor(Qt::white),
          "disconnected single-color elements are independently opaque");

    QImage contrasting(100, 100, QImage::Format_ARGB32);
    contrasting.fill(Qt::transparent);
    for (int y = 10; y < 90; ++y)
        for (int x = 10; x < 90; ++x)
            contrasting.setPixelColor(x, y, x < 50 ? QColor(160, 160, 160) : QColor(240, 240, 240));
    const QImage contrasted = render(contrasting, 172);
    const double darkDetail = relativeLuminance(contrasted.pixelColor(60, 86));
    const double lightDetail = relativeLuminance(contrasted.pixelColor(112, 86));
    check((lightDetail + 0.05) / (darkDetail + 0.05) >= 2.0,
          "originally contrasting adjacent light details remain distinguishable");
    QImage coloredDetails(100, 100, QImage::Format_ARGB32);
    coloredDetails.fill(QColor(0, 20, 45));
    for (int y = 40; y < 60; ++y) {
        for (int x = 30; x < 48; ++x) coloredDetails.setPixelColor(x, y, Qt::red);
        for (int x = 52; x < 70; ++x) coloredDetails.setPixelColor(x, y, QColor(0, 76, 0));
    }
    const QImage coloredResult = render(coloredDetails, 172);
    const double redDetail = relativeLuminance(coloredResult.pixelColor(70, 86));
    const double greenDetail = relativeLuminance(coloredResult.pixelColor(96, 86));
    check((redDetail + 0.05) / (greenDetail + 0.05) >= 1.8,
          "contrasting red and dark green details remain distinguishable");
    QImage thin(100, 100, QImage::Format_ARGB32);
    thin.fill(Qt::transparent);
    for (int y = 20; y < 80; ++y)
        for (int x = 15; x < 85; ++x)
            thin.setPixelColor(x, y, x >= 49 && x < 52 ? QColor(238, 238, 238) : QColor(48, 48, 48));
    const QImage thinResult = render(thin, 172);
    check(relativeLuminance(thinResult.pixelColor(86, 86)) >
              relativeLuminance(thinResult.pixelColor(76, 86)) + 0.1,
          "thin contrasting detail is retained");

    QImage blackMatteDisk(100, 100, QImage::Format_ARGB32);
    blackMatteDisk.fill(Qt::black);
    {
        QPainter painter(&blackMatteDisk);
        painter.drawImage(0, 0, blueDisk);
    }
    const QImage blackMatteResult = render(blackMatteDisk, 172);
    const QColor blackMatteField = blackMatteResult.pixelColor(0, 0);
    check(qAbs(blackMatteField.hsvHue() - QColor(35, 155, 220).hsvHue()) <= 2 &&
          blackMatteField.hsvSaturation() > 150,
          "neutral edge matte does not influence the sampled background");
    check(blackMatteResult.pixelColor(30, 30).lightness() > blackMatteField.lightness(),
          "opaque dark matte remains part of the artwork");
    QImage whiteMatteDisk(100, 100, QImage::Format_ARGB32);
    whiteMatteDisk.fill(Qt::white);
    {
        QPainter painter(&whiteMatteDisk);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(Qt::red);
        painter.drawEllipse(QRect(0, 0, 100, 100));
        painter.setBrush(Qt::white);
        QPainterPath whiteMark;
        whiteMark.moveTo(20, 50);
        whiteMark.lineTo(80, 35);
        whiteMark.lineTo(64, 65);
        whiteMark.lineTo(44, 55);
        whiteMark.closeSubpath();
        painter.drawPath(whiteMark);
    }
    const QImage whiteMatteResult = render(whiteMatteDisk, 172);
    const QColor whiteMatteField = whiteMatteResult.pixelColor(0, 0);
    check(whiteMatteField.hsvHue() <= 2 && whiteMatteField.hsvSaturation() > 150,
          "neutral light matte does not influence the sampled background");
    check(whiteMatteResult.pixelColor(0, 0).hsvHue() <= 2 &&
          whiteMatteResult.pixelColor(0, 0).hsvSaturation() > 150,
          "outer gradient keeps the sampled colored backing");
    check(qAbs(whiteMatteResult.pixelColor(30, 30).red() - whiteMatteField.red()) < 15,
          "opaque white matte is removed");

    QImage pastel(20, 20, QImage::Format_ARGB32);
    pastel.fill(QColor(255, 160, 160));
    const int sourceSaturation = pastel.pixelColor(0, 0).hsvSaturation();
    const QImage pastelResult = render(pastel, 172);
    check(qAbs(pastelResult.pixelColor(0, 0).hsvSaturation() - sourceSaturation) <= 2 &&
          qAbs(pastelResult.pixelColor(171, 171).hsvSaturation() - sourceSaturation) <= 2,
          "gradient retains the background saturation rather than using a fixed preset");

    QImage touchesEdge = flat;
    for (int y = 40; y < 60; ++y)
        for (int x = 0; x < 10; ++x)
            touchesEdge.setPixelColor(x, y, Qt::blue);
    const QImage retained = render(touchesEdge, 172);
    check(retained.pixelColor(8, 86).lightness() > retained.pixelColor(8, 20).lightness() + 10,
          "colored artwork touching the edge is retained");
    QImage almostEdge = flat;
    for (int y = 40; y < 60; ++y)
        for (int x = 2; x < 12; ++x)
            almostEdge.setPixelColor(x, y, Qt::blue);
    const QImage retainedNearEdge = render(almostEdge, 172);
    check(retainedNearEdge.pixelColor(10, 86).lightness() > retainedNearEdge.pixelColor(10, 20).lightness() + 10,
          "colored artwork near the edge is retained");

    QImage gray(20, 20, QImage::Format_ARGB32);
    gray.fill(QColor(80, 80, 80));
    const QImage lightGradient = render(gray, 172);
    const int lightRange = lightGradient.pixelColor(0, 0).lightness() -
                           lightGradient.pixelColor(171, 171).lightness();
    check(lightRange > 0 && lightRange < previousGradientRange(60, false, 172),
          "gradient has a soft upper-left light");
    QImage yellow(20, 20, QImage::Format_ARGB32);
    yellow.fill(Qt::yellow);
    const QImage darkGradient = render(yellow, 172);
    const int darkRange = darkGradient.pixelColor(0, 0).lightness() -
                          darkGradient.pixelColor(171, 171).lightness();
    check(darkRange > 0 && darkRange < previousGradientRange(60, false, 172),
          "gradient intensity does not depend on original icon colors");
    for (const QColor &color : {QColor(Qt::yellow), QColor(Qt::cyan), QColor(160, 255, 128)}) {
        QImage bright(100, 100, QImage::Format_ARGB32);
        bright.fill(color);
        QImage hole = bright.copy();
        for (int y = 40; y < 60; ++y)
            for (int x = 40; x < 60; ++x)
                hole.setPixelColor(x, y, Qt::transparent);
        const QColor foreground = render(bright, 172).pixelColor(86, 86);
        const QColor field = render(hole, 172).pixelColor(86, 86);
        const double contrast = (relativeLuminance(foreground) + 0.05) / (relativeLuminance(field) + 0.05);
        if (contrast < 1.8) std::fprintf(stderr, "bright background contrast: %.3f\n", contrast);
        check(contrast >= 1.8,
              "bright background obscures icon artwork");
    }
    check(RpmIcon::png(QImage(), 172).isEmpty(), "null image rejected");
    check(RpmIcon::png(square, 0).isEmpty(), "invalid size rejected");
    std::puts("rpm_icon_test passed");
    return 0;
}
