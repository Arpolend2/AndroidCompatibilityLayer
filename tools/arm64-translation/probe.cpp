#include "core_runtime.h"
#include "core_bridge.h"
#include "graphics_bridge.h"
#include "megler.h"
#include "guest_cpu.h"
#include "host/mg_host.h"
#include "megler_arm64_runtime.h"
#include "megler_arm64_egl.h"
#ifdef MEGLER_ARM64_TEST_NATIVE_MEDIA
#include "player/CodecHost.h"
#include "player/MediaHost.h"
#endif

#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>
#ifdef MEGLER_ARM64_TEST_NATIVE_GFX
#include "player/GfxHost.h"
// The probe's native graphics host does not have a native Android core.
extern "C" const char* megler_gles() { return ""; }
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <list>
#include <memory>
#include <thread>
#include <stdexcept>

#include <dynarmic/interface/A64/a64.h>

#if !defined(_M_X64) && !defined(__x86_64__)
#error This probe must run as Windows x64.
#endif

namespace {

using namespace Dynarmic::A64;
using namespace megler::arm64;

constexpr VAddr code = 0x1000;
constexpr VAddr data = 0x2000;
constexpr std::array<std::uint32_t, 6> program{
    0x8b000000, // add x0, x0, x0
    0xf9000020, // str x0, [x1]
    0xf9400022, // ldr x2, [x1]
    0x91000440, // add x0, x2, #1
    ret,
    svc(return_svc),
};
static_assert(return_address == code + (program.size() - 1) * sizeof(program[0]));

void require(bool condition, const char* failure) {
    if (!condition)
        throw std::runtime_error(failure);
}

void runFrameCopyCases() {
    constexpr std::array<std::uint8_t, 24> rgba{
         1,  2,  3, 0,  4,  5,  6, 1,  7,  8,  9, 2,
        11, 12, 13, 3, 14, 15, 16, 4, 17, 18, 19, 5
    };
    constexpr std::array<std::uint8_t, 24> expected{
        13, 12, 11, 255, 16, 15, 14, 255, 19, 18, 17, 255,
         3,  2,  1, 255,  6,  5,  4, 255,  9,  8,  7, 255
    };
    auto bgra = rgba;
    for (std::size_t pixel = 0; pixel < bgra.size(); pixel += 4)
        std::swap(bgra[pixel], bgra[pixel + 2]);

    std::array<std::uint8_t, 24> output{};
    mg_host_frame_bgra(output.data(), rgba.data(), 3, 2, false);
    require(output == expected, "The host did not flip and convert an odd-width RGBA frame");
    output.fill(0);
    mg_host_frame_bgra(output.data(), bgra.data(), 3, 2, true);
    require(output == expected, "The host did not flip an odd-width BGRA frame and set its alpha");
}

void runMemoryLookupCases() {
    GuestMemory memory;
    constexpr Address page = GuestMemory::page_size;
    constexpr Address buffer = 4 * page;
    require(memory.reserve(buffer, 2 * page), "Guest buffer reservation failed");
    require(memory.commit(buffer, page, PF_R | PF_W), "Guest buffer commit failed");
    require(memory.write<std::uint8_t>(buffer, 31), "Guest buffer write failed");

    memory.map(page, page, PF_R | PF_W);
    require(memory.read<std::uint8_t>(buffer) == 31, "Adding a segment changed a cached address");
    require(!memory.view(buffer + page - 1, 2), "Guest memory lookup bypassed an uncommitted page");
    require(memory.commit(buffer + page, page, PF_R | PF_W), "Second page commit failed");
    require(memory.writable(buffer + page - 1, 2), "Guest memory lookup lost a valid cross-page range");

    memory.sealReadOnly(buffer + page, 1);
    require(!memory.writable(buffer + page - 1, 2), "Guest memory lookup bypassed a read-only range");
    require(memory.protect(buffer, page, PF_R), "Guest buffer protection failed");
    require(!memory.write<std::uint8_t>(buffer, 42), "Guest memory lookup bypassed a permission change");
    require(memory.decommit(buffer + page, page), "Guest buffer decommit failed");
    require(!memory.view(buffer + page, 1), "Guest memory lookup returned a decommitted page");

    require(memory.unmap(buffer, 2 * page), "Guest buffer unmap failed");
    memory.map(buffer + 3 * page, page, PF_R | PF_W);
    require(!memory.view(buffer, 1), "Guest memory lookup returned an unmapped segment");

    std::array storage{std::byte{17}, std::byte{23}, std::byte{31}};
    const auto borrowed = memory.mapExternal(storage, PF_W);
    require(borrowed && memory.write(borrowed + 1, std::byte{42}), "Guest could not write to the mapped GLES buffer");
    require(storage == std::array{std::byte{17}, std::byte{42}, std::byte{31}}, "Guest changed untouched GLES buffer bytes");
    require(!memory.view(borrowed, 1) && !memory.writable(borrowed + 2, 2),
            "Guest could read or overrun a write-only GLES mapping");
    const auto child = memory.snapshotPrivate(memory.mappedBytes());
    require(child && !child->writable(borrowed, 1), "Fork exposed its parent's GLES mapping");
    memory.unmapExternal(borrowed);
    require(!memory.writable(borrowed, 1), "An unmapped GLES buffer remained accessible");
    const auto readback = memory.mapExternal(storage, PF_R);
    require(readback && memory.read<std::byte>(readback + 1) == std::byte{42} && !memory.writable(readback, 1),
            "The GLES readback mapping granted the wrong guest access");

    GuestImports imports;
    CoreBridge bridge(memory, imports, std::filesystem::temp_directory_path());
    constexpr Address text = buffer + 3 * page;
    const std::string expected(600, 'x');
    std::memcpy(memory.writable(text, expected.size() + 1), expected.c_str(), expected.size() + 1);
    require(bridge.readString(text) == expected, "A guest string spanning several read blocks changed");

    constexpr char short_text[] = "guest";
    const auto tight = text + 2 * page;
    memory.map(tight, sizeof(short_text), PF_R, std::as_bytes(std::span(short_text)));
    require(bridge.readString(tight) == short_text, "A guest string at the end of a short mapping was truncated");
    require(memory.write(text + page - 1, '\0'), "End-of-page test setup failed");
    require(memory.write(text + page - 2, 'z'), "End-of-page test setup failed");
    require(bridge.readString(text + page - 2) == "z", "A guest string must end before an unmapped page");
    require(memory.write(text + page - 1, 'z'), "Unterminated guest string test setup failed");
    bool rejected = false;
    try {
        bridge.readString(text + page - 2);
    } catch (const std::runtime_error& error) {
        rejected = std::string_view(error.what()) == "guest string outside readable memory";
    }
    require(rejected, "Guest string lookup crossed into inaccessible memory");

    constexpr Address reuse = text + 4 * page;
    memory.map(reuse, 8, PF_R | PF_W);
    require(memory.write(reuse, std::byte{42}) && memory.unmap(reuse, 8) &&
                !memory.view(reuse, 1) && !memory.protect(reuse, 0, PF_R),
            "Released guest mapping remained accessible");
    memory.map(reuse - 8, 16, PF_R);
    require(memory.read<std::byte>(reuse) == std::byte{0}, "A new mapping could not span a released guest address");
}

void runWriteWatchCase() {
    GuestMemory memory;
    constexpr Address page = GuestMemory::page_size, start = 4 * page;
    require(memory.reserve(start, 2 * page) && memory.commit(start, 2 * page, PF_R | PF_W) &&
            memory.watchWrites(start, 2 * page), "Could not allocate watched guest pages");
    require(memory.read<std::uint8_t>(start) == 0 &&
            memory.writtenPages(start, 2 * page, 2, false) == std::vector<std::uint32_t>{},
            "Reading guest memory marked a page dirty");
    require(memory.write<std::uint16_t>(start + page - 1, 17),
            "Could not write across watched guest pages");
    require(!memory.writtenPages(start, 2 * page, 1, true) &&
            memory.writtenPages(start, 2 * page, 2, false) == std::vector<std::uint32_t>{0, 1},
            "A short page list lost writes on either side of a page boundary");
    require(memory.writtenPages(start + page, page, 1, true) == std::vector<std::uint32_t>{0} &&
            memory.writtenPages(start, 2 * page, 2, false) == std::vector<std::uint32_t>{0},
            "Reset did not limit itself to the requested guest pages");

    const auto child = memory.snapshotPrivate(memory.mappedBytes());
    require(child && child->writtenPages(start, page, 1, true) == std::vector<std::uint32_t>{0} &&
            memory.writtenPages(start, page, 1, true) == std::vector<std::uint32_t>{0},
            "The child shared the parent's write watch");
    require(memory.protect(start, page, PF_R) && !memory.write<std::uint8_t>(start, 1) &&
            memory.writtenPages(start, page, 1, false) == std::vector<std::uint32_t>{},
            "A refused write changed a watched page");
    require(memory.unmap(start, 2 * page) && !memory.writtenPages(start, page, 1, false),
            "Unmapped pages remained in the write watch");
}

void runForkStateCase() {
    GuestMemory parent_memory;
    GuestImports imports;
    const auto fork_import = imports.resolve("megler_probe_fork");
    imports.mapThunks(parent_memory);
    constexpr std::array<std::uint32_t, 4> fork_code{
        0xaa1e03f3, // mov x19, x30
        0xd63f0040, // blr x2
        0xf9000020, // str x0, [x1]
        0xd65f0260, // ret x19
    };
    parent_memory.map(code, sizeof(fork_code), PF_R | PF_X, std::as_bytes(std::span(fork_code)));
    parent_memory.map(return_address, sizeof(program[0]), PF_R | PF_X, std::as_bytes(std::span(program).last<1>()));
    parent_memory.map(data, 2 * sizeof(Address), PF_R | PF_W);
    parent_memory.sealReadOnly(data + sizeof(Address), sizeof(Address));
    constexpr auto reserved = 0x10000;
    require(parent_memory.reserve(reserved, GuestMemory::page_size), "Fork test page reservation failed");
    require(parent_memory.write<Address>(data, 42), "Fork test data setup failed");

    Guest parent(parent_memory, &imports);
    std::unique_ptr<GuestMemory> child_memory;
    std::unique_ptr<Guest> child;
    constexpr Address child_pid = 4243;
    imports.bind("megler_probe_fork", [&](const auto&) {
        require(!parent_memory.snapshotPrivate(parent_memory.mappedBytes() - 1), "Fork snapshot exceeded its memory budget");
        child_memory = parent_memory.snapshotPrivate(parent_memory.mappedBytes());
        require(child_memory && child_memory->mappedBytes() == parent_memory.mappedBytes(), "Fork memory snapshot failed");
        child = std::make_unique<Guest>(*child_memory);
        child->prepareForkChild(parent);
        return child_pid;
    });

    parent.prepare(code, HostArguments{0, data, fork_import}, {}, stack_top);
    const auto parent_halt = parent.resume();
    if (!parent.normalReturn(parent_halt))
        throw std::runtime_error(parent.describeFailure(parent_halt));
    require(parent.result == child_pid && parent_memory.read<Address>(data) == child_pid, "Parent did not receive the child PID");
    require(child && child_memory->read<Address>(data) == 42, "Parent write leaked into child memory");
    require(!child_memory->writable(code, 1) && !child_memory->writable(data + sizeof(Address), 1) &&
            !child_memory->view(reserved, 1), "Child lost the inherited page protections");
    const auto child_halt = child->resume();
    if (!child->normalReturn(child_halt))
        throw std::runtime_error(child->describeFailure(child_halt));
    require(child->result == 0 && child_memory->read<Address>(data) == 0, "Child did not resume with fork return value zero");
    require(parent_memory.read<Address>(data) == child_pid, "Child write leaked into parent memory");
}

void runCpuCases() {
    runFrameCopyCases();
    runMemoryLookupCases();
    runWriteWatchCase();
    runForkStateCase();
    GuestMemory memory;
    memory.map(code, sizeof(program), PF_R | PF_X, std::as_bytes(std::span(program)));
    memory.map(data, 64, PF_R | PF_W);
    Guest guest(memory);

    const auto normal = guest.call(code, 20, data);
    require(guest.normalReturn(normal) && guest.result == 41 && memory.read<Address>(data) == 40,
            "ARM64 function, memory round trip or return SVC failed");

    require(!memory.write(code, ret), "A guest instruction page accepted a write");
    memory.write<Address>(data, 0);
    const auto bad_store = guest.call(code, 20, data + 60);
    require(bad_store == Dynarmic::HaltReason::MemoryAbort && guest.faulted && !guest.returned &&
            !guest.exception && guest.pc() == code + sizeof(program[0]) && memory.read<Address>(data) == 0,
            "ARM64 out-of-bounds store or precise PC failed");

    guest.call(data);
    require(guest.faulted && !guest.returned && guest.exception == Exception::NoExecuteFault,
            "ARM64 instruction fetch from data was not rejected");
    constexpr VAddr spin = 0x3000;
    constexpr std::array<std::uint32_t, 1> loop{0x14000000}; // b .
    memory.map(spin, sizeof(loop), PF_X, std::as_bytes(std::span(loop)));
    const auto first_slice = guest.call(spin);
    require(guest.timesliceEnded(first_slice) && guest.pc() == spin, "A running ARM64 loop did not yield its time slice");
    const auto next_slice = guest.resume();
    require(guest.timesliceEnded(next_slice) && guest.pc() == spin, "An ARM64 loop could not continue after yielding");
    constexpr VAddr exclusive_code = 0x4000;
    constexpr std::array<std::uint32_t, 4> exclusive{
        0x885f7c22, // ldxr w2, [x1]
        0x11000442, // add w2, w2, #1
        0x88007c22, // stxr w0, w2, [x1]
        ret,
    };
    memory.map(exclusive_code, sizeof(exclusive), PF_R | PF_X, std::as_bytes(std::span(exclusive)));
    memory.write<std::uint32_t>(data, 42);
    const auto store = guest.call(exclusive_code, 0, data);
    require(guest.normalReturn(store) && guest.result == 0 && memory.read<std::uint32_t>(data) == 43,
            "ARM64 exclusive load and store failed");
    constexpr VAddr timer_code = 0x5000;
    constexpr std::array<std::uint32_t, 6> timer{
        0xd53be040, ret, // mrs x0, CNTVCT_EL0
        0xd53be020, ret, // mrs x0, CNTPCT_EL0
        0xd53be000, ret, // mrs x0, CNTFRQ_EL0
    };
    memory.map(timer_code, sizeof(timer), PF_R | PF_X, std::as_bytes(std::span(timer)));
    auto halt = guest.call(timer_code);
    require(guest.normalReturn(halt) && guest.result > 0, "ARM64 virtual counter is not available");
    const auto virtual_counter = guest.result;
    halt = guest.call(timer_code + 8);
    require(guest.normalReturn(halt) && guest.result >= virtual_counter, "ARM64 counters must share a monotonic clock");
    halt = guest.call(timer_code + 16);
    require(guest.normalReturn(halt) && guest.result == 1000000000, "ARM64 counter frequency must match its units");
    std::puts("ARM64 calls, fork continuation, memory, exclusive access, timers and time slicing passed on Windows x64.");
}

void runElfCase(const char* path) {
    auto bytes = readElfFile(path);
    GuestImports imports;
    auto image = megler::arm64::loadElf(bytes, image_bias, [&](std::string_view name) -> std::optional<Address> {
        return name == "megler_probe_host_add" ? std::optional(imports.resolve(name)) : std::nullopt;
    });
    imports.bind("megler_probe_host_add", [](const auto& args) { return args[0] + args[1]; });
    imports.mapThunks(image.memory);
    image.memory.map(return_address, sizeof(program[0]), PF_R | PF_X, std::as_bytes(std::span(program).last<1>()));
    image.memory.map(stack_bottom, stack_top - stack_bottom, PF_R | PF_W);

    auto function = image.functions.find("megler_probe_guest");
    require(function != image.functions.end(), "ELF guest function was not found");
    require(image.initializers.size() == 1, "ELF initializer array was not relocated");

    Guest guest(image.memory, &imports);
    const auto init = guest.call(image.initializers.front());
    require(guest.normalReturn(init) && guest.host_calls == 0, "ELF constructor failed");

    const auto first = guest.call(function->second, 21);
    require(guest.normalReturn(first) && guest.result == 41 && guest.host_calls == 1,
            "ELF guest function or host import failed");

    const auto second = guest.call(function->second, 1);
    require(guest.normalReturn(second) && guest.result == 42 && guest.host_calls == 2,
            "ELF state did not survive a second call");

    bool unresolved_rejected = false;
    try {
        megler::arm64::loadElf(bytes, image_bias, [](std::string_view) { return std::nullopt; });
    } catch (const std::runtime_error& error) {
        unresolved_rejected = std::string_view(error.what()) == "Unresolved ARM64 import megler_probe_host_add";
    }
    require(unresolved_rejected, "ELF import without a registered host implementation was not rejected");

    const std::uint16_t wrong_machine = EM_X86_64;
    std::memcpy(bytes.data() + offsetof(Elf64_Ehdr, e_machine), &wrong_machine, sizeof(wrong_machine));
    bool foreign_elf_rejected = false;
    try {
        megler::arm64::loadElf(bytes, image_bias, [](std::string_view) { return Address{0}; });
    } catch (const std::runtime_error& error) {
        foreign_elf_rejected = std::string_view(error.what()) == "Expected a little-endian AArch64 shared object";
    }
    require(foreign_elf_rejected, "A non-AArch64 ELF was accepted");
    std::puts("Android ARM64 ELF initializer, relocated state and host calls passed on Windows x64.");
}


void runCoreCase(const char* path, bool initialize, const char* test_apk = nullptr) {
    CoreOptions options;
    options.core = path;
    options.initialize = initialize;
    options.data_directory = std::filesystem::current_path() / (test_apk ? "arm64-probe-apk-data" : "arm64-probe-init-data");
    if (test_apk)
        options.apk = test_apk;
    const auto result = runTranslated(options);
    std::printf("ARM64 Megler core version %s, %zu imports, read-only API calls passed on Windows x64.\n",
                result.version.c_str(), result.imports);
    if (initialize)
        std::printf("ARM64 megler_init passed on Windows x64 after %u calls to the host bridge.\n", result.init_calls);
    if (test_apk) {
        if (result.report.find("\"ok\":true") == std::string::npos ||
            result.report.find("\"package\":\"org.megler.test.arm64bridge\"") == std::string::npos ||
            result.report.find("\"abi\":\"arm64-v8a\"") == std::string::npos)
            throw std::runtime_error("Unexpected ARM64 APK report: " + result.report);
        std::puts("Translated Megler core reported an ARM64 APK through the Windows file bridge.");
    }
}

void runJavaCase(const char* core, const char* apk, const char* root, std::string_view marker, bool expect_frame, bool expect_keyboard, bool expect_text, bool expect_gamepad, bool expect_media) {
    CoreOptions options;
    options.core = core;
    options.apk = apk;
    options.android_root = root;
    options.data_directory = std::filesystem::current_path() / "arm64-probe-java-data";
    options.initialize = true;
    options.launch = true;
    options.timeout = std::chrono::seconds(expect_media ? 30 : 60);
#ifdef MEGLER_ARM64_TEST_NATIVE_MEDIA
    const auto codec = megler::app::CodecHost::shared().callbacks();
    const auto media = megler::app::MediaHost::shared().callbacks();
    if (expect_media) {
        options.codec = &codec;
        options.media = &media;
    }
#else
    require(!expect_media, "--java-media requires MEGLER_ARM64_TEST_NATIVE_MEDIA");
#endif
    bool reached_marker = marker.empty(), presented = false;
    bool saw_text_pixel = false;
    if (expect_frame || expect_text)
        options.present_pixels = [&](const std::uint8_t* pixels, int width, int height, int stride) {
            presented = true;
            if (expect_text && !saw_text_pixel) {
                for (int y = 0; y < height && !saw_text_pixel; ++y)
                    for (int x = 0; x < width && !saw_text_pixel; ++x) {
                        const auto* bgra = pixels + std::size_t(y) * stride + x * 4;
                        saw_text_pixel = bgra[0] > 200 && bgra[1] < 40 && bgra[2] > 200;
                    }
            }
        };
#ifdef MEGLER_ARM64_TEST_NATIVE_GFX
    megler_gfx_host host{};
    if (expect_text || expect_keyboard) {
        auto& renderer = megler::app::GfxHost::shared();
        renderer.setLog([](const char* line, void*) { std::puts(line); }, nullptr);
        renderer.setFontFolder((std::filesystem::path(root) / "fonts").c_str());
        host = renderer.callbacks();
        options.java_graphics = &host;
    }
#else
    require(!expect_text, "--java-text requires MEGLER_ARM64_TEST_NATIVE_GFX");
#endif
    unsigned gamepad_requests = 0;
    bool gamepad_sent = false;
    if (expect_gamepad) {
        options.gamepad_connected = true;
        options.gamepad_requested = [&] { ++gamepad_requests; };
        options.poll_event = [&](megler_arm64_event& event) {
            if (!gamepad_requests || gamepad_sent)
                return false;
            gamepad_sent = true;
            event.type = MEGLER_ARM64_GAMEPAD;
            event.args[0] = MEGLER_PAD_CONNECTED | MEGLER_PAD_A;
            return true;
        };
    }
    bool keyboard_shown = false, keyboard_hidden = false;
    unsigned events_sent = 0;
    if (expect_keyboard) {
        options.keyboard_show = [&](int, int, int) { keyboard_shown = true; };
        options.keyboard_hide = [&] { if (events_sent == 2) keyboard_hidden = true; };
        options.poll_event = [&](megler_arm64_event& event) {
            if (!keyboard_shown || events_sent == 2)
                return false;
            if (events_sent++ == 0) {
                event.type = MEGLER_ARM64_TEXT_COMMIT;
                event.text = "ol\xC3\xA1!";
            } else {
                event.type = MEGLER_ARM64_TEXT_KEY;
                event.args[0] = MEGLER_TEXT_BACKSPACE;
            }
            return true;
        };
    }
    options.log = [&](std::string_view line) {
        if (!marker.empty() && line.find(marker) != std::string_view::npos)
            reached_marker = true;
    };
    const auto result = runTranslated(options);
    require(result.exit_status == 0, "The translated Java app exited unsuccessfully");
    require(reached_marker, "The translated Java app exited without its JNI success marker");
    require(!expect_frame || presented, "The translated Java app exited without presenting a frame");
    require(!expect_text || saw_text_pixel, "The translated frame did not contain the test's magenta glyphs");
    require(!expect_keyboard || keyboard_hidden, "The translated Java app did not show and hide the keyboard after editing");
    require(!expect_gamepad || (gamepad_requests == 1 && gamepad_sent),
            "Expected exactly one gamepad mode request followed by an Android button event");
}

struct NativeTest {
    HMODULE egl = nullptr;
    HMODULE gles = nullptr;
    bool entered = false;
    bool frame_logged = false;
    bool es31_context = false;
    bool frame_matched = false;
    unsigned frames = 0;
    bool started = false, resized = false, received_input = false, focus_lost = false, destroyed = false;
    bool poll_timed_out = false, joined_workers = false;
    bool external_example = false, fork_passed = false;
    unsigned initial_frames = 0, resized_frames = 0;
    bool initial_sample_logged = false, resized_sample_logged = false;
    std::size_t controls_sent = 0;
    using Clock = std::chrono::steady_clock;
    using ReadPixels = void (*)(int, int, int, int, unsigned, unsigned, void*);
    static inline NativeTest* measuring = nullptr;
    ReadPixels native_read = nullptr;
    Clock::time_point controls_deadline{}, read_done{}, first_frame_since_poll{};
    Clock::duration max_frame_to_poll{};
    double last_gl_read_ms = 0, gl_read_ms = 0, after_read_ms = 0;
    unsigned measured_frames = 0;
    const std::thread::id launcher_thread = std::this_thread::get_id();
    std::atomic<unsigned> audible_blocks{0}, polarities{0};
    std::atomic<bool> invalid_audio{false};
    int audio_rate = 0;
    bool audio_started = false, audio_closed = false;

