package megler;

import java.util.Arrays;

// Software counterpart of aurora/rpm_icon.cpp for Coil's decoded icon pixels.
final class AuroraIconPixels {
    private AuroraIconPixels() {}

    private static final double[] LINEAR_SRGB = linearSrgb();

    private static double[] linearSrgb() {
        double[] values = new double[256];
        for (int i = 0; i < values.length; i++) {
            double c = i / 255.0;
            values[i] = c <= 0.04045 ? c / 12.92 : Math.pow((c + 0.055) / 1.055, 2.4);
        }
        return values;
    }

    private static int alpha(int pixel) { return pixel >>> 24; }
    private static int red(int pixel) { return (pixel >>> 16) & 255; }
    private static int green(int pixel) { return (pixel >>> 8) & 255; }
    private static int blue(int pixel) { return pixel & 255; }
    private static double luminance(int pixel) {
        return 0.2126 * LINEAR_SRGB[red(pixel)] + 0.7152 * LINEAR_SRGB[green(pixel)] +
                0.0722 * LINEAR_SRGB[blue(pixel)];
    }
    private static int value(int pixel) { return Math.max(red(pixel), Math.max(green(pixel), blue(pixel))); }
    private static int saturation(int pixel) {
        int max = value(pixel), min = Math.min(red(pixel), Math.min(green(pixel), blue(pixel)));
        return max == 0 ? 0 : (int) Math.round((max - min) * 255.0 / max);
    }
    private static double hue(int pixel) {
        int r = red(pixel), g = green(pixel), b = blue(pixel);
        int max = value(pixel), min = Math.min(r, Math.min(g, b)), delta = max - min;
        if (delta == 0) return -1;
        double h = max == r ? (g - b) / (double) delta :
                max == g ? 2 + (b - r) / (double) delta : 4 + (r - g) / (double) delta;
        return (h * 60 + 360) % 360;
    }
    private static int clamp(double value) { return (int) Math.round(Math.max(0, Math.min(255, value))); }
    private static int rgb(double r, double g, double b) {
        return 0xff000000 | (clamp(r) << 16) | (clamp(g) << 8) | clamp(b);
    }
    private static int readableBackground(int color) {
        double luminance = 0.2126 * red(color) + 0.7152 * green(color) + 0.0722 * blue(color);
        if (luminance <= 135) return color;
        double scale = 135 / luminance;
        return rgb(red(color) * scale, green(color) * scale, blue(color) * scale);
    }
    private static int hsv(double h, double s, double v) {
        double c = v * s / 255, x = c * (1 - Math.abs((h / 60) % 2 - 1)), m = v - c;
        if (h < 60) return rgb(c + m, x + m, m);
        if (h < 120) return rgb(x + m, c + m, m);
        if (h < 180) return rgb(m, c + m, x + m);
        if (h < 240) return rgb(m, x + m, c + m);
        if (h < 300) return rgb(x + m, m, c + m);
        return rgb(c + m, m, x + m);
    }

    private static final class SolidBackground {
        final int sector, saturation, value;
        final double hueFactor;
        SolidBackground(int color) {
            double h = Math.max(0, hue(color));
            sector = h < 60 ? 0 : h < 120 ? 1 : h < 180 ? 2 : h < 240 ? 3 : h < 300 ? 4 : 5;
            saturation = saturation(color);
            value = value(color);
            hueFactor = 1 - Math.abs((h / 60) % 2 - 1);
        }
        int color(double brightness) {
            double v = Math.min(255, value * brightness);
            double c = v * saturation / 255, x = c * hueFactor, m = v - c;
            switch (sector) {
                case 0: return rgb(c + m, x + m, m);
                case 1: return rgb(x + m, c + m, m);
                case 2: return rgb(m, c + m, x + m);
                case 3: return rgb(m, x + m, c + m);
                case 4: return rgb(x + m, m, c + m);
                default: return rgb(c + m, m, x + m);
            }
        }
    }

    private static final class Sample {
        final double[] weights = new double[12], cos = new double[12], sin = new double[12],
                saturations = new double[12], values = new double[12];
        double visible, chromatic;
        int lastRgb = -1, lastSaturation, lastValue, lastBucket;
        double lastHue, lastCos, lastSin;
        void add(int pixel) {
            int a = alpha(pixel);
            if (a < 128) return;
            visible += a;
            int color = pixel & 0xffffff;
            if (lastRgb != color) {
                lastRgb = color;
                lastHue = hue(pixel);
                lastSaturation = saturation(pixel);
                if (lastHue >= 0 && lastSaturation >= 24) {
                    lastBucket = ((int) Math.round(lastHue) + 15) % 360 / 30;
                    lastCos = Math.cos(Math.toRadians(lastHue));
                    lastSin = Math.sin(Math.toRadians(lastHue));
                    lastValue = value(pixel);
                }
            }
            if (lastHue < 0 || lastSaturation < 24) return;
            weights[lastBucket] += a;
            cos[lastBucket] += lastCos * a;
            sin[lastBucket] += lastSin * a;
            saturations[lastBucket] += lastSaturation * a;
            values[lastBucket] += lastValue * a;
            chromatic += a;
        }
        int color(double minimum) {
            int best = 0;
            for (int i = 1; i < 12; i++) if (weights[i] > weights[best]) best = i;
            if (weights[best] == 0 || weights[best] < minimum) return 0;
            double h = (Math.toDegrees(Math.atan2(sin[best], cos[best])) + 360) % 360;
            return hsv(h, saturations[best] / weights[best], values[best] / weights[best]);
        }
    }

