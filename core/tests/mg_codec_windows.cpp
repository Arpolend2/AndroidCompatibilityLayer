// The test program's way to the shell's decoders: megler_codec_host as
// app/Megler/player/CodecHost.cpp implements it over Media Foundation's
// decoder transforms, for mg_tests --codec-windows (mg_tests_main.c), which
// runs the codec's tests over real decoders (mg_codec_tests.c) with it.
//
// What that shows: the host's own work -- the decoders found and made, the
// input and output types set, samples in, pictures and sound out, a change of
// size followed, a flush, a drain -- with Windows' own decoders, and that the
// core's codec hands them what they take. What it cannot show: this is a PC's
// Windows, whose decoders are not a phone's (whether the phone has an H.265
// decoder, and how fast its H.264 one is, is found out there).
//
// Only tools/build-tests.sh win builds this file, with CodecHost.cpp itself
// and the shell's Strings.cpp beside it; the shell's log is stood in for by
// mg_storage_windows.cpp, which is built with them.
#include "pch.h"

#include "player/CodecHost.h"
#include "player/MediaHost.h"
#include "shell/Strings.h"

#include <cstdio>

extern "C" {

/// The shell's decoders.
const megler_codec_host* mg_codec_windows_host(void) {
    static megler_codec_host host;
    host = megler::app::CodecHost::shared().callbacks();
    return &host;
}

/// P010 rather than NV12 from decoders that offer both (CodecHost::preferTenBits).
void mg_codec_windows_ten_bits(int prefer) { megler::app::CodecHost::shared().preferTenBits(prefer != 0); }

/// A decoder's call that does not return in time is given up on (CodecHost::checkCallLimit): 1 when it is.
int mg_codec_windows_call_limit(void) { return megler::app::CodecHost::checkCallLimit() ? 1 : 0; }

/// How much of a picture whose decoder said no size is shown, the app having configured a size (CodecHost::shownSize).
void mg_codec_windows_shown_size(int asked_width, int asked_height, int width, int height, int* shown_width, int* shown_height) {
    megler::app::CodecHost::shownSize(asked_width, asked_height, width, height, shown_width, shown_height);
}

/// The shell's reader of whole files (MediaHost), which a Java app's MediaPlayer and SoundPool hand MP3 and M4A files to.
const megler_media_host* mg_media_windows_host(void) {
    static megler_media_host host;
    host = megler::app::MediaHost::shared().callbacks();
    return &host;
}

/// The limits a picture decoder is said to have (CodecHost::decideLimits) for classes of device that this PC is not: a
/// Lumia 650's Adreno 304 at feature level 9_3, an Elite x3's Adreno 530, a PC's, none known; and this PC's own, H.264's and
/// H.265's as the host says them. What went wrong goes into `out`, a line each; the number of failures is returned and
/// the checks made are added to *checks.
int mg_codec_windows_limits_check(char* out, size_t size, int* checks) {
    struct Case {
        const char* adapter;
        int level;
        bool known, profile;
        int probedW, probedH, w, h, rate;
        bool hardware;
    };
    static const Case cases[] = {
        {"Qualcomm Adreno 304", 0x9300, true, true, 4096, 2304, 1920, 1088, 30, true},   // DXVA takes anything: the class says 1080p30
        {"Qualcomm Adreno 304", 0x9300, true, true, 1280, 720, 1280, 720, 60, true},     // DXVA takes 720p: as fast as the class's rate lets it
        {"Qualcomm Adreno 304", 0x9300, true, false, 0, 0, 1280, 720, 30, false},        // no DXVA decoder: software on four Cortex-A7s
        {"Qualcomm(R) Adreno(TM) 530 GPU", 0xb100, true, true, 4096, 2304, 3840, 2160, 30, true},
        {"Qualcomm Adreno 530", 0xb100, true, true, 1920, 1088, 1920, 1088, 60, true},
        {"Qualcomm Adreno 530", 0xb100, true, true, 0, 0, 3840, 2160, 30, true},         // DXVA says no size: the class says
        {"Qualcomm Adreno 405", 0x9300, true, true, 3840, 2160, 1920, 1088, 60, true},
        {"NVIDIA GeForce RTX 3060", 0xc100, true, true, 4096, 2304, 4096, 2304, 60, true},
        {"Intel(R) HD Graphics 4000", 0xb000, true, false, 0, 0, 1920, 1088, 60, false},
        {"", 0, false, false, 0, 0, 1920, 1088, 30, false},
    };
    std::string said;
    int failed = 0;
    for (const Case& c : cases) {
        std::string why;
        const megler_codec_limits l = megler::app::CodecHost::decideLimits(c.adapter, c.level, c.known, c.profile, c.probedW, c.probedH, &why);
        (*checks)++;
        if (l.max_width != c.w || l.max_height != c.h || l.max_rate != c.rate || l.hardware != c.hardware) {
            failed++;
            said += megler::app::format("FAIL: %s, level %x, DXVA %dx%d: %dx%d at %d%s, not %dx%d at %d (%s)\n", c.adapter, unsigned(c.level), c.probedW, c.probedH,
                                         l.max_width, l.max_height, l.max_rate, l.hardware ? "" : " in software", c.w, c.h, c.rate, why.c_str());
        }
    }
    const megler_codec_host host = megler::app::CodecHost::shared().callbacks();
    for (int kind : {MEGLER_CODEC_H264, MEGLER_CODEC_H265}) {
        megler_codec_limits l = {};
        (*checks)++;
        const bool ok = host.limits && host.limits(host.user, kind, &l);
        if (!ok || l.max_width < 1280 || l.max_height < 720 || l.max_width < l.max_height || l.max_rate < 30 || l.max_rate > 60) {
            failed++;
            said += megler::app::format("FAIL: this PC's %s limits: %dx%d at %d\n", kind == MEGLER_CODEC_H264 ? "H.264" : "H.265", l.max_width, l.max_height, l.max_rate);
        } else {
            said += megler::app::format("this PC's %s decoder: up to %dx%d at %d%s\n", kind == MEGLER_CODEC_H264 ? "H.264" : "H.265", l.max_width, l.max_height,
                                         l.max_rate, l.hardware ? " (DXVA)" : " (in software)");
        }
    }
    snprintf(out, size, "%s", said.c_str());
    return failed;
}

/// The marks of decoders that did not return from a call (CodecHost::HungMark, LocalState\codec-hung.txt): read as written,
/// a line of before 0.1.0.943 read as a name alone, and passed over or tried again as runs of one Megler and of the next
/// take them. What went wrong goes into `out`, a line each; the number of failures is returned, the checks added to *checks.
int mg_codec_windows_hung_check(char* out, size_t size, int* checks) {
    using megler::app::CodecHost;
    using megler::app::format;
    std::string said;
    int failed = 0;
    const auto check = [&](bool ok, const std::string& what) {
        (*checks)++;
        if (!ok) {
            failed++;
            said += "FAIL: " + what + "\n";
        }
    };
    const std::string b943 = "0.1.0.943", b944 = "0.1.0.944";
    CodecHost::HungMark old;
    // The phone's file of 0.1.0.942: names alone.
    check(CodecHost::parseHungMark("HEVCVideoExtension", &old) && old.name == "HEVCVideoExtension" && old.build.empty() && old.hangs == 1 && old.builds == 1 &&
              !old.worked,
          "a name alone is a hang under an earlier Megler, of a decoder that gave nothing");
    check(!CodecHost::parseHungMark("", &old), "an empty line is no mark");
    // A new Megler tries every decoder an earlier one marked once: the Elite x3's H.265 MFT, held by a hung graphics
    // processor under 0.1.0.942, was passed over by every run after.
    check(!CodecHost::hungPassedOver(old, b943), "a decoder marked by an earlier Megler is tried again");
    // A decoder that gives nothing and hangs again under the new one: passed over by that one's runs, and for good after.
    const CodecHost::HungMark never = CodecHost::hungAgain(&old, old.name, b943, false);
    check(never.build == b943 && never.hangs == 1 && never.builds == 2 && !never.worked, "a second Megler's hang of one that gives nothing counts two");
    check(CodecHost::hungPassedOver(never, b943) && CodecHost::hungPassedOver(never, b944), "one that hung under two Meglers giving nothing is passed over for good");
    // One that hangs first under this Megler, giving nothing: passed over by its later runs, tried by the next Megler.
    const CodecHost::HungMark fresh = CodecHost::hungAgain(nullptr, "X", b943, false);
    check(fresh.hangs == 1 && fresh.builds == 1 && CodecHost::hungPassedOver(fresh, b943) && !CodecHost::hungPassedOver(fresh, b944),
          "a first hang of one that gives nothing lasts as long as its Megler");
    // One that decodes and hangs now and then: tried again by the next run, passed over once it hung in three.
    CodecHost::HungMark worked = CodecHost::hungAgain(&old, "Microsoft H265 Video Decoder MFT", b943, true);
    check(worked.worked && worked.builds == 0 && worked.hangs == 1 && !CodecHost::hungPassedOver(worked, b943), "one that decoded is tried by the next run");
    worked = CodecHost::hungAgain(&worked, worked.name, b943, false);
    check(worked.worked && worked.hangs == 2 && !CodecHost::hungPassedOver(worked, b943), "and again after its second hang");
    worked = CodecHost::hungAgain(&worked, worked.name, b943, true);
    check(worked.hangs == 3 && CodecHost::hungPassedOver(worked, b943), "and passed over by this Megler's runs after its third");
    check(!CodecHost::hungPassedOver(worked, b944), "and tried again by the next Megler");
    // A line as written is read back as it was.
    for (const CodecHost::HungMark& m : {never, fresh, worked}) {
        CodecHost::HungMark back;
        const std::string line = CodecHost::hungMarkLine(m);
        check(CodecHost::parseHungMark(line, &back) && back.name == m.name && back.build == m.build && back.hangs == m.hangs && back.builds == m.builds &&
                  back.worked == m.worked,
              format("the line \"%s\" read back", line.c_str()));
    }
    if (!failed) said += "decoders that did not return from a call: passed over and tried again as their marks say\n";
    snprintf(out, size, "%s", said.c_str());
    return failed;
}

/// Which decoder Windows has for each kind, in a line.
void mg_codec_windows_summary(char* out, size_t size) { snprintf(out, size, "%s", megler::app::CodecHost::shared().summary().c_str()); }

} // extern "C"