    ~NativeTest() {
        if (measuring == this) measuring = nullptr;
        if (egl) FreeLibrary(egl);
        if (gles) FreeLibrary(gles);
    }

    void loadGraphics(const std::filesystem::path& directory) {
        constexpr DWORD flags = LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS;
        const auto absolute = std::filesystem::absolute(directory);
        gles = LoadLibraryExW((absolute / "libGLESv2.dll").c_str(), nullptr, flags);
        require(gles != nullptr, "Could not load ANGLE libGLESv2.dll for graphics test");
        egl = LoadLibraryExW((absolute / "libEGL.dll").c_str(), nullptr, flags);
        require(egl != nullptr, "Could not load ANGLE libEGL.dll for graphics test");
    }

    static void log(void* user, const char* line) {
        auto& test = *static_cast<NativeTest*>(user);
        const std::string_view message(line);
        if (message == "I/MeglerArm64Probe: ARM64 fork, inherited descriptor and wait passed")
            test.fork_passed = true;
        if (message.starts_with("E/MeglerArm64Probe: ARM64 fork stage"))
            std::fprintf(stderr, "%s\n", line);
        if (message == "I/MeglerArm64Probe: ARM64 NativeActivity entered" ||
            message == "I/MeglerArm64Probe: ARM64 android_main started")
            test.entered = true;
        if (message == "I/MeglerArm64Probe: ARM64 EGL frame drawn")
            test.frame_logged = true;
        if (message == "I/MeglerArm64Probe: ARM64 ES 3.1 context active")
            test.es31_context = true;
        if (message == "I/MeglerArm64Probe: ARM64 android_main joined 20 workers")
            test.joined_workers = true;
        if (message == "I/MeglerArm64Probe: ARM64 android_main poll timed out")
            test.poll_timed_out = true;
        if (message == "I/MeglerArm64Probe: ARM64 window resized")
            test.resized = true;
        if (message == "I/MeglerArm64Probe: ARM64 pause, touch coordinates and Back received" ||
            message == "I/MeglerArm64Probe: ARM64 android_main received touch")
            test.received_input = true;
        if (message == "I/MeglerArm64Probe: ARM64 AAudio stream started")
            test.audio_started = true;
        if (message == "I/MeglerArm64Probe: ARM64 AAudio stream closed")
            test.audio_closed = true;
        if (message == "I/MeglerArm64Probe: ARM64 focus lost")
            test.focus_lost = true;
        if (message == "I/MeglerArm64Probe: ARM64 destroyed" ||
            message == "I/MeglerArm64Probe: ARM64 android_main destroyed")
            test.destroyed = true;
        std::puts(line);
    }