    private interface Match { boolean accepts(int pixel); }

    private static int component(int[] pixels, int width, int height, int start,
            Match match, boolean[] seen, int[] queue) {
        int count = 0;
        if (start < 0) {
            for (int i = 0; i < pixels.length; i++)
                if (i < width || i >= pixels.length - width || i % width == 0 || i % width == width - 1)
                    if (!seen[i] && match.accepts(pixels[i])) { seen[i] = true; queue[count++] = i; }
        } else {
            seen[start] = true;
            queue[count++] = start;
        }
        for (int head = 0; head < count; head++) {
            int i = queue[head], x = i % width, y = i / width;
            if (x > 0 && !seen[i - 1] && match.accepts(pixels[i - 1])) {
                seen[i - 1] = true; queue[count++] = i - 1;
            }
            if (x + 1 < width && !seen[i + 1] && match.accepts(pixels[i + 1])) {
                seen[i + 1] = true; queue[count++] = i + 1;
            }
            if (y > 0 && !seen[i - width] && match.accepts(pixels[i - width])) {
                seen[i - width] = true; queue[count++] = i - width;
            }
            if (y + 1 < height && !seen[i + width] && match.accepts(pixels[i + width])) {
                seen[i + width] = true; queue[count++] = i + width;
            }
        }
        return count;
    }

    private static int distance(int pixel, int background) {
        return Math.max(Math.abs(red(pixel) - red(background)),
                Math.max(Math.abs(green(pixel) - green(background)), Math.abs(blue(pixel) - blue(background))));
    }

    private static int[] removeWhiteElements(int[] source, int width, int height) {
        int[] region = new int[source.length];
        boolean[] seen = new boolean[source.length];
        int count = 0;
        for (int i = 0; i < source.length; i++) {
            int p = source[i];
            int d = distance(p, 0xffffffff);
            if (alpha(p) > 0 && d <= 8) {
                seen[i] = true;
                region[count++] = i;
            }
        }
        if (count == 0) return source;
        int[] result = source.clone();
        for (int n = 0; n < count; n++) result[region[n]] = 0;
        int[] neighbors = new int[4];
        for (int n = 0; n < count; n++) {
            int i = region[n], x = i % width, y = i / width;
            neighbors[0] = x > 0 ? i - 1 : -1;
            neighbors[1] = x + 1 < width ? i + 1 : -1;
            neighbors[2] = y > 0 ? i - width : -1;
            neighbors[3] = y + 1 < height ? i + width : -1;
            for (int neighbor : neighbors) {
                if (neighbor < 0 || seen[neighbor]) continue;
                int p = source[neighbor], d = distance(p, 0xffffffff);
                if (alpha(p) > 0 && d > 8 && d <= 80)
                    result[neighbor] = ((alpha(p) * d / 255) << 24) | (p & 0xffffff);
            }
        }
        return result;
    }

    private static boolean removeFlat(int[] pixels, int width, int height) {
        if (width < 16 || height < 16 || alpha(pixels[0]) != 255) return false;
        int background = pixels[0], left = width, top = height, right = -1, bottom = -1, foreground = 0;
        for (int i = 0; i < pixels.length; i++) {
            int x = i % width, y = i / width;
            if (alpha(pixels[i]) != 255) return false;
            if ((x == 0 || y == 0 || x == width - 1 || y == height - 1) &&
                    distance(pixels[i], background) > 8) return false;
            if (pixels[i] != background) {
                foreground++;
                left = Math.min(left, x); right = Math.max(right, x);
                top = Math.min(top, y); bottom = Math.max(bottom, y);
            }
        }
        if (foreground == 0 || foreground < pixels.length / 100 ||
                pixels.length - foreground < pixels.length / 4 ||
                left < width / 20 || top < height / 20 || right >= width - width / 20 ||
                bottom >= height - height / 20 || right - left + 1 < width / 10 ||
                bottom - top + 1 < height / 10) return false;
        int[] region = new int[pixels.length];
        int count = component(pixels, width, height, -1, p -> distance(p, background) <= 80,
                new boolean[pixels.length], region);
        for (int n = 0; n < count; n++) {
            int i = region[n];
            int p = pixels[i], d = distance(p, background);
            if (d <= 8) pixels[i] = 0;
            else {
                double a = d / 255.0;
                pixels[i] = (d << 24) | (rgb((red(p) - red(background) * (1 - a)) / a,
                        (green(p) - green(background) * (1 - a)) / a,
                        (blue(p) - blue(background) * (1 - a)) / a) & 0xffffff);
            }
        }
        return true;
    }

