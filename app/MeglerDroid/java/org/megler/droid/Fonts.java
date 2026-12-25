package org.megler.droid;

import java.io.File;
import java.util.ArrayList;
import java.util.List;

/**
 * This phone's own fonts for the writing the Android root has none for (megler_run_config.host_fonts): Chinese, Japanese,
 * Korean, emoji, and the scripts of the Middle East and India. The app's views are drawn by the phone's Skia already
 * (HostGfx), which falls back on them by itself; these are for what draws its own text out of Android's font list -- a
 * WebView's Chromium, Flutter. Each "path|index|langs", in the order a character with no language to go by looks.
 */
final class Fonts {
    private Fonts() {}

    /** A font file of /system/fonts, its face in a collection, the languages fonts.xml gives it. Newer names first. */
    private static final String[][] KNOWN = {
        { "NotoSansCJK-Regular.ttc", "2", "zh-Hans" },
        { "NotoSansCJK-Regular.ttc", "3", "zh-Hant zh-Bopo" },
        { "NotoSansCJK-Regular.ttc", "0", "ja" },
        { "NotoSansCJK-Regular.ttc", "1", "ko" },
        { "NotoSansSC-Regular.otf", "0", "zh-Hans" },
        { "NotoSansTC-Regular.otf", "0", "zh-Hant" },
        { "NotoSansJP-Regular.otf", "0", "ja" },
        { "NotoSansKR-Regular.otf", "0", "ko" },
        { "DroidSansFallback.ttf", "0", "zh-Hans zh-Hant ja ko" },
        { "DroidSansFallbackFull.ttf", "0", "zh-Hans zh-Hant ja ko" },
        { "NotoColorEmoji.ttf", "0", "und-Zsye" },
        { "NotoNaskhArabic-Regular.ttf", "0", "und-Arab" },
        { "NotoNaskhArabicUI-Regular.ttf", "0", "und-Arab" },
        { "DroidNaskh-Regular.ttf", "0", "und-Arab" },
        { "NotoSansHebrew-Regular.ttf", "0", "und-Hebr" },
        { "DroidSansHebrew-Regular.ttf", "0", "und-Hebr" },
        { "NotoSansThai-Regular.ttf", "0", "und-Thai" },
        { "DroidSansThai.ttf", "0", "und-Thai" },
        { "NotoSansDevanagari-Regular.otf", "0", "und-Deva" },
        { "NotoSansDevanagari-Regular.ttf", "0", "und-Deva" },
        { "DroidSansDevanagari-Regular.ttf", "0", "und-Deva" },
        { "NotoSansArmenian-Regular.otf", "0", "und-Armn" },
        { "NotoSansGeorgian-Regular.otf", "0", "und-Geor" },
        { "NotoSansEthiopic-Regular.ttf", "0", "und-Ethi" },
    };

    static String[] host() {
        List<String> out = new ArrayList<String>();
        List<String> langsSeen = new ArrayList<String>();
        for (String[] k : KNOWN) {
            File f = new File("/system/fonts", k[0]);
            if (!f.isFile() || langsSeen.contains(k[2])) continue;
            langsSeen.add(k[2]);
            out.add(f.getPath() + "|" + k[1] + "|" + k[2]);
            if (out.size() == 16) break;
        }
        return out.toArray(new String[0]);
    }
}