    static int poll(void* user, megler_arm64_event* event) {
        static constexpr std::array<megler_arm64_event, 5> commands{{
            {MEGLER_ARM64_SURFACE, {400, 280, 180, 0}, 0, 0},
            {MEGLER_ARM64_TOUCH, {0, 3}, 31.25f, 54.5f},
            {MEGLER_ARM64_KEY, {4, 1}, 0, 0},
            {MEGLER_ARM64_FOCUS, {0}, 0, 0},
            {MEGLER_ARM64_PAUSE, {1}, 0, 0},
        }};
        auto& test = *static_cast<NativeTest*>(user);
        if (test.controls_sent < commands.size()) {
            *event = commands[test.controls_sent++];
            return 1;
        }
        const bool seen = test.resized && test.received_input && test.focus_lost;
        if (test.controls_sent == commands.size() && (seen || std::chrono::steady_clock::now() >= test.controls_deadline)) {
            *event = {MEGLER_ARM64_STOP, {}, 0, 0};
            ++test.controls_sent;
            return 1;
        }
        return 0;
    }

    static int pollGlue(void* user, megler_arm64_event* event) {
        auto& test = *static_cast<NativeTest*>(user);
        if (test.controls_sent == 0 && test.frame_logged && test.frame_matched && test.poll_timed_out) {
            *event = {MEGLER_ARM64_TOUCH, {0, 3}, 31.25f, 54.5f};
        } else if (test.controls_sent == 1 && test.received_input) {
            *event = {MEGLER_ARM64_STOP, {}, 0, 0};
        } else {
            return 0;
        }
        ++test.controls_sent;
        return 1;
    }

