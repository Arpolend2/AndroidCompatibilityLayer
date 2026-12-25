#include "core_runtime.h"
#include "guest_scheduler.h"
#include "graphics_bridge.h"
#include "java_graphics_bridge.h"
#include "media_bridge.h"
#include "../../core/include/megler.h"

#include <bit>
#include <condition_variable>
#include <deque>
#include <exception>
#include <fstream>
#include <mutex>
#include <stdexcept>

namespace megler::arm64 {
namespace {

constexpr std::array<std::uint32_t, 1> exit_instruction{svc(return_svc)};

void require(bool condition, const char* failure) {
    if (!condition)
        throw std::runtime_error(failure);
}

// The shell may wait for its sound device. Keep that wait off the guest scheduler.
class AudioOutput {
public:
    explicit AudioOutput(const CoreOptions& options) : options(options) {}
    ~AudioOutput() { stop(); }

    bool open(int requested_rate) {
        if (!options.audio_open(requested_rate))
            return false;
        rate = requested_rate;
        if (!worker.joinable())
            worker = std::thread([this] { drain(); });
        return true;
    }

    int sampleRate() const { return rate; }

    void queue(const std::byte* source, int frames) {
        std::vector<std::int16_t> samples(static_cast<std::size_t>(frames) * 2);
        std::memcpy(samples.data(), source, samples.size() * sizeof(samples[0]));
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (failure)
                std::rethrow_exception(failure);
            // Bound latency if the audio device stalls while the guest keeps mixing.
            if (pending.size() == 6)
                pending.pop_front();
            pending.push_back(std::move(samples));
        }
        ready.notify_one();
    }

    void finish() {
        stop();
        if (failure)
            std::rethrow_exception(failure);
    }

private:
    const CoreOptions& options;
    int rate = 0;
    std::mutex mutex;
    std::condition_variable ready;
    std::deque<std::vector<std::int16_t>> pending;
    bool stopping = false;
    std::exception_ptr failure;
    std::thread worker;

    void drain() {
        try {
            for (;;) {
                std::unique_lock<std::mutex> lock(mutex);
                ready.wait(lock, [this] { return stopping || !pending.empty(); });
                if (stopping)
                    return;
                auto samples = std::move(pending.front());
                pending.pop_front();
                lock.unlock();
                options.audio_write(samples.data(), static_cast<int>(samples.size() / 2));
            }
        } catch (...) {
            std::lock_guard<std::mutex> lock(mutex);
            failure = std::current_exception();
        }
    }

    void stop() {
        {
            std::lock_guard<std::mutex> lock(mutex);
            stopping = true;
        }
        ready.notify_one();
        if (worker.joinable())
            worker.join();
    }
};

} // namespace

std::vector<std::byte> readElfFile(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const auto size = file.tellg();
    if (size <= 0 || size > 64 * 1024 * 1024)
        throw std::runtime_error("Missing or oversized ELF test file");
    std::vector<std::byte> bytes(static_cast<std::size_t>(size));
    file.seekg(0);
    if (!file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())))
        throw std::runtime_error("Unable to read ELF test file");
    return bytes;
}

