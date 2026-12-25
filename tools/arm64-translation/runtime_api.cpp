#include "megler_arm64_runtime.h"
#include "core_runtime.h"

#include <cstdio>
#include <stdexcept>

int MEGLER_ARM64_EXECUTE(const megler_arm64_launch* launch, int32_t* exit_status,
                        char* error, std::size_t error_capacity) {
    if (error && error_capacity)
        error[0] = '\0';
    try {
        if (!launch || launch->size != sizeof(*launch) || launch->abi != MEGLER_ARM64_LAUNCH_ABI ||
            !launch->core_path || !*launch->core_path || !launch->apk_path || !*launch->apk_path ||
            !launch->data_directory || !*launch->data_directory || !exit_status)
            throw std::runtime_error("Invalid ARM64 launch configuration");

        megler::arm64::CoreOptions options;
        options.core = launch->core_path;
        options.apk = launch->apk_path;
        if (launch->splits_directory) options.splits_directory = launch->splits_directory;
        if (launch->android_root) options.android_root = launch->android_root;
        options.data_directory = launch->data_directory;
        options.initialize = true;
        options.launch = true;
        options.width = launch->width;
        options.height = launch->height;
        options.dpi = launch->density_dpi;
        options.rotation = launch->rotation;
        options.gamepad_connected = launch->gamepad_connected != 0;
        options.timeout = std::chrono::milliseconds(launch->timeout_ms);
        if (launch->log)
            options.log = [launch](std::string_view message) {
                const std::string line(message);
                launch->log(launch->user, line.c_str());
            };
        if (launch->graphics_symbol)
            options.graphics_symbol = [launch](const char* library, const char* name) {
                return launch->graphics_symbol(launch->user, library, name);
            };
        if (launch->present_pixels)
            options.present_pixels = [launch](const std::uint8_t* pixels, int width, int height, int stride) {
                launch->present_pixels(launch->user, pixels, width, height, stride);
            };
        if (launch->started)
            options.started = [launch] { launch->started(launch->user); };
        if (launch->gamepad_requested)
            options.gamepad_requested = [launch] { launch->gamepad_requested(launch->user); };
        if (launch->poll_event)
            options.poll_event = [launch](megler_arm64_event& event) { return launch->poll_event(launch->user, &event) != 0; };
        if (launch->audio_open && launch->audio_write) {
            options.audio_open = [launch](int rate) { return launch->audio_open(launch->user, rate) != 0; };
            options.audio_write = [launch](const std::int16_t* samples, int frames) {
                launch->audio_write(launch->user, samples, frames);
            };
        }
        if (launch->audio_route)
            options.audio_route = [launch](int route) { launch->audio_route(launch->user, route); };
        if (launch->keyboard_show)
            options.keyboard_show = [launch](int kind, int flags, int enter) { launch->keyboard_show(launch->user, kind, flags, enter); };
        if (launch->keyboard_hide)
            options.keyboard_hide = [launch] { launch->keyboard_hide(launch->user); };
        options.java_graphics = launch->java_graphics;
        options.native_window = launch->native_window;
        options.codec = launch->codec;
        options.media = launch->media;
        if (launch->network) options.network = *launch->network;
        *exit_status = megler::arm64::runTranslated(options).exit_status;
        return 1;
    } catch (const std::exception& failure) {
        if (error && error_capacity)
            std::snprintf(error, error_capacity, "%s", failure.what());
        return 0;
    }
}