    private static void removeSampled(int[] pixels, int width, int height, int background) {
        double backgroundHue = hue(background);
        int backgroundSaturation = saturation(background), backgroundValue = value(background);
        Match sampled = p -> {
            double h = hue(p), diff = Math.abs(h - backgroundHue);
            return h >= 0 && backgroundHue >= 0 && Math.min(diff, 360 - diff) <= 30 &&
                    Math.abs(saturation(p) - backgroundSaturation) <= 96 &&
                    Math.abs(value(p) - backgroundValue) <= 140;
        };
        int foreground = 0;
        for (int p : pixels) if (alpha(p) >= 128 && !sampled.accepts(p)) foreground++;
        if (foreground < pixels.length / 100) return;
        Match neutral = p -> (saturation(p) <= 32 && value(p) <= 24) ||
                (saturation(p) <= 96 && value(p) >= 220);
        clearEdge(pixels, width, height, neutral, pixels.length / 100);
        clearEdge(pixels, width, height, sampled, pixels.length / 10);
    }

    private static void clearEdge(int[] pixels, int width, int height, Match match, int minimum) {
        int[] region = new int[pixels.length];
        int count = component(pixels, width, height, -1, p -> alpha(p) == 0 || match.accepts(p),
                new boolean[pixels.length], region);
        int visible = 0;
        for (int n = 0; n < count; n++) if (alpha(pixels[region[n]]) != 0) visible++;
        if (visible < minimum) return;
        for (int n = 0; n < count; n++) pixels[region[n]] = 0;
    }

    private static void clearHighlights(int[] pixels, int width, int height) {
        boolean[] seen = new boolean[pixels.length];
        int[] queue = new int[pixels.length];
        Match white = p -> alpha(p) >= 128 && value(p) >= 230 && saturation(p) <= 20;
        for (int i = 0; i < pixels.length; i++) {
            if (seen[i] || !white.accepts(pixels[i])) continue;
            int count = component(pixels, width, height, i, white, seen, queue);
            int left = width, top = height, right = -1, bottom = -1;
            for (int n = 0; n < count; n++) {
                int p = queue[n];
                left = Math.min(left, p % width); right = Math.max(right, p % width);
                top = Math.min(top, p / width); bottom = Math.max(bottom, p / width);
            }
            int w = right - left + 1, h = bottom - top + 1;
            if (left > 0 && top > 0 && right < width - 1 && bottom < height - 1 &&
                    count >= Math.max(16, pixels.length / 100) &&
                    count * 100 >= w * h * 68 && Math.max(w, h) * 10 <= Math.min(w, h) * 14)
                for (int n = 0; n < count; n++) pixels[queue[n]] = 0;
        }
    }

    private static boolean variedPalette(int[] pixels, int width, int height) {
        int[] counts = new int[12];
        int total = 0;
        int stepX = Math.max(1, width / 64), stepY = Math.max(1, height / 64);
        for (int y = 0; y < height; y += stepY) for (int x = 0; x < width; x += stepX) {
            int p = pixels[y * width + x];
            if (alpha(p) < 128 || saturation(p) < 48) continue;
            double h = hue(p);
            if (h < 0) continue;
            counts[((int) Math.round(h) + 15) % 360 / 30]++;
            total++;
        }
        for (int a = 0; a < 12; a++) for (int b = a + 1; b < 12; b++) for (int c = b + 1; c < 12; c++)
            if (counts[a] * 100 >= total * 8 && counts[b] * 100 >= total * 8 &&
                    counts[c] * 100 >= total * 8 && total > 0 &&
                    b - a >= 2 && c - b >= 2 && 12 - (c - a) >= 2) return true;
        return false;
    }