CoreResult runTranslated(const CoreOptions& options) {
    if (options.core.empty() || (options.initialize && options.data_directory.empty()) ||
        (options.launch && (!options.initialize || options.apk.empty() || options.width < 1 || options.height < 1 ||
                           options.width > 8192 || options.height > 8192 || options.dpi < 1 || options.dpi > 1280 ||
                           options.rotation < 0 || options.rotation > 3 ||
                           (options.timeout.count() == 0 ? !options.poll_event :
                               options.timeout.count() < 250 || options.timeout.count() > 300000))))
        throw std::runtime_error("Invalid translated Android session configuration");

    const bool launch = options.launch;
    const bool test_apk = !options.apk.empty();
    CoreResult result;
    constexpr Address config_address = 0x10000;
    constexpr Address data_directory = 0x11000;
    constexpr Address apk_path_address = 0x12000;
    constexpr Address run_config_address = 0x13000;
    constexpr Address split_path_address = 0x14000;
    constexpr Address android_path_address = 0x15000;
    constexpr Address network_config_address = 0x16000;
    static_assert(run_config_address + sizeof(megler_run_config) <= split_path_address);
    constexpr char directory[] = "/megler-data";
    GuestImports imports;
    auto image = megler::arm64::loadElf(readElfFile(options.core), image_bias, [&](std::string_view name) {
        return imports.resolve(name);
    });

    image.memory.map(return_address, sizeof(exit_instruction), PF_R | PF_X, std::as_bytes(std::span(exit_instruction)));
    image.memory.map(stack_bottom, stack_top - stack_bottom, PF_R | PF_W);
    const auto import_count = imports.size();
    unsigned exit_calls = 0;
    std::int32_t exit_status = -1;
    std::optional<GuestScheduler> scheduler;
    const Address exit_callback = launch ? imports.resolve("@probe_on_exit") : 0;
    if (launch)
        imports.bind("@probe_on_exit", [&](const auto& args) {
            if (scheduler->isChildRunning())
                throw std::runtime_error("A fork child cannot close the Android app session");
            ++exit_calls;
            exit_status = static_cast<std::int32_t>(args[1]);
            return 0;
        });
    std::optional<CoreBridge> bridge;
    if (options.initialize)
        bridge.emplace(image.memory, imports, options.data_directory);
    if (bridge && options.log)
        bridge->setLogObserver(options.log);
    std::optional<GraphicsBridge> graphics;
    const bool mesa = options.graphics_symbol &&
                      options.graphics_symbol("libEGL.dll", "MesaGLInteropEGLQueryDeviceInfo");
    if (bridge && options.graphics_symbol)
        graphics.emplace(image.memory, imports, *bridge, options.graphics_symbol, mesa);
    Address present = 0;
    if (options.present_pixels) {
        present = imports.resolve("@present_pixels");
        imports.bind("@present_pixels", [&](const auto& a) {
            if (scheduler && scheduler->isChildRunning())
                throw std::runtime_error("A fork child cannot present to the app's window");
            const auto width = static_cast<std::int32_t>(a[2]);
            const auto height = static_cast<std::int32_t>(a[3]);
            const auto stride = static_cast<std::int32_t>(a[4]);
            if (width <= 0 || width > 8192 || height <= 0 || height > 8192 ||
                stride < width * 4 || stride > 8192 * 4)
                throw std::runtime_error("invalid ARM64 frame dimensions");
            const auto bytes = static_cast<Address>(stride) * (height - 1) + width * 4;
            const auto* pixels = image.memory.view(a[1], bytes);
            if (!pixels)
                throw std::runtime_error("ARM64 frame is outside readable guest memory");
            options.present_pixels(reinterpret_cast<const std::uint8_t*>(pixels), width, height, stride);
            return 0;
        });
    }
    Address attach_window_device = 0, acquire_window_target = 0, present_window = 0, release_window_target = 0;
    const auto* native_window = options.native_window;
    if (graphics && !mesa && native_window && native_window->attach_device && native_window->acquire_target &&
        native_window->present && native_window->release_target) {
        graphics->enableWindowTargets();
        const auto bind_window = [&imports, &scheduler](const char* name, HostFunction fn) {
            const auto address = imports.resolve(name);
            imports.bind(name, [&scheduler, fn = std::move(fn)](const auto& a) {
                if (scheduler && scheduler->isChildRunning())
                    throw std::runtime_error("A fork child cannot use the app's window");
                return fn(a);
            });
            return address;
        };
        attach_window_device = bind_window("@window_attach_device", [&](const auto& a) {
            auto* device = graphics->d3dDevice(a[1]);
            return device && native_window->attach_device(native_window->user, device);
        });
        acquire_window_target = bind_window("@window_acquire_target", [&](const auto& a) -> Address {
            const auto width = static_cast<std::int32_t>(a[1]), height = static_cast<std::int32_t>(a[2]);
            if (width <= 0 || width > 8192 || height <= 0 || height > 8192)
                return graphics->setWindowTarget(nullptr);
            return graphics->setWindowTarget(native_window->acquire_target(native_window->user, width, height));
        });
        present_window = bind_window("@window_present", [&](const auto&) {
            native_window->present(native_window->user);
            // The guest still holds its target lock. Its scheduler will yield at the usual quantum.
            return 0;
        });
        release_window_target = bind_window("@window_release_target", [&](const auto&) {
            graphics->setWindowTarget(nullptr);
            native_window->release_target(native_window->user);
            return 0;
        });
    }
    AudioOutput audio(options);
    Address audio_open = 0, audio_write = 0, audio_route = 0;
    if (launch && options.audio_open && options.audio_write) {
        audio_open = imports.resolve("@audio_open");
        imports.bind("@audio_open", [&](const auto& a) {
            const auto rate = static_cast<std::int32_t>(a[1]);
            require(rate >= 4000 && rate <= 192000, "invalid ARM64 audio rate");
            return audio.open(rate);
        });
        audio_write = imports.resolve("@audio_write");
        imports.bind("@audio_write", [&](const auto& a) {
            const auto frames = static_cast<std::int32_t>(a[2]);
            const int rate = audio.sampleRate();
            require(rate > 0 && frames > 0 && frames <= 4096, "invalid ARM64 audio block");
            const auto* samples = image.memory.view(a[1], static_cast<Address>(frames) * 2 * sizeof(std::int16_t));
            require(samples != nullptr, "ARM64 audio samples are outside readable guest memory");
            audio.queue(samples, frames);
            scheduler->paceAudio(frames, rate);
            return 0;
        });
    }
    if (launch && options.audio_route) {
        audio_route = imports.resolve("@audio_route");
        imports.bind("@audio_route", [&](const auto& a) {
            options.audio_route(static_cast<std::int32_t>(a[1]));
            return 0;
        });
    }
    Address keyboard_show = 0, keyboard_hide = 0;
    if (options.keyboard_show) {
        keyboard_show = imports.resolve("@keyboard_show");
        imports.bind("@keyboard_show", [&](const auto& a) {
            options.keyboard_show(static_cast<int>(a[1]), static_cast<int>(a[2]), static_cast<int>(a[3]));
            return 0;
        });
    }
    if (options.keyboard_hide) {
        keyboard_hide = imports.resolve("@keyboard_hide");
        imports.bind("@keyboard_hide", [&](const auto&) {
            options.keyboard_hide();
            return 0;
        });
    }
    std::optional<MediaBridge> media;
    if (bridge && (options.codec || options.media))
        media.emplace(image.memory, imports, *bridge, options.codec, options.media,
                      [&] { return !scheduler || !scheduler->isChildRunning(); });
    std::optional<JavaGraphicsBridge> java_graphics;
    if (options.java_graphics)
        java_graphics.emplace(image.memory, imports, *options.java_graphics, graphics ? &*graphics : nullptr,
            [&] { return !scheduler || !scheduler->isChildRunning(); });
    bool in_callback = false;
    struct CallbackScope {
        bool& active;
        bool previous;
        explicit CallbackScope(bool& active) : active(active), previous(std::exchange(active, true)) {}
        ~CallbackScope() { active = previous; }
    };
    const bool virtual_processes = launch && image.functions.contains("megler_set_arm64_process_host");
    const Address process_host = virtual_processes ? imports.resolve("@arm64_process") : 0;
    if (virtual_processes) {
        imports.bind("@arm64_process", [&](const auto& args) -> Address {
            if (in_callback && args[0] != MEGLER_PROCESS_PID && args[0] != MEGLER_PROCESS_PPID && args[0] != MEGLER_PROCESS_CHILD_TID)
                return Address{0} - 38; // A nested host callback cannot be suspended at fork or wait.
            return scheduler->processCall(args);
        });
    }
    const Address gamepad_request = launch && options.gamepad_requested &&
        image.functions.contains("megler_set_gamepad_request_host") ? imports.resolve("@gamepad_requested") : 0;
    if (gamepad_request)
        imports.bind("@gamepad_requested", [&](const auto&) {
            if (!scheduler->isChildRunning()) options.gamepad_requested();
            return 0;
        });
    imports.mapThunks(image.memory);
    if (test_apk) {
        bridge->setApk(options.apk);
        bridge->split_directory = options.splits_directory;
        bridge->android_root = options.android_root;
        image.memory.map(callback_stack_bottom, callback_stack_top - callback_stack_bottom, PF_R | PF_W);
        bridge->setGuestCallbackFactory([&](Address entry) -> CoreBridge::GuestCallback {
            if (in_callback || (entry & 3) || !image.memory.view(entry, sizeof(std::uint32_t), PF_X))
                throw std::runtime_error("invalid or nested ARM64 host callback");

            if (auto* cached = scheduler ? scheduler->directoryCallback() : nullptr)
                return [&, entry, cached](const HostArguments& args) {
                    CallbackScope scope(in_callback);
                    cached->call(entry, args);
                };

            // Calls outside the scheduler only have an execution context for this listing.
            auto callback = std::make_shared<GuestDirectoryCallback>(
                image.memory, imports, bridge->currentThreadPointer());
            return [&, entry, callback = std::move(callback)](const HostArguments& args) {
                CallbackScope scope(in_callback);
                callback->call(entry, args);
            };
        });
        imports.bind("qsort", [&](const auto& args) {
            const Address first = args[0];
            const auto count = args[1];
            const auto width = args[2];
            const Address comparator = args[3];
            if (count < 2 || !width)
                return 0;
            if (count > (64 * 1024 * 1024) / width)
                throw std::runtime_error("invalid guest sort size");
            auto* base = image.memory.writable(first, count * width);
            if (!base || !image.memory.view(comparator, sizeof(std::uint32_t), PF_X))
                throw std::runtime_error("invalid guest sort array or comparator");

            Guest callback(image.memory, &imports, &bridge->currentThreadPointer());
            struct SortContext {
                Guest& cpu;
                std::uintptr_t base;
                std::uint64_t size;
                std::uint64_t width;
                Address first;
                Address comparator;
                bool failed = false;
            } context{callback, reinterpret_cast<std::uintptr_t>(base), count * width, width, first, comparator};
            CallbackScope scope(in_callback);
            qsort_s(base, count, width, [](void* user, const void* left, const void* right) {
                auto& ctx = *static_cast<SortContext*>(user);
                if (ctx.failed)
                    return 0;

                const auto lhs = reinterpret_cast<std::uintptr_t>(left) - ctx.base;
                const auto rhs = reinterpret_cast<std::uintptr_t>(right) - ctx.base;
                if (lhs >= ctx.size || rhs >= ctx.size || lhs % ctx.width || rhs % ctx.width) {
                    ctx.failed = true;
                    return 0;
                }
                const auto halt = ctx.cpu.call(ctx.comparator, ctx.first + lhs, ctx.first + rhs, callback_stack_top);
                if (!ctx.cpu.normalReturn(halt)) {
                    ctx.failed = true;
                    return 0;
                }
                return static_cast<std::int32_t>(ctx.cpu.result);
            }, &context);
            if (context.failed)
                throw std::runtime_error(callback.host_error.empty() ? "ARM64 sort comparator failed" : callback.host_error);
            return 0;
        });
    }

    Guest guest(image.memory, &imports, bridge ? &bridge->thread_pointer : nullptr);
    if (launch) {
        scheduler.emplace(image.memory, imports, *bridge);
        const auto terminate = [&](std::int32_t status) {
            if (!in_callback && scheduler->terminateChild((static_cast<unsigned>(status) & 255) << 8))
                return 0;
            if (exit_calls != 1 || status != exit_status || in_callback)
                throw std::runtime_error("ARM64 guest terminated unexpectedly (status " + std::to_string(status) + ")");
            scheduler->terminateProcess();
            return 0;
        };
        for (const auto* name : {"exit", "_Exit"})
            imports.bind(name, [terminate](const auto& args) { return terminate(static_cast<std::int32_t>(args[0])); });
        imports.bind("abort", [terminate](const auto&) { return terminate(134); });
    }
    const auto exported = [&](const char* name) {
        const auto entry = image.functions.find(name);
        if (entry == image.functions.end())
            throw std::runtime_error(std::string("ARM64 Megler core does not export ") + name);
        return entry->second;
    };
    std::function<std::optional<GuestScheduler::ControlCall>()> poll_control;
    if (options.poll_event)
        poll_control = [&]() -> std::optional<GuestScheduler::ControlCall> {
            megler_arm64_event event{};
            if (!options.poll_event(event))
                return std::nullopt;
            GuestScheduler::ControlCall control;
            switch (event.type) {
            case MEGLER_ARM64_STOP:
                control.entry = exported("megler_stop");
                control.stopping = true;
                break;
            case MEGLER_ARM64_TOUCH:
                control.entry = exported("megler_touch");
                control.vectors[0] = std::bit_cast<std::uint32_t>(event.x);
                control.vectors[1] = std::bit_cast<std::uint32_t>(event.y);
                break;
            case MEGLER_ARM64_KEY: control.entry = exported("megler_key"); break;
            case MEGLER_ARM64_GAMEPAD:
                control.entry = exported("megler_gamepad");
                control.args[0] = static_cast<std::uint32_t>(event.args[0]);
                for (std::size_t i = 0; i < 6; ++i)
                    control.vectors[i] = static_cast<std::uint32_t>(event.args[i + 1]);
                return control;
            case MEGLER_ARM64_PAUSE: control.entry = exported("megler_set_paused"); break;
            case MEGLER_ARM64_FOCUS: control.entry = exported("megler_set_focused"); break;
            case MEGLER_ARM64_SURFACE: control.entry = exported("megler_set_surface"); break;
            case MEGLER_ARM64_TEXT_COMMIT:
                if (!event.text || !*event.text) return std::nullopt;
                control.text = event.text;
                control.entry = exported("megler_text_commit");
                break;
            case MEGLER_ARM64_TEXT_KEY: control.entry = exported("megler_text_key"); break;
            case MEGLER_ARM64_KEYBOARD_CLOSED: control.entry = exported("megler_keyboard_closed"); break;
            case MEGLER_ARM64_KEYBOARD_HEIGHT: control.entry = exported("megler_keyboard_height"); break;
            case MEGLER_ARM64_INSETS: control.entry = exported("megler_set_insets"); break;
            default: throw std::runtime_error("Invalid ARM64 player event");
            }
            for (std::size_t i = 0; i < std::size(event.args); ++i)
                control.args[i] = static_cast<std::uint32_t>(event.args[i]);
            return control;
        };
    const auto call = [&](const char* name, Address argument = 0, Address second = 0) {
        const auto entry = exported(name);
        const bool running_app = scheduler && std::string_view(name) == "megler_run";
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
        auto halt = running_app
            ? scheduler->run(guest, entry, argument, options.timeout, [&] { return exit_calls != 0; }, options.started, poll_control)
            : guest.call(entry, argument, second);
        while (guest.timesliceEnded(halt)) {
            if (std::chrono::steady_clock::now() >= deadline)
                throw std::runtime_error(std::string(name) + ": timed out running ARM64 core operation");
            halt = guest.resume();
        }
        if (guest.normalReturn(halt))
            return guest.result;
        throw std::runtime_error(std::string(name) + ": " + guest.describeFailure(halt));
    };

    // These entry points read static state and can be called before megler_init.
    const Address version = call("megler_version");
    std::string version_text;
    for (std::size_t i = 0; i < 32; ++i) {
        const auto byte = image.memory.read<char>(version + i);
        require(byte.has_value(), "The ARM64 core returned an unreadable version");
        if (*byte == '\0')
            break;
        version_text += *byte;
    }
    require(!version_text.empty() && version_text.size() < 32, "The ARM64 core returned an invalid version");
    require((call("megler_running") & 0xff) == 0, "The ARM64 core reported an app running before initialization");
    const auto last_error = image.memory.read<char>(call("megler_last_error"));
    require(last_error == '\0', "The ARM64 core's initial error buffer was not empty");

    result.version = std::move(version_text);
    result.imports = import_count;
    if (bridge) {
        static_assert(sizeof(megler_config) == 7 * sizeof(Address) &&
                      offsetof(megler_config, storage_dir) == 6 * sizeof(Address));
        // The serialized pointer fields are guest addresses.
        const std::array<Address, 7> config{data_directory, data_directory, 0, 0, 0, 0, 0};
        image.memory.map(config_address, sizeof(config), PF_R, std::as_bytes(std::span(config)));
        image.memory.map(data_directory, sizeof(directory), PF_R, std::as_bytes(std::span(directory)));
        for (const auto entry : image.initializers)
            require(guest.normalReturn(guest.call(entry)), "ARM64 Megler core constructor failed");
        require((call("megler_init", config_address) & 0xff) == 1, "ARM64 megler_init returned false");
        require(bridge->ready(), "ARM64 host services were not exercised by megler_init");
        require((call("megler_init", config_address) & 0xff) == 1, "ARM64 core rejected repeated initialization");
        require((call("megler_running") & 0xff) == 0, "ARM64 core reported an app running immediately after initialization");
        result.init_calls = guest.host_calls;
        if (test_apk) {
            const auto alias = std::span(CoreBridge::apk_path.data(), CoreBridge::apk_path.size() + 1);
            image.memory.map(apk_path_address, alias.size(), PF_R, std::as_bytes(alias));
            Address splits = 0;
            if (!options.splits_directory.empty()) {
                const auto path = std::span(CoreBridge::splits_path.data(), CoreBridge::splits_path.size() + 1);
                image.memory.map(split_path_address, path.size(), PF_R, std::as_bytes(path));
                splits = split_path_address;
            }
            if (!launch) {
                const auto report = splits ? call("megler_apk_report_splits", apk_path_address, splits)
                                           : call("megler_apk_report", apk_path_address);
                result.report = bridge->readString(report, 65536);
                call("megler_free", report);
            } else {
                if (virtual_processes) call("megler_set_arm64_process_host", process_host);
                if (gamepad_request) call("megler_set_gamepad_request_host", gamepad_request);
                if (options.gamepad_connected) call("megler_gamepad", MEGLER_PAD_CONNECTED);
                if (options.network && image.functions.contains("megler_set_network")) {
                    const auto& network = *options.network;
                    image.memory.map(network_config_address, sizeof(network), PF_R, std::as_bytes(std::span(&network, 1)));
                    call("megler_set_network", network_config_address);
                }
                megler_run_config run{};
                run.width = options.width;
                run.height = options.height;
                run.density_dpi = options.dpi;
                run.rotation = options.rotation;
                if (!options.android_root.empty()) {
                    const auto path = std::span(CoreBridge::android_path.data(), CoreBridge::android_path.size() + 1);
                    image.memory.map(android_path_address, path.size(), PF_R, std::as_bytes(path));
                    static_assert(sizeof(run.android_root) == sizeof(Address));
                    std::memcpy(&run.android_root, &android_path_address, sizeof(android_path_address));
                }
                static_assert(sizeof(run.splits_dir) == sizeof(Address));
                std::memcpy(&run.splits_dir, &splits, sizeof(splits));
                // Serialize the guest address into the first pointer field without dereferencing it.
                static_assert(offsetof(megler_run_config, apk_path) == 0 && sizeof(run.apk_path) == sizeof(Address));
                std::memcpy(&run.apk_path, &apk_path_address, sizeof(apk_path_address));
                static_assert(sizeof(run.on_exit) == sizeof(Address));
                std::memcpy(&run.on_exit, &exit_callback, sizeof(exit_callback));
                static_assert(sizeof(run.window.present_pixels) == sizeof(Address));
                std::memcpy(&run.window.present_pixels, &present, sizeof(present));
                std::memcpy(&run.window.attach_device, &attach_window_device, sizeof(attach_window_device));
                std::memcpy(&run.window.acquire_target, &acquire_window_target, sizeof(acquire_window_target));
                std::memcpy(&run.window.present, &present_window, sizeof(present_window));
                std::memcpy(&run.window.release_target, &release_window_target, sizeof(release_window_target));
                static_assert(sizeof(run.audio.open) == sizeof(Address) && sizeof(run.audio.write) == sizeof(Address) &&
                              sizeof(run.audio.route) == sizeof(Address));
                std::memcpy(&run.audio.open, &audio_open, sizeof(audio_open));
                std::memcpy(&run.audio.write, &audio_write, sizeof(audio_write));
                std::memcpy(&run.audio.route, &audio_route, sizeof(audio_route));
                static_assert(sizeof(run.keyboard.show) == sizeof(Address) && sizeof(run.keyboard.hide) == sizeof(Address));
                std::memcpy(&run.keyboard.show, &keyboard_show, sizeof(keyboard_show));
                std::memcpy(&run.keyboard.hide, &keyboard_hide, sizeof(keyboard_hide));
                if (java_graphics) run.gfx = java_graphics->callbacks();
                if (media) {
                    run.codec = media->codecCallbacks();
                    run.media = media->mediaCallbacks();
                }
                image.memory.map(run_config_address, sizeof(run), PF_R, std::as_bytes(std::span(&run, 1)));
                if ((call("megler_run", run_config_address) & 0xff) == 0)
                    throw std::runtime_error("ARM64 launch failed: " + bridge->readString(call("megler_last_error")));
                require(exit_calls == 1 && (call("megler_running") & 0xff) == 0,
                        "The ARM64 app returned without completing its exit callback");
                audio.finish();
                result.exit_status = exit_status;
            }
        }
    }
    return result;
}

} // namespace megler::arm64