    static int pollExample(void* user, megler_arm64_event* event) {
        auto& test = *static_cast<NativeTest*>(user);
        if (test.first_frame_since_poll != Clock::time_point{}) {
            test.max_frame_to_poll = std::max(test.max_frame_to_poll, Clock::now() - test.first_frame_since_poll);
            test.first_frame_since_poll = {};
        }
        // The sample only animates after gaining focus. Exercise the window
        // recreation between focus loss and regain, like switching app views.
        if (test.controls_sent == 0 && test.initial_frames >= 2) {
            *event = {MEGLER_ARM64_FOCUS, {0}, 0, 0};
        } else if (test.controls_sent == 1) {
            *event = {MEGLER_ARM64_SURFACE, {400, 280, 180, 0}, 0, 0};
        } else if (test.controls_sent == 2 && test.resized_frames > 0) {
            *event = {MEGLER_ARM64_FOCUS, {1}, 0, 0};
        } else if (test.controls_sent == 3 && test.resized_frames >= 2) {
            *event = {MEGLER_ARM64_STOP, {}, 0, 0};
        } else {
            return 0;
        }
        ++test.controls_sent;
        return 1;
    }

    static int openAudio(void* user, int32_t rate) {
        auto& test = *static_cast<NativeTest*>(user);
        test.audio_rate = rate;
        return rate == 44100;
    }

    static void writeAudio(void* user, const int16_t* samples, int32_t frames) {
        auto& test = *static_cast<NativeTest*>(user);
        if (frames != 441 || std::this_thread::get_id() == test.launcher_thread) {
            test.invalid_audio.store(true);
            return;
        }
        unsigned signs = 0;
        for (int frame = 0; frame < frames; ++frame) {
            const int left = samples[2 * frame], right = samples[2 * frame + 1];
            if (!left && !right)
                continue;
            const int sign = left > 0 ? 1 : -1;
            if (std::abs(left - 11999 * sign) > 2 || std::abs(right + 5999 * sign) > 2) {
                test.invalid_audio.store(true);
                return;
            }
            signs |= left > 0 ? 1 : 2;
        }
        if (signs) {
            test.polarities.fetch_or(signs);
            test.audible_blocks.fetch_add(1);
        }
    }

    static int pollAudio(void* user, megler_arm64_event* event) {
        auto& test = *static_cast<NativeTest*>(user);
        if (test.controls_sent || (test.audible_blocks.load() < 2 && !test.invalid_audio.load()))
            return 0;
        *event = {MEGLER_ARM64_STOP, {}, 0, 0};
        ++test.controls_sent;
        return 1;
    }

    static void timedRead(int x, int y, int width, int height, unsigned format, unsigned type, void* pixels) {
        auto& test = *measuring;
        const auto begin = Clock::now();
        test.native_read(x, y, width, height, format, type, pixels);
        test.read_done = Clock::now();
        test.last_gl_read_ms = std::chrono::duration<double, std::milli>(test.read_done - begin).count();
    }

    static void* symbol(void* user, const char* library, const char* name) {
        auto& test = *static_cast<NativeTest*>(user);
        const std::string_view dll(library);
        HMODULE module = nullptr;
        if (dll == "libEGL.dll")
            module = test.egl;
        else if (dll == "libGLESv2.dll")
            module = test.gles;
        const auto address = module ? GetProcAddress(module, name) : nullptr;
        if (address && test.external_example && dll == "libGLESv2.dll" && std::string_view(name) == "glReadPixels") {
            test.native_read = reinterpret_cast<ReadPixels>(address);
            measuring = &test;
            return reinterpret_cast<void*>(timedRead);
        }
        return reinterpret_cast<void*>(address);
    }

    static void present(void* user, const uint8_t* pixels, int32_t width, int32_t height, int32_t stride) {
        auto& test = *static_cast<NativeTest*>(user);
        ++test.frames;
        if (test.external_example && test.first_frame_since_poll == Clock::time_point{})
            test.first_frame_since_poll = Clock::now();
        if (test.read_done != Clock::time_point{}) {
            test.gl_read_ms += test.last_gl_read_ms;
            test.after_read_ms += std::chrono::duration<double, std::milli>(Clock::now() - test.read_done).count();
            ++test.measured_frames;
            test.read_done = {};
        }
        const bool initial = width == 320 && height == 240;
        const bool after_resize = test.external_example && width == 400 && height == 280;
        if (!pixels || !(initial || after_resize) || stride < width * 4)
            return;
        const auto check = [&](int x, int y, std::array<int, 4> expected, int tolerance, bool print) {
            const auto* pixel = pixels + static_cast<std::size_t>(y) * stride + x * 4;
            if (print)
                std::printf("%dx%d BGRA at x=%d, y=%d: %u %u %u %u\n", width, height, x, y,
                            unsigned(pixel[0]), unsigned(pixel[1]), unsigned(pixel[2]), unsigned(pixel[3]));
            for (std::size_t channel = 0; channel < expected.size(); ++channel) {
                if (std::abs(int(pixel[channel]) - expected[channel]) > tolerance)
                    return false;
            }
            return true;
        };
        if (test.external_example) {
            auto& count = after_resize ? test.resized_frames : test.initial_frames;
            auto& logged = after_resize ? test.resized_sample_logged : test.initial_sample_logged;
            const bool print = !logged;
            logged = true;
            const bool background = check(width / 8, height / 8, {111, 66, 66, 255}, 2, print);
            const bool triangle = check(width / 2, height / 2, {65, 63, 126, 255}, 3, print);
            if (background && triangle)
                ++count;
            return;
        }
        const bool top = check(width / 2, height / 4, {128, 64, 191, 255}, 1, true);
        const bool bottom = check(width / 2, 3 * height / 4, {191, 128, 64, 255}, 1, true);
        const bool left = check(width / 4, height / 2, {96, 223, 32, 255}, 1, true);
        const bool right = check(3 * width / 4, height / 2, {48, 64, 112, 255}, 1, true);
        test.frame_matched = test.frame_matched || (top && bottom && left && right);
    }
};

#ifdef MEGLER_ARM64_TEST_NATIVE_GFX
class SharedGraphicsProbe {
public:
    SharedGraphicsProbe(megler::app::GfxHost& renderer, megler_gfx_host& host, bool check_pixel, bool require_shared)
        : renderer(renderer), capture_frame(host.gl_frame), check_pixel(check_pixel), require_shared(require_shared) {
        active = this;
        host.gl_frame = acceptFrame;
        renderer.setWindow({this, target, show});
    }

    ~SharedGraphicsProbe() {
        renderer.setWindow({});
        active = nullptr;
    }

    unsigned layers = 0;
    unsigned windows = 0;
    bool pixelMatched() const { return !check_pixel || magenta; }

private:
    megler::app::GfxHost& renderer;
    decltype(megler_gfx_host::gl_frame) capture_frame;
    const bool check_pixel;
    const bool require_shared;
    bool magenta = false;
    unsigned samples = 0;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> texture, sample;
    int width = 0, height = 0;
    static inline SharedGraphicsProbe* active = nullptr;

    static bool MEGLER_CB acceptFrame(void* user, int layer, void* handle, int width, int height) {
        const bool taken = active->capture_frame(user, layer, handle, width, height);
        if (taken) ++active->layers;
        return taken;
    }

    static ID3D11Texture2D* target(void* user, int width, int height) {
        auto& probe = *static_cast<SharedGraphicsProbe*>(user);
        if (!probe.texture || probe.width != width || probe.height != height) {
            auto* device = probe.renderer.device();
            if (!device) return nullptr;
            D3D11_TEXTURE2D_DESC desc{};
            desc.Width = static_cast<UINT>(width);
            desc.Height = static_cast<UINT>(height);
            desc.MipLevels = 1;
            desc.ArraySize = 1;
            desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
            desc.SampleDesc.Count = 1;
            desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
            if (FAILED(device->CreateTexture2D(&desc, nullptr, probe.texture.ReleaseAndGetAddressOf())))
                return nullptr;
            probe.width = width;
            probe.height = height;
        }
        probe.texture->AddRef();
        return probe.texture.Get();
    }

