package megler;

import java.util.Arrays;

public final class AuroraIconPixelsTest {
    private static void check(boolean condition, String message) {
        if (!condition) throw new AssertionError(message);
    }
    private static int[] render(int[] pixels, int w, int h) {
        int[] before = pixels.clone(), out = AuroraIconPixels.render(pixels, w, h);
        check(Arrays.equals(before, pixels), "input pixels modified");
        check(out.length == w * h, "dimensions changed");
        for (int p : out) check((p >>> 24) == 255, "unexpected outer mask/alpha");
        return out;
    }
    private static void rect(int[] pixels, int w, int left, int top, int right, int bottom, int color) {
        for (int y = top; y < bottom; y++) for (int x = left; x < right; x++) pixels[y * w + x] = color;
    }
    private static int red(int p) { return (p >>> 16) & 255; }
    private static int green(int p) { return (p >>> 8) & 255; }
    private static int blue(int p) { return p & 255; }
    private static double luminance(int p) {
        double result = 0;
        double[] weights = {0.2126, 0.7152, 0.0722};
        for (int i = 0; i < 3; i++) {
            double c = ((p >>> (16 - 8 * i)) & 255) / 255.0;
            result += weights[i] * (c <= 0.04045 ? c / 12.92 : Math.pow((c + 0.055) / 1.055, 2.4));
        }
        return result;
    }