    private static int[] smoothPalette(int[] colors) {
        for (int pass = 0; pass < 3; pass++) {
            for (int axis = 0; axis < 2; axis++) {
                int[] next = new int[colors.length];
                for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++) {
                    int r = 0, g = 0, b = 0;
                    for (int delta = -4; delta <= 4; delta++) {
                        int xx = axis == 0 ? Math.max(0, Math.min(31, x + delta)) : x;
                        int yy = axis == 1 ? Math.max(0, Math.min(31, y + delta)) : y;
                        int color = colors[yy * 32 + xx];
                        r += red(color); g += green(color); b += blue(color);
                    }
                    next[y * 32 + x] = rgb(r / 9.0, g / 9.0, b / 9.0);
                }
                colors = next;
            }
        }
        return colors;
    }

    private static int[] palette(int[] pixels, int width, int height) {
        double[] r = new double[1024], g = new double[1024], b = new double[1024], weights = new double[1024];
        for (int i = 0; i < pixels.length; i++) {
            int p = pixels[i];
            if (alpha(p) < 128 || value(p) - Math.min(red(p), Math.min(green(p), blue(p))) < 24) continue;
            int cell = (i / width * 32 / height) * 32 + (i % width * 32 / width);
            weights[cell] += alpha(p);
            r[cell] += red(p) * alpha(p); g[cell] += green(p) * alpha(p); b[cell] += blue(p) * alpha(p);
        }
        int[] populated = new int[1024];
        int count = 0;
        for (int i = 0; i < 1024; i++)
            if (weights[i] > 0) {
                populated[count++] = i;
                r[i] /= weights[i]; g[i] /= weights[i]; b[i] /= weights[i];
            }
        if (count == 0) return null;
        int[] colors = new int[1024], indices = new int[8], distances = new int[8];
        for (int i = 0; i < 1024; i++) {
            if (weights[i] > 0) { colors[i] = readableBackground(rgb(r[i], g[i], b[i])); continue; }
            Arrays.fill(indices, -1); Arrays.fill(distances, Integer.MAX_VALUE);
            for (int p = 0; p < count; p++) {
                int candidate = populated[p], dx = i % 32 - candidate % 32, dy = i / 32 - candidate / 32;
                int d = dx * dx + dy * dy;
                if (d >= distances[7]) continue;
                for (int n = 0; n < 8; n++) {
                    if (d >= distances[n]) continue;
                    for (int m = 7; m > n; m--) { indices[m] = indices[m - 1]; distances[m] = distances[m - 1]; }
                    indices[n] = candidate; distances[n] = d; break;
                }
            }
            double rr = 0, gg = 0, bb = 0, total = 0;
            for (int n = 0; n < 8; n++) if (indices[n] >= 0) {
                double weight = 1.0 / (distances[n] + 1);
                rr += r[indices[n]] * weight; gg += g[indices[n]] * weight; bb += b[indices[n]] * weight;
                total += weight;
            }
            colors[i] = readableBackground(rgb(rr / total, gg / total, bb / total));
        }
        return colors;
    }

    private static double fraction(int coordinate, int size) { return size > 1 ? coordinate / (double) (size - 1) : 0; }

    private static double sample(int[] pixels, int width, int height, double x, double y, int channel) {
        x = Math.max(0, Math.min(width - 1, x)); y = Math.max(0, Math.min(height - 1, y));
        int left = (int) x, top = (int) y, right = Math.min(width - 1, left + 1), bottom = Math.min(height - 1, top + 1);
        double fx = x - left, fy = y - top;
        double a = (pixels[top * width + left] >>> channel) & 255,
                b = (pixels[top * width + right] >>> channel) & 255,
                c = (pixels[bottom * width + left] >>> channel) & 255,
                d = (pixels[bottom * width + right] >>> channel) & 255;
        return (a * (1 - fx) + b * fx) * (1 - fy) + (c * (1 - fx) + d * fx) * fy;
    }

    private static double interpolate(int a, int b, int c, int d, int channel, double fx, double fy) {
        return (((a >>> channel) & 255) * (1 - fx) + ((b >>> channel) & 255) * fx) * (1 - fy) +
                (((c >>> channel) & 255) * (1 - fx) + ((d >>> channel) & 255) * fx) * fy;
    }

    private static int samplePalette(int[] palette, double x, double y) {
        x = Math.max(0, Math.min(31, x)); y = Math.max(0, Math.min(31, y));
        int left = (int) x, top = (int) y, right = Math.min(31, left + 1), bottom = Math.min(31, top + 1);
        double fx = x - left, fy = y - top;
        int a = palette[top * 32 + left], b = palette[top * 32 + right],
                c = palette[bottom * 32 + left], d = palette[bottom * 32 + right];
        return rgb(interpolate(a, b, c, d, 16, fx, fy), interpolate(a, b, c, d, 8, fx, fy),
                interpolate(a, b, c, d, 0, fx, fy));
    }

    private static int colorDistanceSquared(int a, int b) {
        int r = red(a) - red(b), g = green(a) - green(b), bdiff = blue(a) - blue(b);
        return r * r + g * g + bdiff * bdiff;
    }

    private static int[] elementColors(int[] pixels, int[] indices, int count) {
        int first = -1;
        boolean multiple = false;
        for (int i = 0; i < count; i++) {
            int p = pixels[indices[i]];
            if (alpha(p) < 200) continue;
            int color = p & 0x00ffffff;
            if (first < 0) first = color;
            else if (first != color) { multiple = true; break; }
        }
        if (!multiple) return first < 0 ? new int[0] : new int[]{first};
        int[] counts = new int[4096], reds = new int[4096], greens = new int[4096], blues = new int[4096];
        int visible = 0;
        for (int i = 0; i < count; i++) {
            int p = pixels[indices[i]];
            if (alpha(p) < 200) continue;
            int bin = ((red(p) >> 4) << 8) | ((green(p) >> 4) << 4) | (blue(p) >> 4);
            counts[bin]++; reds[bin] += red(p); greens[bin] += green(p); blues[bin] += blue(p);
            visible++;
        }
        int[] colors = new int[4096];
        int size = 0, minimum = Math.max(1, visible / 100);
        for (;;) {
            int best = -1;
            for (int i = 0; i < counts.length; i++)
                if (counts[i] >= minimum && (best < 0 || counts[i] > counts[best])) best = i;
            if (best < 0) break;
            int color = rgb(reds[best] / counts[best], greens[best] / counts[best], blues[best] / counts[best]);
            counts[best] = 0;
            boolean similar = false;
            for (int i = 0; i < size; i++)
                if (colorDistanceSquared(color, colors[i]) <= 25) { similar = true; break; }
            if (!similar) colors[size++] = color;
        }
        for (int i = 0; i < size; i++) for (int j = i + 1; j < size; j++)
            if (luminance(colors[j]) > luminance(colors[i])) {
                int temp = colors[i]; colors[i] = colors[j]; colors[j] = temp;
            }
        return Arrays.copyOf(colors, size);
    }

    private static double[] elementLevels(int[] colors) {
        double[] levels = new double[colors.length];
        if (colors.length == 0) return levels;
        double total = 0;
        for (int i = 1; i < colors.length; i++) {
            total += Math.sqrt(colorDistanceSquared(colors[i - 1], colors[i]));
            levels[i] = total;
        }
        double range = 1.0 - 1.0 / colors.length;
        for (int i = 0; i < levels.length; i++)
            levels[i] = total == 0 ? 1 : 1 - range * levels[i] / total;
        return levels;
    }

    static double elementOpacity(int pixel, int[] colors, double[] levels) {
        if (colors.length == 0) return 1;
        int nearestDistance = Integer.MAX_VALUE;
        for (int color : colors)
            nearestDistance = Math.min(nearestDistance, colorDistanceSquared(pixel, color));
        if (nearestDistance == 0) {
            for (int i = 0; i < colors.length; i++)
                if (colorDistanceSquared(pixel, colors[i]) == 0) return levels[i];
        }
        double radius = Math.sqrt(nearestDistance) + 128;
        double limit = radius * radius, weighted = 0, weightSum = 0;
        for (int i = 0; i < colors.length; i++) {
            int distance = colorDistanceSquared(pixel, colors[i]);
            if (distance >= limit) continue;
            double taper = 1 - distance / limit;
            double weight = taper * taper / distance;
            weighted += weight * levels[i];
            weightSum += weight;
        }
        return weighted / weightSum;
    }

    static int[] componentOpacity(int[] artwork, int[] colorPixels, int width, int height, int[] componentCount) {
        int[] opacity = new int[artwork.length], visited = new int[artwork.length], queue = new int[artwork.length];
        componentCount[0] = 0;
        for (int start = 0; start < artwork.length; start++) {
            if (visited[start] != 0 || alpha(artwork[start]) == 0) continue;
            componentCount[0]++;
            int head = 0, tail = 0;
            queue[tail++] = start;
            visited[start] = 1;
            while (head < tail) {
                int index = queue[head++], x = index % width, y = index / width;
                for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) {
                    if ((dx == 0 && dy == 0) || x + dx < 0 || x + dx >= width ||
                            y + dy < 0 || y + dy >= height) continue;
                    int next = index + dy * width + dx;
                    if (visited[next] == 0 && alpha(artwork[next]) > 0) {
                        visited[next] = 1;
                        queue[tail++] = next;
                    }
                }
            }
            int[] colors = elementColors(colorPixels, queue, tail);
            double[] levels = elementLevels(colors);
            for (int i = 0; i < tail; i++) {
                int index = queue[i];
                opacity[index] = clamp(alpha(artwork[index]) * elementOpacity(colorPixels[index], colors, levels));
            }
        }
        return opacity;
    }

    private static int[] gradientElements(int[] pixels, int width, int height) {
        boolean[] occupied = new boolean[4096];
        int distinct = 0;
        for (int p : pixels) if (alpha(p) >= 200) {
            int bin = ((red(p) >> 4) << 8) | ((green(p) >> 4) << 4) | (blue(p) >> 4);
            if (!occupied[bin]) { occupied[bin] = true; distinct++; }
        }
        if (distinct < 3) return pixels;
        int[] visited = new int[pixels.length], queue = new int[pixels.length], bins = new int[4096];
        int[] result = pixels;
        int component = 0;
        for (int start = 0; start < pixels.length; start++) {
            if (visited[start] != 0 || alpha(pixels[start]) < 200) continue;
            component++;
            int head = 0, tail = 0, binCount = 0;
            long r = 0, g = 0, b = 0;
            int minR = 255, minG = 255, minB = 255, maxR = 0, maxG = 0, maxB = 0;
            queue[tail++] = start;
            visited[start] = component;
            while (head < tail) {
                int index = queue[head++], p = pixels[index], x = index % width, y = index / width;
                int pr = red(p), pg = green(p), pb = blue(p);
                r += pr; g += pg; b += pb;
                minR = Math.min(minR, pr); maxR = Math.max(maxR, pr);
                minG = Math.min(minG, pg); maxG = Math.max(maxG, pg);
                minB = Math.min(minB, pb); maxB = Math.max(maxB, pb);
                int bin = ((pr >> 4) << 8) | ((pg >> 4) << 4) | (pb >> 4);
                if (bins[bin] != component) { bins[bin] = component; binCount++; }
                for (int direction = 0; direction < 4; direction++) {
                    if ((direction == 0 && x == 0) || (direction == 1 && x + 1 == width) ||
                            (direction == 2 && y == 0) || (direction == 3 && y + 1 == height)) continue;
                    int next = index + (direction == 0 ? -1 : direction == 1 ? 1 :
                            direction == 2 ? -width : width);
                    if (visited[next] == 0 && alpha(pixels[next]) >= 200 &&
                            colorDistanceSquared(p, pixels[next]) <= 192) {
                        visited[next] = component;
                        queue[tail++] = next;
                    }
                }
            }
            int span = Math.max(maxR - minR, Math.max(maxG - minG, maxB - minB));
            if (tail < 16 || binCount < 3 || span < 32) continue;
            if (result == pixels) result = pixels.clone();
            int color = rgb(r / (double) tail, g / (double) tail, b / (double) tail);
            for (int i = 0; i < tail; i++)
                result[queue[i]] = (pixels[queue[i]] & 0xff000000) | (color & 0x00ffffff);
        }
        return result;
    }

    private static boolean backingEdgePixel(int p) {
        return distance(p, 0xffffffff) <= 48 &&
                value(p) - Math.min(red(p), Math.min(green(p), blue(p))) <= 16;
    }

    private static boolean whiteBacking(int[] source, int width, int left, int top, int right, int bottom) {
        int aw = right - left + 1, ah = bottom - top + 1;
        if (aw < 16 || ah < 16) return false;
        int edge = 0, whiteEdge = 0, whiteArea = 0;
        for (int y = top; y <= bottom; y++) {
            int first = left, last = right;
            while (first <= right && alpha(source[y * width + first]) < 128) first++;
            while (last >= first && alpha(source[y * width + last]) < 128) last--;
            if (first > last) continue;
            edge += 2;
            if (backingEdgePixel(source[y * width + first])) whiteEdge++;
            if (backingEdgePixel(source[y * width + last])) whiteEdge++;
            for (int x = first; x <= last; x++)
                if (alpha(source[y * width + x]) >= 128 && distance(source[y * width + x], 0xffffffff) <= 8)
                    whiteArea++;
        }
        for (int x = left; x <= right; x++) {
            int first = top, last = bottom;
            while (first <= bottom && alpha(source[first * width + x]) < 128) first++;
            while (last >= first && alpha(source[last * width + x]) < 128) last--;
            if (first > last) continue;
            edge += 2;
            if (backingEdgePixel(source[first * width + x])) whiteEdge++;
            if (backingEdgePixel(source[last * width + x])) whiteEdge++;
        }
        return edge > 0 && whiteEdge * 10 >= edge * 6 && whiteArea * 100 >= aw * ah * 15;
    }

    private static int[] removeBackingShadow(int[] source, int[] artwork, int width, int height) {
        if (source == artwork) return artwork;
        int left = width, top = height, right = -1, bottom = -1;
        for (int i = 0; i < source.length; i++) if (alpha(source[i]) > 0) {
            left = Math.min(left, i % width); right = Math.max(right, i % width);
            top = Math.min(top, i / width); bottom = Math.max(bottom, i / width);
        }
        if (right < left || !whiteBacking(source, width, left, top, right, bottom)) return artwork;
        int aw = right - left + 1, ah = bottom - top + 1;
        int[] visited = new int[artwork.length], queue = new int[artwork.length];
        int[] result = artwork;
        for (int start = 0; start < artwork.length; start++) {
            if (visited[start] != 0 || alpha(artwork[start]) == 0) continue;
            int head = 0, tail = 0, minX = width, maxX = -1, minY = height, maxY = -1;
            long alphaSum = 0;
            boolean neutral = true, interior = false;
            queue[tail++] = start;
            visited[start] = 1;
            while (head < tail) {
                int index = queue[head++], p = artwork[index], x = index % width, y = index / width;
                minX = Math.min(minX, x); maxX = Math.max(maxX, x);
                minY = Math.min(minY, y); maxY = Math.max(maxY, y);
                alphaSum += alpha(p);
                neutral &= value(p) - Math.min(red(p), Math.min(green(p), blue(p))) <= 16;
                interior |= x >= left + aw / 5 && x <= right - aw / 5 &&
                        y >= top + ah / 5 && y <= bottom - ah / 5;
                for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) {
                    if ((dx == 0 && dy == 0) || x + dx < 0 || x + dx >= width ||
                            y + dy < 0 || y + dy >= height) continue;
                    int next = index + dy * width + dx;
                    if (visited[next] == 0 && alpha(artwork[next]) > 0) {
                        visited[next] = 1;
                        queue[tail++] = next;
                    }
                }
            }
            if (!neutral || interior || alphaSum > 48L * tail || tail * 4 > aw * ah ||
                    (maxX - minX + 1) * 10 < aw * 8 || (maxY - minY + 1) * 10 < ah * 8) continue;
            if (result == artwork) result = artwork.clone();
            for (int i = 0; i < tail; i++) result[queue[i]] = 0;
        }
        return result;
    }

    static double whiteBackingScale(int[] source, int[] artwork, int width, int height,
            int left, int top, int right, int bottom) {
        int aw = right - left + 1, ah = bottom - top + 1;
        if (!whiteBacking(source, width, left, top, right, bottom)) return 0;
        int count = 0;
        int contentLeft = width, contentRight = -1, contentTop = height, contentBottom = -1;
        int backingLeft = width, backingRight = -1, backingTop = height, backingBottom = -1;
        for (int y = top; y <= bottom; y++) for (int x = left; x <= right; x++) {
            int i = y * width + x;
            if (alpha(source[i]) >= 128 && distance(source[i], 0xffffffff) <= 8) {
                backingLeft = Math.min(backingLeft, x); backingRight = Math.max(backingRight, x);
                backingTop = Math.min(backingTop, y); backingBottom = Math.max(backingBottom, y);
            }
            if (alpha(artwork[i]) > 0) {
                if (alpha(artwork[i]) >= 128) count++;
                contentLeft = Math.min(contentLeft, x); contentRight = Math.max(contentRight, x);
                contentTop = Math.min(contentTop, y); contentBottom = Math.max(contentBottom, y);
            }
        }
        if (count * 100 < aw * ah) return 0;
        double centerX = (left + right + 1) * 0.5, centerY = (top + bottom + 1) * 0.5;
        double extentX = Math.max(centerX - contentLeft, contentRight + 1 - centerX);
        double extentY = Math.max(centerY - contentTop, contentBottom + 1 - centerY);
        double backingX = Math.min(centerX - backingLeft, backingRight + 1 - centerX);
        double backingY = Math.min(centerY - backingTop, backingBottom + 1 - centerY);
        if (backingX <= 0 || backingY <= 0) return 0;
        double target = Math.max(width * 1.02 / (2 * backingX), height * 1.02 / (2 * backingY));
        double limit = Math.min(width * 0.98 / (2 * extentX), height * 0.98 / (2 * extentY));
        return Math.min(target, limit);
    }

    static int[] render(int[] source, int width, int height) {
        return render(source, width, height, null, null);
    }

    static int[] render(int[] source, int width, int height, Runnable onWhiteElementsRemoved,
            Runnable onWhiteBackingZoomed) {
        return render(source, width, height, onWhiteElementsRemoved, onWhiteBackingZoomed, null);
    }

    static int[] render(int[] source, int width, int height, Runnable onWhiteElementsRemoved,
            Runnable onWhiteBackingZoomed, Runnable onGradientDetected) {
        return render(source, width, height, onWhiteElementsRemoved, onWhiteBackingZoomed, onGradientDetected, null);
    }

    static int[] render(int[] source, int width, int height, Runnable onWhiteElementsRemoved,
            Runnable onWhiteBackingZoomed, Runnable onGradientDetected, Runnable onIndependentComponents) {
        if (width <= 0 || height <= 0 || width > 512 || height > 512 ||
                source == null || source.length != width * height) throw new IllegalArgumentException("icon pixels");
        int[] pixels = source.clone();
        int[] artworkPixels = removeBackingShadow(source, removeWhiteElements(source, width, height), width, height);
        int[] colorPixels = gradientElements(artworkPixels, width, height);
        int[] componentCount = {0};
        int[] allOpacity = componentOpacity(artworkPixels, colorPixels, width, height, componentCount);
        Sample edge = new Sample();
        int edgeCount = 0, insetX = Math.max(1, width / 5), insetY = Math.max(1, height / 5);
        for (int i = 0; i < pixels.length; i++) {
            int x = i % width, y = i / width;
            if (x < insetX || x >= width - insetX || y < insetY || y >= height - insetY) {
                edge.add(pixels[i]); edgeCount++;
            }
        }
        int background = edge.visible >= edgeCount * 255 * 0.2 ? edge.color(edge.visible * 0.2) : 0;
        boolean removedFlat = removeFlat(pixels, width, height);
        if (!removedFlat && background != 0) {
            removeSampled(pixels, width, height, background);
        }
        clearHighlights(pixels, width, height);
        if (background == 0) {
            Sample artwork = new Sample();
            for (int p : pixels) artwork.add(p);
            background = artwork.color(artwork.chromatic * 0.8);
        }
        boolean varied = variedPalette(source, width, height);
        int[] palette = varied ? palette(source, width, height) :
                background == 0 ? palette(pixels, width, height) : null;
        if (varied && palette != null) palette = smoothPalette(palette);
        if (background == 0 && palette == null) background = rgb(44, 104, 170);
        if (background != 0) background = readableBackground(background);
        SolidBackground solid = palette == null ? new SolidBackground(background) : null;
        int[] output = new int[pixels.length];
        for (int i = 0; i < output.length; i++) {
            int x = i % width, y = i / width;
            double brightness;
            int color;
            if (palette == null) {
                double dx = (x + 0.5 - width * 0.2) / Math.max(width, height),
                        dy = (y + 0.5 - height * 0.2) / Math.max(width, height);
                brightness = 1.08 - 0.16 * Math.min(1, Math.sqrt(dx * dx + dy * dy) / 1.15);
                color = background;
            } else {
                double px = (x + 0.5) * 32 / width - 0.5, py = (y + 0.5) * 32 / height - 0.5;
                color = samplePalette(palette, px, py);
                brightness = 1.08 - 0.16 * (fraction(x, width) + fraction(y, height)) * 0.5;
            }
            output[i] = solid != null
                    ? solid.color(brightness)
                    : hsv(Math.max(0, hue(color)), saturation(color), Math.min(255, value(color) * brightness));
        }
        int left = width, top = height, right = -1, bottom = -1;
        boolean fullyOpaque = true;
        for (int i = 0; i < source.length; i++) {
            if (alpha(source[i]) != 255) fullyOpaque = false;
            if (alpha(source[i]) == 0) continue;
            left = Math.min(left, i % width); right = Math.max(right, i % width);
            top = Math.min(top, i / width); bottom = Math.max(bottom, i / width);
        }
        if (right < left || bottom < top) return output;
        int aw = right - left + 1, ah = bottom - top + 1;
        int[] opacity = new int[aw * ah];
        for (int y = 0; y < ah; y++) for (int x = 0; x < aw; x++) {
            int index = (y + top) * width + x + left;
            opacity[y * aw + x] = allOpacity[index];
        }
        boolean fullSquare = fullyOpaque && width == height;
        double scale = Math.min((fullSquare ? width : Math.max(1, (int) (width * 0.7))) / (double) aw,
                (fullSquare ? height : Math.max(1, (int) (height * 0.7))) / (double) ah);
        double backingScale = whiteBackingScale(source, artworkPixels, width, height, left, top, right, bottom);
        if (backingScale > scale) scale = backingScale;
        else backingScale = 0;
        int ow = Math.max(1, (int) Math.round(aw * scale)), oh = Math.max(1, (int) Math.round(ah * scale));
        int ox = (width - ow) / 2, oy = (height - oh) / 2;
        boolean unscaled = aw == ow && ah == oh;
        for (int y = Math.max(0, -oy); y < Math.min(oh, height - oy); y++)
            for (int x = Math.max(0, -ox); x < Math.min(ow, width - ox); x++) {
            double a = (unscaled ? opacity[y * aw + x] :
                    sample(opacity, aw, ah, (x + 0.5) * aw / ow - 0.5,
                            (y + 0.5) * ah / oh - 0.5, 0)) / 255;
            int index = (y + oy) * width + x + ox, under = output[index];
            output[index] = rgb(255 * a + red(under) * (1 - a),
                    255 * a + green(under) * (1 - a),
                    255 * a + blue(under) * (1 - a));
        }
        if (artworkPixels != source && onWhiteElementsRemoved != null) onWhiteElementsRemoved.run();
        if (backingScale > 0 && onWhiteBackingZoomed != null) onWhiteBackingZoomed.run();
        if (colorPixels != artworkPixels && onGradientDetected != null) onGradientDetected.run();
        if (componentCount[0] > 1 && onIndependentComponents != null) onIndependentComponents.run();
        return output;
    }
}