    static void show(void* user, ID3D11Texture2D* texture) {
        auto& probe = *static_cast<SharedGraphicsProbe*>(user);
        if (texture != probe.texture.Get()) return;
        ++probe.windows;
        if (!probe.check_pixel || probe.magenta || (probe.require_shared && !probe.layers) || probe.samples++ >= 12) return;
        auto* device = probe.renderer.device();
        if (!probe.sample) {
            D3D11_TEXTURE2D_DESC desc{};
            texture->GetDesc(&desc);
            desc.Width = desc.Height = 1;
            desc.BindFlags = 0;
            desc.Usage = D3D11_USAGE_STAGING;
            desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            if (FAILED(device->CreateTexture2D(&desc, nullptr, probe.sample.GetAddressOf()))) return;
        }
        Microsoft::WRL::ComPtr<ID3D11DeviceContext> context;
        device->GetImmediateContext(context.GetAddressOf());
        const auto x = static_cast<UINT>(probe.width / 2), y = static_cast<UINT>(probe.height / 2);
        const D3D11_BOX center{x, y, 0, x + 1, y + 1, 1};
        probe.renderer.lockDevice();
        context->CopySubresourceRegion(probe.sample.Get(), 0, 0, 0, 0, texture, 0, &center);
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (SUCCEEDED(context->Map(probe.sample.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
            const auto* bgra = static_cast<const std::uint8_t*>(mapped.pData);
            probe.magenta = bgra[0] >= 240 && bgra[1] <= 15 && bgra[2] >= 240;
            context->Unmap(probe.sample.Get(), 0);
        }
        probe.renderer.unlockDevice();
    }
};

void runAndroidApp(const char* core, const char* apk, const char* root, const char* angle, std::string_view marker, bool shared, bool mesa_readback) {
    NativeTest graphics;
    graphics.loadGraphics(angle);
    auto& renderer = megler::app::GfxHost::shared();
    renderer.setLog([](const char* line, void*) { std::puts(line); }, nullptr);
    renderer.setFontFolder((std::filesystem::path(root) / "fonts").c_str());
    auto host = renderer.callbacks();
    std::optional<SharedGraphicsProbe> shared_probe;
    if (shared || mesa_readback)
        shared_probe.emplace(renderer, host, marker == "ARM64_SHARED_SURFACE_DRAWN", shared);

    CoreOptions options;
    options.core = core;
    options.apk = apk;
    options.android_root = root;
    options.data_directory = std::filesystem::current_path() / "arm64-probe-app-data" / std::filesystem::path(apk).stem();
    options.initialize = true;
    options.launch = true;
    options.width = 960;
    options.height = 540;
    // Cold Java startup can take 17 s before the first Mesa pixel frame.
    options.timeout = std::chrono::seconds(mesa_readback ? 30 : 240);
    options.java_graphics = &host;
    options.graphics_symbol = [&](const char* library, const char* name) {
        return NativeTest::symbol(&graphics, library, name);
    };

    using Clock = std::chrono::steady_clock;
    Clock::time_point ready_at{};
    unsigned frames = 0, ready_frames = 0;
    bool reached_marker = marker.empty(), stopped = false, readback_pixel_matched = false;
    options.log = [&](std::string_view line) {
        if (!reached_marker && line.find(marker) != std::string_view::npos)
            reached_marker = true;
    };
    options.present_pixels = [&](const std::uint8_t* pixels, int width, int height, int stride) {
        if (!pixels || width < 1 || height < 1 || stride < width * 4)
            return;
        if (mesa_readback && reached_marker) {
            const auto* center = pixels + static_cast<std::size_t>(height / 2) * stride + (width / 2) * 4;
            readback_pixel_matched |= center[0] >= 240 && center[1] <= 15 && center[2] >= 240;
        }
        if (++frames == 1)
            std::printf("First translated frame: %dx%d\n", width, height);
        if (reached_marker && ++ready_frames == 1)
            std::printf("First translated frame after the log marker: %dx%d\n", width, height);
    };
    options.poll_event = [&](megler_arm64_event& event) {
        const unsigned minimum_frames = marker.empty() ? 1 : 3;
        const bool composed = shared_probe && (!shared || shared_probe->layers >= 3) &&
                              shared_probe->windows >= 3 && shared_probe->pixelMatched();
        const bool ready = reached_marker && (mesa_readback ? composed || readback_pixel_matched :
                                              shared ? composed : ready_frames >= minimum_frames);
        if (stopped || !ready)
            return false;
        const auto now = Clock::now();
        if (ready_at == Clock::time_point{})
            ready_at = now;
        if (!shared_probe && now - ready_at < std::chrono::seconds(15))
            return false;
        event.type = MEGLER_ARM64_STOP;
        stopped = true;
        return true;
    };

    const auto result = runTranslated(options);
    require(result.exit_status == 0, "The translated app exited unsuccessfully");
    require(reached_marker, "The app exited before its expected log marker");
    if (shared_probe) {
        std::printf("The translated app composed %u GPU frames, accepted %u shared GL textures and delivered %u pixel frames.\n",
                    shared_probe->windows, shared_probe->layers, frames);
        require(stopped, "The translated app did not compose the expected GL frames");
        if (mesa_readback)
            require(shared_probe->layers == 0, "The Mesa readback test unexpectedly used shared textures");
        else
            require(frames == 0, "The translated app fell back to presenting pixels");
        if (marker == "ARM64_SHARED_SURFACE_DRAWN")
            std::puts(readback_pixel_matched ? "The Mesa pixel frame contains the fixture's magenta pixel." :
                                             "The composed texture contains the fixture's magenta pixel.");
    } else {
        require(stopped, "The app did not keep rendering after its expected log marker");
        std::printf("The translated app presented %u frames (%u after its log marker) and stopped cleanly.\n", frames, ready_frames);
    }
}
#endif

class NativeTargetProbe {
public:
    NativeTargetProbe(NativeTest& test, bool refuse) : test(test), refuse(refuse) {}

    megler_window_host callbacks() {
        megler_window_host host{};
        host.user = this;
        host.attach_device = attach;
        host.acquire_target = acquire;
        host.present = present;
        host.release_target = release;
        return host;
    }

    unsigned direct_frames = 0, target_requests = 0, releases = 0;

private:
    NativeTest& test;
    const bool refuse;
    Microsoft::WRL::ComPtr<ID3D11Device> device;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> target;

    static bool MEGLER_CB attach(void* user, void* device) {
        auto& probe = *static_cast<NativeTargetProbe*>(user);
        probe.device = static_cast<ID3D11Device*>(device);
        return static_cast<bool>(probe.device);
    }

    static void* MEGLER_CB acquire(void* user, int width, int height) {
        auto& probe = *static_cast<NativeTargetProbe*>(user);
        ++probe.target_requests;
        if (probe.refuse) return nullptr;
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = static_cast<UINT>(width);
        desc.Height = static_cast<UINT>(height);
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        if (FAILED(probe.device->CreateTexture2D(&desc, nullptr, probe.target.ReleaseAndGetAddressOf())))
            return nullptr;
        return probe.target.Get();
    }

    static void MEGLER_CB present(void* user) {
        auto& probe = *static_cast<NativeTargetProbe*>(user);
        if (!probe.target) return;
        ++probe.direct_frames;
        // Test-only readback of the GPU target after the translated app presents it.
        D3D11_TEXTURE2D_DESC desc{};
        probe.target->GetDesc(&desc);
        desc.Usage = D3D11_USAGE_STAGING;
        desc.BindFlags = 0;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        Microsoft::WRL::ComPtr<ID3D11Texture2D> sample;
        if (FAILED(probe.device->CreateTexture2D(&desc, nullptr, sample.GetAddressOf()))) return;
        Microsoft::WRL::ComPtr<ID3D11DeviceContext> context;
        probe.device->GetImmediateContext(context.GetAddressOf());
        context->CopyResource(sample.Get(), probe.target.Get());
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (FAILED(context->Map(sample.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return;
        const auto* data = static_cast<const std::uint8_t*>(mapped.pData);
        const auto stride = desc.Width * 4;
        std::vector<std::uint8_t> top_down(stride * desc.Height);
        for (UINT y = 0; y < desc.Height; ++y)
            std::memcpy(top_down.data() + y * stride, data + (desc.Height - 1 - y) * mapped.RowPitch, stride);
        context->Unmap(sample.Get(), 0);
        const auto pixel_frames = probe.test.frames;
        NativeTest::present(&probe.test, top_down.data(), desc.Width, desc.Height, stride);
        probe.test.frames = pixel_frames;
    }

    static void MEGLER_CB release(void* user) {
        auto& probe = *static_cast<NativeTargetProbe*>(user);
        probe.target.Reset();
        ++probe.releases;
    }
};

enum class NativeCase { launch, controls, graphics, mesa, direct, rejected_target, glue, example, audio, fork };

void runNativeCase(const std::filesystem::path& core, const std::filesystem::path& apk, NativeCase mode,
                   const std::filesystem::path& angle_directory = {}, const std::filesystem::path& android_root = {}) {
    const bool glue = mode == NativeCase::glue;
    const bool controls = mode == NativeCase::controls;
    const bool example = mode == NativeCase::example;
    const bool audio = mode == NativeCase::audio;
    const bool fork = mode == NativeCase::fork;
    const bool direct = mode == NativeCase::direct;
    const bool rejected_target = mode == NativeCase::rejected_target;
    const bool mesa = mode == NativeCase::mesa;
    const bool graphics = example || glue || direct || rejected_target || mesa || mode == NativeCase::graphics;
    const auto data = std::filesystem::current_path() /
                      (direct ? "arm64-probe-direct-data" : rejected_target ? "arm64-probe-rejected-target-data" :
                       mesa ? "arm64-probe-mesa-data" : example ? "arm64-probe-example-data" : glue ? "arm64-probe-glue-data" : graphics ? "arm64-probe-graphics-data" :
                       controls ? "arm64-probe-controls-data" : audio ? "arm64-probe-audio-data" :
                       fork ? "arm64-probe-fork-data" : "arm64-probe-native-data");
    NativeTest test;
    test.external_example = example;
    if (graphics)
        test.loadGraphics(angle_directory);
    if (mesa) {
        const auto resolve = [&](const char* name) { return GetProcAddress(test.egl, name); };
        const auto failed = initializeMesaEgl([&](const char* name) -> FARPROC {
            if (std::string_view(name) == "eglInitialize")
                return reinterpret_cast<FARPROC>(+[](void*, int*, int*) -> unsigned { return 0; });
            return resolve(name);
        });
        require(!failed && std::string_view(failed.failure) == "eglInitialize failed",
                "A failed Mesa EGL initialization was accepted");
        const auto ready = initializeMesaEgl(resolve);
        require(static_cast<bool>(ready), ready.failure);
    }

    NativeTargetProbe target(test, rejected_target);
    const auto native_window = target.callbacks();
    megler_arm64_launch options{};
    if (direct || rejected_target)
        options.native_window = &native_window;
    options.size = sizeof(options);
    options.abi = MEGLER_ARM64_LAUNCH_ABI;
    options.core_path = core.c_str();
    options.apk_path = apk.c_str();
    options.android_root = android_root.empty() ? nullptr : android_root.c_str();
    options.data_directory = data.c_str();
    options.width = 320;
    options.height = 240;
    options.density_dpi = 160;
    options.timeout_ms = controls ? 0 : example ? 30000 : graphics ? 15000 : 5000;
    options.user = &test;
    options.log = NativeTest::log;
    if (controls) {
        options.poll_event = NativeTest::poll;
        options.started = [](void* user) {
            auto& test = *static_cast<NativeTest*>(user);
            test.started = true;
            test.controls_deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
        };
    }
    if (glue)
        options.poll_event = NativeTest::pollGlue;
    if (example)
        options.poll_event = NativeTest::pollExample;
    if (audio) {
        options.audio_open = NativeTest::openAudio;
        options.audio_write = NativeTest::writeAudio;
        options.poll_event = NativeTest::pollAudio;
    }
    if (graphics) {
        options.graphics_symbol = NativeTest::symbol;
        options.present_pixels = NativeTest::present;
    }

    int32_t status = -1;
    char error[512]{};
    if (!MEGLER_ARM64_EXECUTE(&options, &status, error, sizeof(error))) {
        if (example)
            std::fprintf(stderr, "Native example matched %u initial frames and %u resized frames after %zu player events\n",
                         test.initial_frames, test.resized_frames, test.controls_sent);
        throw std::runtime_error(error);
    }
    require(status == 0, "The APK's ARM64 NativeActivity did not exit successfully");
    if (fork) require(test.fork_passed, "The ARM64 APK did not pass the process lifecycle checks");
    if (example) {
        require(test.initial_frames >= 2 && test.resized_frames >= 2,
                "The external ARM64 sample did not draw the expected triangle before and after resizing");
        require(test.controls_sent == 4 && test.max_frame_to_poll > NativeTest::Clock::duration::zero(),
                "The native example did not exercise the player event queue while rendering");
        std::printf("Longest wait from a frame to the next event poll: %.1f ms.\n",
                    std::chrono::duration<double, std::milli>(test.max_frame_to_poll).count());
        require(test.max_frame_to_poll <= std::chrono::milliseconds(100),
                "The native example's renderer delayed player input by more than 100 ms");
        std::printf("The external ARM64 sample drew %u frames at 320x240 and %u at 400x280 before stopping.\n",
                    test.initial_frames, test.resized_frames);
        require(test.measured_frames == test.frames, "The probe did not time every external sample frame");
        std::printf("Readback mean for %u frames: glReadPixels %.3f ms, after glReadPixels %.3f ms.\n",
                    test.measured_frames, test.gl_read_ms / test.measured_frames,
                    test.after_read_ms / test.measured_frames);
    } else if (direct) {
        require(test.frame_logged && test.frame_matched && target.direct_frames == 1 && test.frames == 0 &&
                target.target_requests > 0 && target.releases == 1,
                "The NativeActivity did not present the expected ANGLE texture directly");
        std::puts("NativeActivity presented the expected D3D11 texture without a pixel callback.");
    } else if (graphics) {
        if (rejected_target)
            require(target.target_requests > 0 && target.direct_frames == 0, "The NativeActivity did not exercise target rejection");
        require(test.frame_logged && test.frames == 1 && test.frame_matched,
                "The ARM64 APK did not present the expected pixels");
        if (mesa)
            require(test.es31_context, "The Mesa NativeActivity did not create the requested OpenGL ES 3.1 context");
        std::printf("The APK's ARM64 NativeActivity presented the expected %s frame.\n", mesa ? "Mesa" : "ANGLE");
        if (glue) {
            require(test.entered && test.joined_workers && test.poll_timed_out && test.received_input && test.destroyed,
                    "The NDK's android_main did not join its workers, complete the timed poll, receive touch, and shut down");
            std::puts("The NDK's android_main completed a timed ALooper poll, received touch and shut down on stop.");
        }
    } else if (audio) {
        require(test.audio_rate == 44100 && test.audio_started && test.audio_closed && !test.invalid_audio.load() &&
                test.audible_blocks.load() >= 2 && test.polarities.load() == 3,
                "The ARM64 AAudio stream did not produce the expected stereo PCM and close");
        std::printf("The ARM64 AAudio callback delivered %u checked stereo PCM16 blocks at %d Hz and closed.\n",
                    test.audible_blocks.load(), test.audio_rate);
    } else if (controls) {
        require(test.entered && test.started && test.resized && test.received_input && test.focus_lost && test.destroyed,
                "The ARM64 APK did not receive all player events and exit cleanly");
        std::puts("The ARM64 NativeActivity received resize, touch, Back, focus, pause and stop.");
    } else {
        require(test.entered, "The APK's ARM64 NativeActivity did not execute");
        std::puts("The APK's ARM64 NativeActivity ran and exited with status 0 through the runtime DLL.");
    }
}

// Uses the same Mesa EGL and GLES thunks the translated guest calls.
void runComputeCase(const std::filesystem::path& directory) {
    NativeTest test;
    test.loadGraphics(directory);
    GuestImports imports;
    GuestMemory memory;
    CoreBridge core(memory, imports, std::filesystem::temp_directory_path());
    const GraphicsBridge::Resolver resolve = [&](const char* library, const char* name) {
        return NativeTest::symbol(&test, library, name);
    };
    GraphicsBridge graphics(memory, imports, core, resolve, true);
    const auto call = [&](const char* name, const HostArguments& arguments = {},
                          const HostVectorArguments& vectors = {}, Address stack = 0) {
        return imports.invoke(imports.resolve(name), arguments, stack, [&] { return vectors; }).bits;
    };

    constexpr Address data = 0x300000, output = data + 0x400, text = data + 0x800;
    memory.map(data, 4096, PF_R | PF_W);
    const auto write = [&](Address at, const auto& value) {
        auto* destination = memory.writable(at, sizeof(value));
        require(destination != nullptr, "Compute fixture guest range is not writable");
        std::memcpy(destination, &value, sizeof(value));
    };
    write(data, std::array<int, 15>{0x3040, 0x40, 0x3033, 1, 0x3024, 8, 0x3023, 8, 0x3022, 8,
                                     0x3021, 8, 0x3031, 0, 0x3038});
    const auto display = call("eglGetDisplay");
    require(display && call("eglInitialize", {display}) && call("eglBindAPI", {0x30a0}),
            "Could not initialize Mesa EGL for OpenGL ES");
    constexpr Address configs = data + 0xa00;
    require(call("eglChooseConfig", {display, data, configs, 128, output}), "No Mesa OpenGL ES 3 configurations");
    const auto count = memory.read<int>(output).value();
    Address config = 0;
    // The multisample resolve below requires an exact RGBA8 destination.
    for (int i = 0; i < count && !config; ++i) {
        const auto candidate = memory.read<Address>(configs + i * sizeof(Address)).value();
        bool rgba8 = true;
        for (const Address channel : {0x3021, 0x3022, 0x3023, 0x3024}) {
            require(call("eglGetConfigAttrib", {display, candidate, channel, output}), "Could not query Mesa RGBA sizes");
            rgba8 &= memory.read<int>(output) == 8;
        }
        if (rgba8)
            config = candidate;
    }
    require(config, "No Mesa RGBA8 OpenGL ES 3 configuration");
    write(data, std::array<int, 5>{0x3098, 3, 0x30fb, 1, 0x3038}); // EGL context version 3.1
    const auto context = call("eglCreateContext", {display, config, 0, data});
    require(context != 0, "Mesa ES 3.1 context failed");
    const auto shared_context = call("eglCreateContext", {display, config, context, data});
    const auto unrelated_context = call("eglCreateContext", {display, config, 0, data});
    require(shared_context && unrelated_context, "Mesa secondary ES 3.1 contexts failed");
    write(data, std::array<int, 5>{0x3057, 8, 0x3056, 6, 0x3038});
    const auto first = call("eglCreatePbufferSurface", {display, config, data});
    const auto second = call("eglCreatePbufferSurface", {display, config, data});
    require(first && second && first != second, "Mesa did not create two offscreen surfaces");
    require(call("eglMakeCurrent", {display, first, first, context}) &&
            call("eglGetCurrentSurface", {0x3059}) == first, "Mesa could not bind the first offscreen surface");
    const auto extensions = core.readString(call("glGetString", {0x1f03}), 65536);
    bool checked_reset = false;
    for (const auto* suffix : {"KHR", "EXT"}) {
        if (extensions.find(std::string("GL_") + suffix + "_robustness") == std::string::npos)
            continue;
        require(call((std::string("glGetGraphicsResetStatus") + suffix).c_str()) == 0,
                "Mesa reported a reset on a fresh context");
        checked_reset = true;
    }
    if (checked_reset) std::puts("Mesa reset status checked through the ARM64 bridge.");
    call("glGetIntegerv", {0x0ba2, output}); // GL_VIEWPORT
    require(memory.read<std::array<int, 4>>(output) == std::array<int, 4>{0, 0, 8, 6},
            "Mesa offscreen viewport did not match the pbuffer");
    call("glGetIntegerv", {0x8ca6, output});
    require(memory.read<int>(output) == 0, "Mesa exposed the backing framebuffer name to the guest");
    const auto clear = [&](float red, float blue) {
        call("glClearColor", {}, {std::bit_cast<unsigned>(red), 0, std::bit_cast<unsigned>(blue),
                                 std::bit_cast<unsigned>(1.0f)});
        call("glClear", {0x4000});
    };
    const auto pixel = [&](std::array<unsigned char, 4> expected) {
        call("glReadBuffer", {0x0405}); // GL_BACK
        call("glReadPixels", {0, 0, 1, 1, 0x1908, 0x1401, output});
        require(memory.read<std::array<unsigned char, 4>>(output) == expected, "Mesa offscreen readback had incorrect pixels");
    };
    clear(1.0f, 0.0f);
    require(call("eglSwapBuffers", {display, first}), "Mesa offscreen frame could not be swapped");
    require(call("eglMakeCurrent", {display, second, first, context}), "Mesa could not separate draw and read surfaces");
    clear(0.0f, 1.0f);
    pixel({255, 0, 0, 255});
    require(call("eglMakeCurrent", {display, second, second, context}), "Mesa could not select the second surface for reading");
    call("glGenFramebuffers", {1, output});
    call("glBindFramebuffer", {0x8d40, memory.read<unsigned>(output).value()});
    call("glDeleteFramebuffers", {1, output});
    pixel({0, 0, 255, 255});
    call("glFinish");
    if (call("eglMakeCurrent", {display, second, second, unrelated_context})) {
        pixel({0, 0, 255, 255});
    } else {
        require(call("eglGetError") == 0x3002 && call("eglGetCurrentContext") == context,
                "Legacy Mesa fallback did not enforce the framebuffer's share group");
    }
    require(call("eglMakeCurrent", {display, first, second, shared_context}), "Mesa could not share offscreen surfaces");
    pixel({0, 0, 255, 255});
    clear(0.0f, 1.0f);
    call("glFinish");
    require(call("eglDestroyContext", {display, shared_context}), "Mesa did not accept deferred shared context destruction");
    require(call("eglMakeCurrent", {display, second, first, context}),
            "Mesa did not restore the primary context after destroying a shared context");
    pixel({0, 0, 255, 255});
    require(call("eglDestroyContext", {display, unrelated_context}) &&
            call("eglMakeCurrent", {display, second, second, context}), "Mesa shared surface cleanup failed");
    std::puts("Mesa preserved offscreen pixels across shared EGL contexts and after destroying one context.");

    constexpr unsigned framebuffer_target = 0x8d40, multisample_texture = 0x9100, rgba8_format = 0x8058;
    call("glGetInternalformativ", {multisample_texture, rgba8_format, 0x80a9, 1, output});
    const auto samples = memory.read<unsigned>(output).value();
    require(samples >= 2, "Mesa does not report RGBA8 multisample textures");
    call("glGenTextures", {1, output});
    const auto texture = memory.read<unsigned>(output).value();
    call("glBindTexture", {multisample_texture, texture});
    call("glTexStorage2DMultisample", {multisample_texture, samples, rgba8_format, 8, 6, 1});
    call("glGetTexLevelParameteriv", {multisample_texture, 0, 0x9106, output});
    call("glGetTexLevelParameterfv", {multisample_texture, 0, 0x1001, output + 4});
    require(memory.read<unsigned>(output) == samples && memory.read<float>(output + 4) == 6.0f,
            "Mesa multisample texture level had incorrect dimensions or sample count");
    call("glGenFramebuffers", {1, output});
    const auto framebuffer = memory.read<unsigned>(output).value();
    call("glBindFramebuffer", {framebuffer_target, framebuffer});
    call("glFramebufferTexture2D", {framebuffer_target, 0x8ce0, multisample_texture, texture, 0});
    require(call("glCheckFramebufferStatus", {framebuffer_target}) == 0x8cd5, "Mesa multisample framebuffer is incomplete");
    write(output, std::array<float, 3>{-1.0f, -1.0f, 23.0f});
    call("glGetMultisamplefv", {0x8e50, 0, output});
    const auto position = memory.read<std::array<float, 3>>(output).value();
    require(position[0] >= 0.0f && position[0] <= 1.0f && position[1] >= 0.0f && position[1] <= 1.0f &&
            position[2] == 23.0f, "Mesa returned an invalid sample position");
    call("glSampleMaski", {0, 0});
    call("glGetBooleani_v", {0x8e52, 0, output});
    require(memory.read<unsigned char>(output) == 0, "Mesa sample mask query did not report the cleared mask");
    call("glSampleMaski", {0, UINT32_MAX});
    call("glGetBooleani_v", {0x8e52, 0, output});
    require(memory.read<unsigned char>(output) == 1, "Mesa sample mask query did not report the enabled mask");

    constexpr char vertex_source[] = R"GLSL(#version 310 es
layout(location=0) in vec2 position;
layout(location=1) in int scale;
void main() { gl_Position = vec4(position * float(scale), 0.0, 1.0); }
)GLSL";
    constexpr char fragment_source[] = R"GLSL(#version 310 es
precision highp float;
out vec4 color;
void main() { color = vec4(0.0, 1.0, 0.0, 1.0); }
)GLSL";
    const auto shader_from_source = [&](unsigned type, const auto& source) {
        write(text, source);
        write(data, text);
        const auto shader = call("glCreateShader", {type});
        call("glShaderSource", {shader, 1, data});
        call("glCompileShader", {shader});
        call("glGetShaderiv", {shader, 0x8b81, output});
        require(memory.read<int>(output) == 1, "Mesa ES 3.1 vertex or fragment shader failed to compile");
        return shader;
    };
    const auto vertex = shader_from_source(0x8b31, vertex_source);
    const auto fragment = shader_from_source(0x8b30, fragment_source);
    const auto drawing_program = call("glCreateProgram");
    call("glAttachShader", {drawing_program, vertex});
    call("glAttachShader", {drawing_program, fragment});
    call("glLinkProgram", {drawing_program});
    call("glGetProgramiv", {drawing_program, 0x8b82, output});
    require(memory.read<int>(output) == 1, "Mesa ES 3.1 drawing program failed to link");
    call("glUseProgram", {drawing_program});
    call("glGenVertexArrays", {1, output});
    const auto vao = memory.read<unsigned>(output).value();
    call("glBindVertexArray", {vao});
    call("glGenBuffers", {2, output});
    const auto vertices = memory.read<unsigned>(output).value();
    const auto commands = memory.read<unsigned>(output + 4).value();
    struct Vertices { int scale; float positions[6]; };
    write(data, Vertices{1, {-1, -1, 3, -1, -1, 3}});
    call("glBindBuffer", {0x8892, vertices});
    call("glBufferData", {0x8892, sizeof(Vertices), data, 0x88e4});
    call("glBindVertexBuffer", {0, vertices, offsetof(Vertices, positions), 2 * sizeof(float)});
    call("glBindVertexBuffer", {1, vertices, 0, sizeof(int)});
    call("glVertexAttribFormat", {0, 2, 0x1406, 0, 0});
    call("glVertexAttribIFormat", {1, 1, 0x1404, 0});
    call("glVertexAttribBinding", {0, 0});
    call("glVertexAttribBinding", {1, 1});
    call("glVertexBindingDivisor", {1, 1});
    call("glEnableVertexAttribArray", {0});
    call("glEnableVertexAttribArray", {1});
    write(data, std::array<unsigned, 4>{3, 1, 0, 0});
    call("glBindBuffer", {0x8f3f, commands});
    call("glBufferData", {0x8f3f, 16, data, 0x88e4});
    call("glDrawArraysIndirect", {4, 0});
    call("glBindFramebuffer", {0x8ca9, 0}); // Draw to the pbuffer default framebuffer.
    write(data, std::array<Address, 2>{0x4000, 0x2600}); // GL_COLOR_BUFFER_BIT, GL_NEAREST
    call("glBlitFramebuffer", {0, 0, 8, 6, 0, 0, 8, 6}, {}, data);
    call("glBindFramebuffer", {framebuffer_target, 0});
    pixel({0, 255, 0, 255});
    require(!call("glGetError"), "Mesa multisample indirect draw returned a graphics error");
    call("glUseProgram", {0});
    call("glDeleteProgram", {drawing_program});
    call("glDeleteShader", {vertex});
    call("glDeleteShader", {fragment});
    write(output, vao);
    call("glDeleteVertexArrays", {1, output});
    write(output, std::array<unsigned, 2>{vertices, commands});
    call("glDeleteBuffers", {2, output});
    write(output, framebuffer);
    call("glDeleteFramebuffers", {1, output});
    write(output, texture);
    call("glDeleteTextures", {1, output});
    std::puts("Mesa OpenGL ES 3.1 rendered an indirect draw with separate vertex bindings and resolved its multisample color.");
    require(call("eglDestroySurface", {display, first}) && call("eglDestroySurface", {display, second}),
            "Mesa offscreen surface cleanup failed");
    require(call("eglMakeCurrent", {display, 0, 0, context}) && !call("glGetError"),
            "Mesa could not release the offscreen buffers");
    std::puts("Mesa D3D12 offscreen surfaces rendered and read back separate red and blue frames.");

    constexpr char source[] = R"GLSL(#version 310 es
layout(local_size_x=1) in;
layout(std430, binding=0) buffer Storage { highp uint values[]; };
uniform highp mat2x3 factor;
uniform highp uvec2 offsets;
uniform highp float correction;
void main() {
    uint i = gl_GlobalInvocationID.x;
    values[i] = values[i] * uint(factor[0][0]) + offsets.x + uint(correction);
}
)GLSL";
    write(text, source);
    write(data, text);
    const auto shader = call("glCreateShader", {0x91b9});
    call("glShaderSource", {shader, 1, data});
    call("glCompileShader", {shader});
    call("glGetShaderiv", {shader, 0x8b81, output});
    require(memory.read<int>(output) == 1, "Mesa compute shader failed to compile");
    const auto program = call("glCreateProgram");
    call("glAttachShader", {program, shader});
    call("glLinkProgram", {program});
    call("glGetProgramiv", {program, 0x8b82, output});
    require(memory.read<int>(output) == 1, "Mesa compute program failed to link");
    constexpr unsigned block = 0x92e6; // GL_SHADER_STORAGE_BLOCK
    write(text, "Storage");
    const auto index = call("glGetProgramResourceIndex", {program, block, text});
    require(index != UINT32_MAX, "Mesa compute storage block is missing");
    write(data, std::array<unsigned, 2>{0x9302, 0x9304}); // GL_BUFFER_BINDING, GL_NUM_ACTIVE_VARIABLES
    call("glGetProgramResourceiv", {program, block, index, 2, data, 2, output, output + 4});
    require(memory.read<int>(output) == 2 && memory.read<int>(output + 4) == 0 &&
            memory.read<int>(output + 8) == 1, "Mesa compute storage block query returned wrong properties");

    constexpr unsigned storage = 0x90d2, indirect = 0x90ee, static_draw = 0x88e4;
    call("glGenBuffers", {2, output});
    const auto storage_buffer = memory.read<unsigned>(output).value();
    const auto indirect_buffer = memory.read<unsigned>(output + 4).value();
    write(data, std::array<unsigned, 4>{0, 1, 2, 3});
    call("glBindBuffer", {storage, storage_buffer});
    call("glBufferData", {storage, 16, data, static_draw});
    call("glBindBufferBase", {storage, 0, storage_buffer});
    write(data, std::array<unsigned, 3>{4, 1, 1});
    call("glBindBuffer", {indirect, indirect_buffer});
    call("glBufferData", {indirect, 12, data, static_draw});
    const auto configure = [&](Address executable) {
        write(text, "factor");
        const auto matrix = call("glGetUniformLocation", {executable, text});
        write(text, "offsets");
        const auto offsets = call("glGetUniformLocation", {executable, text});
        write(text, "correction");
        const auto correction = call("glGetUniformLocation", {executable, text});
        require(matrix != UINT32_MAX && offsets != UINT32_MAX && correction != UINT32_MAX,
                "Mesa compute uniform locations are missing");
        write(data, std::array<float, 6>{3, 0, 0, 0, 0, 0});
        call("glProgramUniformMatrix2x3fv", {executable, matrix, 1, 0, data});
        write(data, std::array<unsigned, 2>{1, 4});
        call("glProgramUniform2uiv", {executable, offsets, 1, data});
        call("glProgramUniform1f", {executable, correction}, {std::bit_cast<unsigned>(1.0f)});
    };
    configure(program);
    call("glUseProgram", {program});
    call("glDispatchCompute", {4, 1, 1});
    call("glMemoryBarrier", {0x2000}); // GL_SHADER_STORAGE_BARRIER_BIT
    write(text, source);
    write(data, text);
    const auto separable = call("glCreateShaderProgramv", {0x91b9, 1, data});
    call("glGetProgramiv", {separable, 0x8b82, output + 16});
    require(memory.read<int>(output + 16) == 1, "Mesa separable compute program failed to link");
    configure(separable);
    call("glUseProgram", {0});
    call("glGenProgramPipelines", {1, output + 16});
    const auto pipeline = memory.read<unsigned>(output + 16).value();
    call("glBindProgramPipeline", {pipeline});
    call("glUseProgramStages", {pipeline, 0x20, separable}); // GL_COMPUTE_SHADER_BIT
    call("glActiveShaderProgram", {pipeline, separable});
    call("glValidateProgramPipeline", {pipeline});
    call("glGetProgramPipelineiv", {pipeline, 0x8259, output + 20}); // GL_ACTIVE_PROGRAM
    call("glGetProgramPipelineiv", {pipeline, 0x8b83, output + 24}); // GL_VALIDATE_STATUS
    require(call("glIsProgramPipeline", {pipeline}) && memory.read<unsigned>(output + 20) == separable &&
            memory.read<int>(output + 24) == 1, "Mesa compute program pipeline failed validation");
    call("glDispatchComputeIndirect", {0});
    call("glMemoryBarrier", {0x200}); // GL_BUFFER_UPDATE_BARRIER_BIT
    const auto mapped = call("glMapBufferRange", {storage, 0, 16, 1});
    require(mapped && memory.read<std::array<unsigned, 4>>(mapped) == std::array<unsigned, 4>{8, 17, 26, 35},
            "Compute dispatch did not write the expected guest buffer values");
    require(call("glUnmapBuffer", {storage}) && !call("glGetError"), "Mesa compute returned a graphics error");
    call("glDeleteBuffers", {2, output});
    call("glBindProgramPipeline", {0});
    call("glDeleteProgramPipelines", {1, output + 16});
    call("glDeleteProgram", {separable});
    call("glDeleteProgram", {program});
    call("glDeleteShader", {shader});
    call("eglMakeCurrent", {display, 0, 0, 0});
    call("eglDestroyContext", {display, context});
    std::puts("Mesa D3D12 OpenGL ES 3.1 direct and indirect compute with a separable pipeline generated the expected guest buffer.");
}

} // namespace

int main(int argc, char** argv) {
    try {
        if (argc == 1)
            runCpuCases();
        else if (argc == 2)
            runElfCase(argv[1]);
        else if (argc == 3 && std::string_view(argv[1]) == "--graphics-compute")
            runComputeCase(argv[2]);
        else if (argc == 3 && std::string_view(argv[1]) == "--core")
            runCoreCase(argv[2], false);
        else if (argc == 4 && std::string_view(argv[1]) == "--launch")
            runNativeCase(argv[2], argv[3], NativeCase::launch);
        else if ((argc == 4 || argc == 5) && std::string_view(argv[1]) == "--fork")
            runNativeCase(argv[2], argv[3], NativeCase::fork, {}, argc == 5 ? argv[4] : "");
        else if (argc == 4 && std::string_view(argv[1]) == "--controls")
            runNativeCase(argv[2], argv[3], NativeCase::controls);
        else if (argc == 4 && std::string_view(argv[1]) == "--audio")
            runNativeCase(argv[2], argv[3], NativeCase::audio);
        else if ((argc == 5 || argc == 6) &&
                 (std::string_view(argv[1]) == "--java" || std::string_view(argv[1]) == "--java-frame" ||
                  std::string_view(argv[1]) == "--java-keyboard" || std::string_view(argv[1]) == "--java-text" ||
                  std::string_view(argv[1]) == "--java-gamepad" || std::string_view(argv[1]) == "--java-media"))
            runJavaCase(argv[2], argv[3], argv[4], argc == 6 ? argv[5] : "",
                        std::string_view(argv[1]) == "--java-frame", std::string_view(argv[1]) == "--java-keyboard",
                        std::string_view(argv[1]) == "--java-text", std::string_view(argv[1]) == "--java-gamepad",
                        std::string_view(argv[1]) == "--java-media");
#ifdef MEGLER_ARM64_TEST_NATIVE_GFX
        else if ((argc == 6 || argc == 7) &&
                 (std::string_view(argv[1]) == "--android-app" || std::string_view(argv[1]) == "--android-app-shared" ||
                  std::string_view(argv[1]) == "--android-app-mesa"))
            runAndroidApp(argv[2], argv[3], argv[4], argv[5], argc == 7 ? argv[6] : "",
                          std::string_view(argv[1]) == "--android-app-shared",
                          std::string_view(argv[1]) == "--android-app-mesa");
#endif
        else if (argc == 5 && std::string_view(argv[1]) == "--graphics")
            runNativeCase(argv[2], argv[3], NativeCase::graphics, argv[4]);
        else if (argc == 5 && std::string_view(argv[1]) == "--graphics-mesa")
            runNativeCase(argv[2], argv[3], NativeCase::mesa, argv[4]);
        else if (argc == 5 && std::string_view(argv[1]) == "--graphics-direct")
            runNativeCase(argv[2], argv[3], NativeCase::direct, argv[4]);
        else if (argc == 5 && std::string_view(argv[1]) == "--graphics-rejected-target")
            runNativeCase(argv[2], argv[3], NativeCase::rejected_target, argv[4]);
        else if (argc == 5 && std::string_view(argv[1]) == "--native-glue")
            runNativeCase(argv[2], argv[3], NativeCase::glue, argv[4]);
        else if (argc == 5 && std::string_view(argv[1]) == "--native-example")
            runNativeCase(argv[2], argv[3], NativeCase::example, argv[4]);
        else if (argc == 4 && std::string_view(argv[1]) == "--apk")
            runCoreCase(argv[2], true, argv[3]);
        else if (argc == 3 && std::string_view(argv[1]) == "--init")
            runCoreCase(argv[2], true);
        else
            throw std::runtime_error("Expected <fixture.so>, --graphics-compute <Mesa directory>, --core/--init <megler-core.so>, --apk/--launch/--fork/--controls/--audio <megler-core.so> <fixture.apk> or --graphics/--native-glue/--native-example <megler-core.so> <fixture.apk> <ANGLE directory>, or --java/--java-frame/--java-keyboard/--java-text/--java-gamepad <megler-core.so> <fixture.apk> <ARM64 Android root> [success marker], or --android-app <megler-core.so> <apk> <ARM64 Android root> <ANGLE directory> [success marker]");
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
