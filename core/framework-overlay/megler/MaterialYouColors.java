package megler;

import android.content.res.Resources;
import java.util.Arrays;

/** Android 12+ dynamic-colour resources backed by the native Aurora palettes, not application colour overrides. */
public final class MaterialYouColors {
    public static final int FIRST = 0x0106001d, LAST = 0x010600d1;
    private static final int BG = 0, TEXT = 1, SECONDARY = 2, ACCENT = 3, ACCENT2 = 4,
            CONTAINER = 5, ACCENT3 = 6, ERROR = 7, COUNT = 8;
    private static final int[] SHADES = {0, 10, 50, 100, 200, 300, 400, 500, 600, 700, 800, 900, 1000};
    private static final int[] TONES = {100, 99, 95, 90, 80, 70, 60, 50, 40, 30, 20, 10, 0};
    private static final int[] STOPS = {0, 10, 20, 30, 40, 80, 90, 100};
    private static final String[] PALETTES = {"system_neutral1", "system_neutral2", "system_accent1",
            "system_accent2", "system_accent3"};
    private static final String[] ROLES = {
        "primary_container", "on_primary_container", "primary", "on_primary",
        "secondary_container", "on_secondary_container", "secondary", "on_secondary",
        "tertiary_container", "on_tertiary_container", "tertiary", "on_tertiary",
        "background", "on_background", "surface", "on_surface", "surface_container_low",
        "surface_container_lowest", "surface_container", "surface_container_high", "surface_container_highest",
        "surface_bright", "surface_dim", "surface_variant", "on_surface_variant", "outline",
        "error", "on_error", "error_container", "on_error_container",
        "control_activated", "control_normal", "control_highlight",
        "text_primary_inverse", "text_secondary_and_tertiary_inverse", "text_primary_inverse_disable_only",
        "text_secondary_and_tertiary_inverse_disabled", "text_hint_inverse",
        "palette_key_color_primary", "palette_key_color_secondary", "palette_key_color_tertiary",
        "palette_key_color_neutral", "palette_key_color_neutral_variant"
    };
    private static final String[] FIXED = {
        "primary_fixed", "primary_fixed_dim", "on_primary_fixed", "on_primary_fixed_variant",
        "secondary_fixed", "secondary_fixed_dim", "on_secondary_fixed", "on_secondary_fixed_variant",
        "tertiary_fixed", "tertiary_fixed_dim", "on_tertiary_fixed", "on_tertiary_fixed_variant",
        "outline_variant_light", "outline_variant_dark", "surface_disabled", "on_surface_disabled", "outline_disabled"
    };
    private static int[] sNative, sColors;
    private static long sRevision;
    private static boolean sNight, sLogged, sMissingLogged;

    private MaterialYouColors() {}

    public static boolean has(int id) { return id >= FIRST && id <= LAST; }

    public static String name(int id) {
        int at = id - FIRST;
        if (!has(id)) return null;
        if (at < 65) return PALETTES[at / 13] + "_" + SHADES[at % 13];
        at -= 65;
        if (at < 2 * ROLES.length)
            return "system_" + ROLES[at % ROLES.length] + (at < ROLES.length ? "_light" : "_dark");
        at -= 2 * ROLES.length;
        if (at < FIXED.length) return "system_" + FIXED[at];
        return "system_error_" + SHADES[at - FIXED.length];
    }

    public static int identifier(String name) {
        if (name == null || !name.startsWith("system_")) return 0;
        for (int id = FIRST; id <= LAST; id++) if (name.equals(name(id))) return id;
        return 0;
    }

    public static synchronized int color(int id) {
        if (!has(id)) throw new IllegalArgumentException("Not a Material You colour: " + id);
        updateNative();
        if (sNative == null) {
            if (!sMissingLogged) {
                sMissingLogged = true;
                android.util.Log.w("AuroraStyle", "Material You bridge: native Aurora palettes unavailable");
            }
            throw new Resources.NotFoundException("Native Aurora palette unavailable for " + name(id));
        }
        if (sColors == null) sColors = make(sNative, sNight);
        if (!sLogged) {
            sLogged = true;
            android.util.Log.i("AuroraStyle", "ACL aurora-style: Material You native palettes: light background=#"
                    + Integer.toHexString(sNative[BG]) + " accent=#" + Integer.toHexString(sNative[ACCENT])
                    + "; dark background=#" + Integer.toHexString(sNative[COUNT + BG])
                    + " accent=#" + Integer.toHexString(sNative[COUNT + ACCENT]));
        }
        return sColors[id - FIRST];
    }

    public static synchronized long revision() {
        updateNative();
        return sRevision;
    }

    private static void updateNative() {
        int[] snapshot = Native.materialYouColors();
        if (snapshot == null || snapshot.length != 2 * COUNT) {
            if (sNative != null) { sNative = sColors = null; sRevision++; }
            return;
        }
        boolean night = Native.nightMode();
        if (!Arrays.equals(snapshot, sNative) || night != sNight) {
            sNative = snapshot.clone();
            sColors = null;
            sNight = night;
            sRevision++;
        }
    }