    public static void main(String[] args) {
        for (int size : new int[]{1, 2, 16, 64, 172, 512}) {
            int[] input = new int[size * size];
            rect(input, size, size / 3, size / 8, Math.max(size / 3 + 1, size * 2 / 3), Math.max(1, size * 7 / 8), 0xff2468aa);
            render(input, size, size);
        }
        int[] invisible = new int[64 * 64];
        Arrays.fill(invisible, 0x00ff0000);
        check(Arrays.equals(render(invisible, 64, 64), render(new int[64 * 64], 64, 64)),
                "RGB of transparent pixels influenced palette");
        int[] matte = new int[64 * 64];
        Arrays.fill(matte, 0xffffffff);
        rect(matte, 64, 24, 12, 40, 52, 0xff2868aa);
        int[] unmatte = render(matte, 64, 64);
        check(Math.abs(red(unmatte[12 * 64 + 12]) - red(unmatte[0])) < 15,
                "uniform outer backing left an inner square");
        check(red(unmatte[32 * 64 + 32]) > red(unmatte[12 * 64 + 12]) + 30,
                "logo was lost when removing the uniform white backing");
        int[] rectangular = new int[120 * 60], remaining = new int[120 * 60];
        Arrays.fill(rectangular, 0xffffffff);
        rect(rectangular, 120, 40, 20, 80, 40, 0xff2868aa);
        rect(remaining, 120, 40, 20, 80, 40, 0xff2868aa);
        double zoom = AuroraIconPixels.whiteBackingScale(rectangular, remaining, 120, 60, 0, 0, 119, 59);
        check(Math.abs(zoom - 1.02) < 0.00001, "zoom must stop at the backing edge, not the artwork edge");
        int[] enlarged = render(rectangular, 120, 60);
        check(red(enlarged[30 * 120 + 41]) == 255 && red(enlarged[21 * 120 + 60]) == 255,
                "rectangular artwork was not enlarged proportionally");
        check(red(enlarged[30 * 120 + 20]) < 255 && red(enlarged[5 * 120 + 60]) < 255,
                "artwork was enlarged beyond the backing edge");
        int[] smallerArt = new int[120 * 60];
        rect(smallerArt, 120, 55, 25, 65, 35, 0xff2868aa);
        check(Math.abs(AuroraIconPixels.whiteBackingScale(rectangular, smallerArt, 120, 60, 0, 0, 119, 59) - zoom) < 0.00001,
                "smaller drawing must not increase the backing-derived zoom");
        int[] wideArt = new int[120 * 60];
        rect(wideArt, 120, 10, 20, 110, 40, 0xff2868aa);
        wideArt[30 * 120 + 1] = 0x402868aa;
        double limited = AuroraIconPixels.whiteBackingScale(rectangular, wideArt, 120, 60, 0, 0, 119, 59);
        check(Math.abs(limited - 120 * 0.98 / 118) < 0.00001 && limited < zoom,
                "translucent artwork near the edge must limit the backing-derived zoom");
        int[] edgeArt = new int[100 * 100];
        Arrays.fill(edgeArt, 0xffffffff);
        rect(edgeArt, 100, 1, 25, 99, 75, 0xff2868aa);
        boolean[] zoomed = {false};
        int[] edgeResult = AuroraIconPixels.render(edgeArt, 100, 100, null, () -> zoomed[0] = true);
        check(!zoomed[0] && edgeResult[50 * 100 + 1] == 0xffffffff &&
                edgeResult[50 * 100 + 98] == 0xffffffff,
                "zoom cropped a wide drawing or was reported without enlargement");
        int[] shifted = new int[100 * 100];
        Arrays.fill(shifted, 0xffffffff);
        rect(shifted, 100, 30, 40, 40, 60, 0xff2868aa);
        int[] shiftedResult = render(shifted, 100, 100);
        check(red(shiftedResult[50 * 100 + 32]) == 255 && red(shiftedResult[50 * 100 + 50]) < 200,
                "zoom recentered an off-center drawing");
        check(AuroraIconPixels.whiteBackingScale(remaining, remaining, 120, 60, 40, 20, 79, 39) == 0,
                "artwork without a white backing was zoomed");
        int[] roundedBacking = new int[100 * 100];
        for (int y = 0; y < 100; y++) for (int x = 0; x < 100; x++)
            if ((x - 50) * (x - 50) + (y - 50) * (y - 50) <= 46 * 46)
                roundedBacking[y * 100 + x] = 0xffffffff;
        rect(roundedBacking, 100, 42, 40, 58, 60, 0xff2868aa);
        boolean[] roundedZoomed = {false};
        int[] roundedResult = AuroraIconPixels.render(roundedBacking, 100, 100, null, () -> roundedZoomed[0] = true);
        check(roundedZoomed[0] && roundedResult[50 * 100 + 45] == 0xffffffff &&
                roundedResult[50 * 100 + 55] == 0xffffffff &&
                roundedResult[50 * 100 + 20] != 0xffffffff,
                "rounded white backing with transparent corners must be zoomed");
        int[] shadowBacking = new int[100 * 100];
        rect(shadowBacking, 100, 8, 8, 92, 92, 0x20000000);
        rect(shadowBacking, 100, 10, 10, 90, 90, 0xfffdfdfd);
        rect(shadowBacking, 100, 42, 40, 58, 60, 0xff2868aa);
        int[] shadowArtwork = new int[100 * 100];
        rect(shadowArtwork, 100, 42, 40, 58, 60, 0xff2868aa);
        check(Math.abs(AuroraIconPixels.whiteBackingScale(shadowBacking, shadowArtwork, 100, 100, 8, 8, 91, 91) - 1.275) < 0.00001,
                "backing zoom must not use the outer shadow bounds");
        boolean[] shadowZoomed = {false};
        int[] shadowResult = AuroraIconPixels.render(shadowBacking, 100, 100, null, () -> shadowZoomed[0] = true);
        check(shadowZoomed[0] && shadowResult[50 * 100 + 42] == 0xffffffff &&
                shadowResult[50 * 100 + 58] == 0xffffffff &&
                shadowResult[50 * 100 + 20] != 0xffffffff,
                "translucent neutral backing shadow prevented zoom");
        int[] translucentFrame = shadowBacking.clone();
        rect(translucentFrame, 100, 8, 8, 92, 92, 0x80000000);
        rect(translucentFrame, 100, 10, 10, 90, 90, 0xfffdfdfd);
        rect(translucentFrame, 100, 42, 40, 58, 60, 0xff2868aa);
        int[] frameResult = render(translucentFrame, 100, 100);
        check(frameResult[50 * 100 + 20] != 0xffffffff,
                "visible translucent frame must not be cropped as a backing shadow");
        int[] translucentDiagonal = new int[100 * 100];
        rect(translucentDiagonal, 100, 8, 8, 92, 92, 0x20000000);
        rect(translucentDiagonal, 100, 10, 10, 90, 90, 0xfffdfdfd);
        for (int i = 11; i < 89; i++) translucentDiagonal[i * 100 + i] = 0x20000000;
        int[] diagonalResult = render(translucentDiagonal, 100, 100);
        check(red(diagonalResult[30 * 100 + 30]) > red(diagonalResult[33 * 100 + 30]) + 5,
                "translucent artwork crossing the interior was removed as a backing shadow");
        int[] offCenter = new int[100 * 100];
        Arrays.fill(offCenter, 0xfffdfdfd);
        rect(offCenter, 100, 10, 25, 40, 75, 0xff2868aa);
        rect(offCenter, 100, 20, 40, 30, 60, 0xffffffff);
        int[] withoutWhite = render(offCenter, 100, 100);
        check(Math.abs(red(withoutWhite[50 * 100 + 75]) - red(withoutWhite[5 * 100 + 75])) < 15,
                "white backing remained visible");
        check(red(withoutWhite[50 * 100 + 15]) > red(withoutWhite[50 * 100 + 50]) + 20,
                "off-center artwork was moved or lost");
        check(withoutWhite[50 * 100 + 15] == 0xffffffff, "single color must be fully opaque white");
        check(red(withoutWhite[50 * 100 + 15]) > red(withoutWhite[50 * 100 + 25]) + 20,
                "enclosed white detail was not removed");
        int[] whiteLogo = new int[100 * 100];
        rect(whiteLogo, 100, 20, 20, 80, 80, 0xffffffff);
        int[] whiteLogoResult = render(whiteLogo, 100, 100);
        check(Math.abs(red(whiteLogoResult[50 * 100 + 50]) - red(whiteLogoResult[0])) < 15,
                "white logo on a transparent background was retained");
        for (int groups : new int[]{2, 3}) {
            int[] steps = new int[100 * 100];
            Arrays.fill(steps, 0xffffffff);
            for (int group = 0; group < groups; group++)
                rect(steps, 100, 10 + group * 25, 25, 35 + group * 25, 75,
                        0xff000000 | ((64 + group * 48) * 0x010101));
            int[] stepped = render(steps, 100, 100);
            for (int group = 0; group < groups; group++) {
                int x = 20 + group * 25;
                double field = red(stepped[10 * 100 + x]);
                double actual = (red(stepped[50 * 100 + x]) - field) / (255.0 - field);
                double expected = (group + 1.0) / groups;
                check(Math.abs(actual - expected) < 0.06,
                        "wrong opacity for " + groups + " color groups: " + actual);
            }
        }
        int[] mixedContrast = new int[100 * 100];
        rect(mixedContrast, 100, 10, 25, 35, 75, 0xff4a4a4a);
        rect(mixedContrast, 100, 35, 25, 60, 75, 0xff515151);
        rect(mixedContrast, 100, 60, 25, 85, 75, 0xffdcdcdc);
        int[] mixedContrastResult = render(mixedContrast, 100, 100);
        double[] mixedOpacity = new double[3];
        for (int group = 0; group < 3; group++) {
            int x = 25 + group * 25;
            double field = red(mixedContrastResult[10 * 100 + x]);
            mixedOpacity[group] = (red(mixedContrastResult[50 * 100 + x]) - field) / (255.0 - field);
        }
        check(mixedOpacity[1] - mixedOpacity[0] > 0.01 &&
                mixedOpacity[1] - mixedOpacity[0] < 0.08 &&
                mixedOpacity[2] - mixedOpacity[1] > 0.35,
                "similar colors should have less contrast than distant colors: " + Arrays.toString(mixedOpacity));
        int[] gradientElement = new int[256 * 256];
        for (int y = 40; y < 216; y++) for (int x = 20; x < 150; x++)
            gradientElement[y * 256 + x] = 0xff000000 | ((30 + x - 20) << 16) |
                    (30 << 8) | (200 - x + 20);
        rect(gradientElement, 256, 180, 40, 236, 216, 0xff00c800);
        int[] gradientBefore = gradientElement.clone();
        boolean[] grouped = {false};
        int[] groupedResult = AuroraIconPixels.render(gradientElement, 256, 256, null, null, () -> grouped[0] = true);
        double[] opacities = new double[3];
        int[] sampleX = {51, 130, 187};
        for (int i = 0; i < sampleX.length; i++) {
            double field = red(groupedResult[10 * 256 + sampleX[i]]);
            opacities[i] = (red(groupedResult[128 * 256 + sampleX[i]]) - field) / (255.0 - field);
        }
        check(grouped[0] && Arrays.equals(gradientBefore, gradientElement),
                "gradient grouping was not reported or changed the source");
        check(Math.abs(opacities[0] - opacities[1]) < 0.1 &&
                opacities[0] > 0.9 && opacities[2] > 0.9,
                "separate single-color elements must each be opaque: " + Arrays.toString(opacities));
        for (int steps : new int[]{5, 16}) {
            int[] coarseGradient = new int[128 * 128];
            for (int y = 32; y < 96; y++) for (int x = 8; x < 120; x++) {
                int shade = 32 + (x - 8) * steps / 112 * 8;
                coarseGradient[y * 128 + x] = 0xff000000 | shade * 0x010101;
            }
            boolean[] coarseGrouped = {false};
            int[] coarseResult = AuroraIconPixels.render(coarseGradient, 128, 128, null, null,
                    () -> coarseGrouped[0] = true);
            check(coarseGrouped[0] && coarseResult[64 * 128 + 24] == 0xffffffff &&
                    coarseResult[64 * 128 + 103] == 0xffffffff,
                    "coarse or low-range gradient was split into opacity levels");
        }
        int[] separated = new int[100 * 100];
        rect(separated, 100, 10, 20, 25, 80, 0xff404040);
        rect(separated, 100, 25, 20, 40, 80, 0xff808080);
        rect(separated, 100, 60, 20, 90, 80, 0xff2828c8);
        separated[5 * 100 + 5] = 0x802868aa;
        int[] count = {0};
        int[] separatedOpacity = AuroraIconPixels.componentOpacity(separated, separated, 100, 100, count);
        check(count[0] == 3 && separatedOpacity[50 * 100 + 15] == 128 &&
                separatedOpacity[50 * 100 + 30] == 255 && separatedOpacity[50 * 100 + 75] == 255 &&
                separatedOpacity[5 * 100 + 5] == 128,
                "each disconnected element must use independent levels while retaining source alpha");
        rect(separated, 100, 60, 20, 90, 80, 0xff18b418);
        int[] recoloredOpacity = AuroraIconPixels.componentOpacity(separated, separated, 100, 100, count);
        check(recoloredOpacity[50 * 100 + 15] == separatedOpacity[50 * 100 + 15] &&
                recoloredOpacity[50 * 100 + 30] == separatedOpacity[50 * 100 + 30],
                "changing a disconnected element altered another element's levels");
        int[] diagonal = new int[100 * 100];
        diagonal[20 * 100 + 20] = 0xff404040;
        diagonal[21 * 100 + 21] = 0xff808080;
        int[] diagonalOpacity = AuroraIconPixels.componentOpacity(diagonal, diagonal, 100, 100, count);
        check(count[0] == 1 && diagonalOpacity[20 * 100 + 20] == 128 &&
                diagonalOpacity[21 * 100 + 21] == 255,
                "diagonally touching pixels must be treated as one element");
        int[] whiteBackingParts = new int[100 * 100];
        Arrays.fill(whiteBackingParts, 0xffffffff);
        rect(whiteBackingParts, 100, 10, 30, 30, 70, 0xffc84040);
        rect(whiteBackingParts, 100, 70, 30, 90, 70, 0xff2868aa);
        boolean[] independent = {false};
        int[] whiteBackingResult = AuroraIconPixels.render(
                whiteBackingParts, 100, 100, null, null, null, () -> independent[0] = true);
        check(independent[0] && whiteBackingResult[50 * 100 + 15] == 0xffffffff &&
                whiteBackingResult[50 * 100 + 85] == 0xffffffff,
                "removed white backing must not connect separate elements");
        int[] opaqueSquare = new int[100 * 100];
        rect(opaqueSquare, 100, 0, 0, 50, 100, 0xff282828);
        rect(opaqueSquare, 100, 50, 0, 100, 100, 0xffeeeeee);
        int[] fullArtwork = render(opaqueSquare, 100, 100);
        int[] emptyArtwork = render(new int[100 * 100], 100, 100);
        check(red(fullArtwork[50 * 100 + 5]) > red(emptyArtwork[50 * 100 + 5]) + 20,
                "nonuniform square artwork was inset as an extra square");
        int[] disk = new int[100 * 100];
        for (int y = 0; y < 100; y++) for (int x = 0; x < 100; x++) {
            int dx = x - 50, dy = y - 50, distance = dx * dx + dy * dy;
            if (distance < 45 * 45) disk[y * 100 + x] = 0xff239bdc;
            if (distance < 10 * 10) disk[y * 100 + x] = 0xffffffff;
        }
        int[] diskOut = render(disk, 100, 100);
        check(red(diskOut[50 * 100 + 72]) > red(diskOut[0]) + 20,
                "colored backing was cut from the artwork");
        check(red(diskOut[50 * 100 + 50]) + 20 < red(diskOut[50 * 100 + 72]),
                "white interior detail was retained");
        int[] hollow = disk.clone();
        rect(hollow, 100, 47, 47, 53, 53, 0);
        int[] hollowOut = render(hollow, 100, 100);
        check(Math.abs(red(hollowOut[50 * 100 + 50]) - red(diskOut[50 * 100 + 50])) < 10,
                "transparent interior hole differs from a removed white detail");
        int[] palette = new int[80 * 40];
        rect(palette, 80, 22, 12, 40, 28, 0xffe03030);
        rect(palette, 80, 40, 12, 58, 28, 0xff3050e0);
        int[] mixed = render(palette, 80, 40);
        check(red(mixed[0]) > blue(mixed[0]) + 60 &&
                blue(mixed[79]) > red(mixed[79]) + 60, "multi-color palette lost");
        int[] threeColors = new int[100 * 100];
        rect(threeColors, 100, 8, 8, 92, 40, 0xffffb000);
        rect(threeColors, 100, 8, 40, 50, 92, 0xff18b418);
        rect(threeColors, 100, 50, 40, 92, 92, 0xff006dff);
        int[] gradient = render(threeColors, 100, 100);
        int yellow = gradient[5 * 100 + 50], green = gradient[95 * 100 + 5], blue = gradient[95 * 100 + 95];
        check(red(yellow) > blue(yellow) + 40 && green(yellow) > blue(yellow) + 40 &&
                green(green) > red(green) + 40 && blue(blue) > red(blue) + 40,
                "multi-color icon background lost yellow, green, or blue");
        int[] layers = new int[80 * 40];
        rect(layers, 80, 30, 8, 40, 32, 0x802868aa);
        rect(layers, 80, 40, 8, 50, 32, 0xff2868aa);
        int[] layered = render(layers, 80, 40);
        check(red(layered[20 * 80 + 44]) > red(layered[20 * 80 + 36]) + 20,
                "adjacent translucent details collapsed");
        int[] contrasting = new int[100 * 100];
        rect(contrasting, 100, 10, 10, 50, 90, 0xffa0a0a0);
        rect(contrasting, 100, 50, 10, 90, 90, 0xfff0f0f0);
        int[] contrasted = render(contrasting, 100, 100);
        double dark = luminance(contrasted[50 * 100 + 35]);
        double light = luminance(contrasted[50 * 100 + 65]);
        check((light + 0.05) / (dark + 0.05) >= 2.0,
                "originally contrasting adjacent light details became indistinguishable");
        int[] coloredDetails = new int[100 * 100];
        Arrays.fill(coloredDetails, 0xff00142d);
        rect(coloredDetails, 100, 30, 40, 48, 60, 0xffff0000);
        rect(coloredDetails, 100, 52, 40, 70, 60, 0xff004c00);
        int[] coloredResult = render(coloredDetails, 100, 100);
        double greenLuma = luminance(coloredResult[50 * 100 + 58]);
        double emptyLuma = luminance(coloredResult[50 * 100 + 50]);
        check(greenLuma > emptyLuma + 0.05,
                "dark foreground connected to a similar background was removed: " + greenLuma + " vs " + emptyLuma);
        double redDetail = luminance(coloredResult[50 * 100 + 41]);
        double greenDetail = luminance(coloredResult[50 * 100 + 58]);
        check((redDetail + 0.05) / (greenDetail + 0.05) >= 1.8,
                "contrasting red and dark green details became indistinguishable");
        int[] cameraTones = new int[100 * 100];
        rect(cameraTones, 100, 10, 10, 90, 50, 0xff636363);
        rect(cameraTones, 100, 10, 50, 90, 90, 0xff515151);
        rect(cameraTones, 100, 40, 35, 60, 65, 0xffffffff);
        rect(cameraTones, 100, 45, 40, 55, 60, 0xff4285f4);
        int[] cameraResult = render(cameraTones, 100, 100);
        check(red(cameraResult[35 * 100 + 30]) > red(cameraResult[65 * 100 + 30]) + 15,
                "nearby gray halves became indistinguishable");
        int[] thin = new int[100 * 100];
        rect(thin, 100, 15, 20, 85, 80, 0xff303030);
        rect(thin, 100, 49, 20, 52, 80, 0xffeeeeee);
        int[] thinResult = render(thin, 100, 100);
        check(luminance(thinResult[50 * 100 + 50]) >
                    luminance(thinResult[50 * 100 + 44]) + 0.1,
                "thin contrasting detail was lost");
        int[] tall = new int[80 * 40];
        rect(tall, 80, 37, 8, 43, 32, 0xff2868aa);
        int[] shape = render(tall, 80, 40);
        check(red(shape[20 * 80 + 40]) > red(shape[20 * 80 + 24]) + 30, "aspect ratio stretched");
        check(red(shape[20 * 80 + 24]) < 100, "external shape/mask added");
        for (int color : new int[]{0xffffff00, 0xff00ffff, 0xffa0ff80}) {
            int[] bright = new int[100 * 100];
            Arrays.fill(bright, color);
            int[] hole = bright.clone();
            rect(hole, 100, 40, 40, 60, 60, 0);
            int front = render(bright, 100, 100)[50 * 100 + 50];
            int field = render(hole, 100, 100)[50 * 100 + 50];
            double contrast = (luminance(front) + 0.05) / (luminance(field) + 0.05);
            check(contrast >= 1.8, "bright background obscures icon artwork: " + contrast);
        }
        for (int[] dimensions : new int[][]{{0, 40}, {40, -1}, {513, 1}, {10, 10}}) {
            try {
                AuroraIconPixels.render(new int[1], dimensions[0], dimensions[1]);
                throw new AssertionError("invalid pixels accepted");
            } catch (IllegalArgumentException expected) {}
        }
        System.out.println("Store icon pixel palette, silhouette, alpha, contrast and bounds tests passed");
    }
}