    private static int[] make(int[] source, boolean night) {
        int[][] p = new int[2][COUNT];
        for (int scheme = 0; scheme < 2; scheme++) {
            int bg = source[scheme * COUNT + BG];
            if ((bg >>> 24) != 255)
                throw new Resources.NotFoundException("Material You bridge requires an opaque native Aurora background");
            for (int i = 0; i < COUNT; i++) p[scheme][i] = over(source[scheme * COUNT + i], bg);
        }
        int[] light = p[0], dark = p[1], out = new int[LAST - FIRST + 1];
        int at = 0;
        // Android 12/13 expose tonal slots rather than semantic roles. Interpolate only between native Aurora anchors.
        for (int palette = 0; palette < 5; palette++)
            for (int tone : TONES) out[at++] = tone(palette, tone, light, dark);
        for (int scheme = 0; scheme < 2; scheme++) {
            int[] c = p[scheme], inverse = p[1 - scheme];
            int[] accents = {ACCENT, ACCENT2, ACCENT3};
            for (int accent : accents) {
                out[at++] = c[CONTAINER];
                out[at++] = c[TEXT];
                out[at++] = c[accent];
                out[at++] = on(c[accent], light, dark);
            }
            int[] surfaces = {BG, TEXT, BG, TEXT, BG, BG, BG, BG, BG, BG, BG, CONTAINER, SECONDARY, SECONDARY};
            for (int slot : surfaces) out[at++] = c[slot];
            out[at++] = c[ERROR]; out[at++] = on(c[ERROR], light, dark);
            out[at++] = c[ERROR]; out[at++] = on(c[ERROR], light, dark);
            out[at++] = c[ACCENT]; out[at++] = c[SECONDARY];
            out[at++] = source[scheme * COUNT + CONTAINER];
            out[at++] = inverse[TEXT]; out[at++] = inverse[SECONDARY];
            out[at++] = inverse[TEXT]; out[at++] = inverse[SECONDARY]; out[at++] = inverse[SECONDARY];
            out[at++] = c[ACCENT]; out[at++] = c[ACCENT2]; out[at++] = c[ACCENT3];
            out[at++] = c[TEXT]; out[at++] = c[SECONDARY];
        }
        for (int accent : new int[] {ACCENT, ACCENT2, ACCENT3}) {
            out[at++] = light[CONTAINER]; out[at++] = dark[accent];
            out[at++] = light[TEXT]; out[at++] = light[SECONDARY];
        }
        out[at++] = light[SECONDARY]; out[at++] = dark[SECONDARY];
        int[] active = p[night ? 1 : 0];
        out[at++] = alpha(active[BG], 0x66);
        out[at++] = alpha(active[TEXT], 0x61);
        out[at++] = alpha(active[SECONDARY], 0x1f);
        for (int tone : TONES) out[at++] = tone(5, tone, light, dark);
        return out;
    }

    private static int tone(int palette, int tone, int[] light, int[] dark) {
        int[] anchors;
        if (palette < 2) {
            anchors = new int[] {dark[BG], light[TEXT], dark[BG], light[SECONDARY], light[SECONDARY],
                    palette == 0 ? dark[TEXT] : dark[SECONDARY], dark[TEXT], light[BG]};
        } else {
            int accent = palette == 2 ? ACCENT : palette == 3 ? ACCENT2 : palette == 4 ? ACCENT3 : ERROR;
            int low = palette == 5 ? blend(dark[BG], dark[ERROR], 1, 3) : dark[CONTAINER];
            int high = palette == 5 ? blend(light[BG], light[ERROR], 1, 3) : light[CONTAINER];
            anchors = new int[] {dark[BG], light[TEXT], light[TEXT], low,
                    light[accent], dark[accent], high, light[BG]};
        }
        for (int i = 1; i < STOPS.length; i++)
            if (tone <= STOPS[i]) return blend(anchors[i - 1], anchors[i], tone - STOPS[i - 1], STOPS[i] - STOPS[i - 1]);
        return anchors[anchors.length - 1];
    }

    private static int on(int color, int[] light, int[] dark) {
        double l = luminance(color), a = luminance(light[TEXT]), b = luminance(dark[TEXT]);
        double ca = (Math.max(l, a) + 0.05) / (Math.min(l, a) + 0.05);
        double cb = (Math.max(l, b) + 0.05) / (Math.min(l, b) + 0.05);
        return ca >= cb ? light[TEXT] : dark[TEXT];
    }

    private static double luminance(int color) {
        double[] weights = {0.2126, 0.7152, 0.0722};
        double result = 0;
        for (int i = 0; i < 3; i++) {
            double c = ((color >>> (16 - 8 * i)) & 255) / 255.0;
            result += weights[i] * (c <= 0.04045 ? c / 12.92 : Math.pow((c + 0.055) / 1.055, 2.4));
        }
        return result;
    }

    private static int alpha(int color, int alpha) { return color & 0x00ffffff | alpha << 24; }
    private static int over(int color, int background) { return blend(background, color, color >>> 24, 255); }
    private static int blend(int a, int b, int n, int d) {
        int out = 0xff000000;
        for (int shift = 0; shift <= 16; shift += 8)
            out |= ((((a >>> shift) & 255) * (d - n) + ((b >>> shift) & 255) * n + d / 2) / d) << shift;
        return out;
    }
}
