#include "pch.h"

#include "player/PhoneState.h"

#include "player/NetworkState.h"
#include "shell/Settings.h"
#include "shell/ShellLog.h"
#include "shell/Strings.h"

#include "megler.h"

#include <winrt/Windows.Globalization.h>
#include <winrt/Windows.Networking.Connectivity.h>
#include <winrt/Windows.System.Power.h>
#include <winrt/Windows.System.UserProfile.h>

#include <climits>

namespace megler::app::phoneState {
namespace {

using winrt::Windows::System::Power::BatteryStatus;
using winrt::Windows::System::Power::PowerManager;
using winrt::Windows::System::Power::PowerSupplyStatus;

// Android's numbers (BatteryManager.BATTERY_STATUS_*, BATTERY_PLUGGED_*).
constexpr int statusUnknown = 1, statusCharging = 2, statusDischarging = 3, statusNotCharging = 4, statusFull = 5;
constexpr int pluggedNone = 0, pluggedMains = 1, pluggedUsb = 2;

std::mutex gMutex;
bool gTold = false;
std::string gLast; // the battery as the core was last told, in the log's words
std::string gLastCellular; // and the SIM

// The SIM, from the cellular connection profile Windows keeps for it (Windows.Networking.Connectivity): the home
// operator's MCC and MNC (HomeProviderId), the profile's name for the operator's, the data class for the network's
// type, the registration for roaming. No cellular profile with a home operator: no SIM (or none Windows lets an app see).
void tellCellular() {
    using namespace winrt::Windows::Networking::Connectivity;
    megler_cellular now = {};
    std::string name, id;
    try {
        for (const auto& profile : NetworkInformation::GetConnectionProfiles()) {
            if (!profile.IsWwanConnectionProfile()) continue;
            const WwanConnectionProfileDetails details = profile.WwanConnectionProfileDetails();
            if (!details) continue;
            const std::string home = narrow(std::wstring(details.HomeProviderId()));
            if (home.empty()) continue;
            id = home;
            name = narrow(std::wstring(profile.ProfileName()));
            now.sim_ready = true;
            const uint32_t data = static_cast<uint32_t>(details.GetCurrentDataClass());
            // TelephonyManager's NETWORK_TYPE_*: LTE 13, HSPA 10, UMTS 3, EDGE 2, GPRS 1 (WwanDataClass's bits, the best one)
            now.network_type = (data & 0x20) ? 13 : (data & 0x18) ? 10 : (data & 0x4) ? 3 : (data & 0x2) ? 2 : (data & 0x1) ? 1 : 0;
            const WwanNetworkRegistrationState state = details.GetNetworkRegistrationState();
            now.roaming = state == WwanNetworkRegistrationState::Roaming || state == WwanNetworkRegistrationState::Partner;
            break;
        }
    } catch (const winrt::hresult_error& e) {
        shellLog::write(format("phone: Windows does not say the SIM (0x%08X): an app is told there is none", unsigned(e.code())));
    }
    now.operator_name = name.empty() ? nullptr : name.c_str();
    now.mcc_mnc = id.empty() ? nullptr : id.c_str();
    const std::string line = now.sim_ready ? format("a SIM, %s (%s), network type %d%s", name.c_str(), id.c_str(), now.network_type, now.roaming ? ", roaming" : "")
                                           : std::string("no SIM");
    {
        std::lock_guard<std::mutex> lock(gMutex);
        if (line == gLastCellular) return;
        gLastCellular = line;
    }
    megler_set_cellular(&now);
    shellLog::write("phone: " + line);
}

void tellBattery() {
    try {
        const BatteryStatus status = PowerManager::BatteryStatus();
        const PowerSupplyStatus supply = PowerManager::PowerSupplyStatus();
        const int percent = PowerManager::RemainingChargePercent();
        megler_battery now = {};
        now.present = status != BatteryStatus::NotPresent;
        now.level = percent < 0 ? 0 : percent > 100 ? 100 : percent;
        // (Windows does not say what the power comes from: enough of it is taken for a charger, too little for a USB port.)
        now.plugged = supply == PowerSupplyStatus::NotPresent ? pluggedNone : supply == PowerSupplyStatus::Adequate ? pluggedMains : pluggedUsb;
        now.status = status == BatteryStatus::Charging      ? statusCharging
                     : status == BatteryStatus::Discharging ? statusDischarging
                     : status == BatteryStatus::Idle        ? (now.level >= 100 ? statusFull : statusNotCharging)
                                                            : statusUnknown;
        now.voltage_mv = 0;
        now.temperature = INT_MIN;
        const std::string line = format("%d %%, %s, %s", now.level,
                                        now.status == statusCharging      ? "charging"
                                        : now.status == statusDischarging ? "discharging"
                                        : now.status == statusFull        ? "full"
                                        : now.status == statusNotCharging ? "not charging"
                                                                          : "state unknown",
                                        now.plugged == pluggedNone ? "on battery" : now.plugged == pluggedMains ? "plugged in" : "plugged in, weakly");
        {
            std::lock_guard<std::mutex> lock(gMutex);
            if (line == gLast) return;
            gLast = line;
        }
        megler_set_battery(&now);
        shellLog::write("phone: the battery is at " + line);
    } catch (const winrt::hresult_error& e) {
        std::lock_guard<std::mutex> lock(gMutex);
        if (gLast == "?") return;
        gLast = "?";
        shellLog::write(format("phone: Windows does not say how the battery is (0x%08X): an app is told it is full", unsigned(e.code())));
    }
}

/// The phone's language and region as a BCP 47 tag: its first display language's language (and script), its home region.
std::string phoneLocale() {
    using winrt::Windows::System::UserProfile::GlobalizationPreferences;
    std::string language = "en", region;
    try {
        auto languages = GlobalizationPreferences::Languages();
        if (languages.Size() > 0) language = narrow(std::wstring(languages.GetAt(0)));
        region = narrow(std::wstring(GlobalizationPreferences::HomeGeographicRegion()));
    } catch (const winrt::hresult_error&) {
    }
    // "ru-RU" -> "ru", "zh-Hant-TW" -> "zh-Hant": the language's own subtags, without the region it names.
    std::string tag;
    size_t at = 0;
    for (int part = 0; at <= language.size(); part++) {
        size_t end = language.find('-', at);
        if (end == std::string::npos) end = language.size();
        const std::string sub = language.substr(at, end - at);
        if (part == 0) tag = sub;
        else if (sub.size() == 4) tag += "-" + sub;
        at = end + 1;
    }
    const bool letters = region.size() == 2 && isalpha((unsigned char)region[0]) && isalpha((unsigned char)region[1]);
    const bool digits = region.size() == 3 && isdigit((unsigned char)region[0]);
    if (letters || digits) tag += "-" + region;
    return tag;
}

} // namespace

std::string locale() { return phoneLocale(); }

/// The language and region: as set in Settings, else the phone's. At every start: Settings may have changed it.
void tellLocale() {
    const std::string chosen = settings::get(settings::localeTag, "");
    const std::string tag = chosen.empty() ? phoneLocale() : chosen;
    megler_set_locale(tag.c_str());
    shellLog::write("phone: the language and region are " + tag + (chosen.empty() ? " (the phone's)" : " (set in Settings)"));
}

/// Every place Windows says its accent colour, in the log once: on the HP Elite x3, UISettings' Accent was #0000FF while
/// the phone's accent was lilac (2026-10-20), and which of these has the phone's is to be seen.
static void sayAccentSources() {
    static bool said = false;
    if (said) return;
    said = true;
    using winrt::Windows::UI::ViewManagement::UIColorType;
    using winrt::Windows::UI::ViewManagement::UIElementType;
    using winrt::Windows::UI::ViewManagement::UISettings;
    auto hex = [](winrt::Windows::UI::Color c) { return format("#%02X%02X%02X%02X", c.A, c.R, c.G, c.B); };
    std::string line = "phone: the accent as Windows says it:";
    try {
        UISettings ui;
        const std::pair<const char*, UIColorType> kinds[] = {
            {"Accent", UIColorType::Accent},         {"AccentLight1", UIColorType::AccentLight1}, {"AccentLight2", UIColorType::AccentLight2},
            {"AccentDark1", UIColorType::AccentDark1}, {"AccentDark2", UIColorType::AccentDark2},   {"Background", UIColorType::Background}};
        for (const auto& [name, kind] : kinds) line += std::string(" UISettings ") + name + " " + hex(ui.GetColorValue(kind)) + ",";
        line += " UIElementColor Highlight " + hex(ui.UIElementColor(UIElementType::Highlight)) + ",";
    } catch (const winrt::hresult_error& e) {
        line += format(" UISettings failed (0x%08X),", unsigned(e.code().value));
    }
    for (const wchar_t* key : {L"SystemAccentColor", L"SystemColorHighlightColor", L"SystemAccentColorLight1"}) {
        try {
            const auto value = winrt::Windows::UI::Xaml::Application::Current().Resources().Lookup(winrt::box_value(key));
            line += " XAML " + narrow(key) + " " + hex(winrt::unbox_value<winrt::Windows::UI::Color>(value)) + ",";
        } catch (const winrt::hresult_error&) {
            line += " XAML " + narrow(key) + " none,";
        }
    }
    line.pop_back();
    shellLog::write(line);
}

uint32_t accent() {
    sayAccentSources();
    try {
        const auto c = winrt::Windows::UI::ViewManagement::UISettings().GetColorValue(winrt::Windows::UI::ViewManagement::UIColorType::Accent);
        return (uint32_t(c.A) << 24) | (uint32_t(c.R) << 16) | (uint32_t(c.G) << 8) | uint32_t(c.B);
    } catch (const winrt::hresult_error&) {
        return 0xFF0063B1u; // Windows' own cobalt
    }
}

bool dark() {
    const std::string chosen = settings::get(settings::appTheme, "");
    if (chosen == "dark") return true;
    if (chosen == "light") return false;
    try {
        // Windows' theme: its background colour is black in the dark one, white in the light one.
        const auto bg = winrt::Windows::UI::ViewManagement::UISettings().GetColorValue(winrt::Windows::UI::ViewManagement::UIColorType::Background);
        return int(bg.R) + int(bg.G) + int(bg.B) < 3 * 128;
    } catch (const winrt::hresult_error&) {
        return true;
    }
}

void tellTheme() {
    const uint32_t a = accent();
    const bool night = dark();
    megler_set_theme(a, night);
    shellLog::write(format("phone: the accent colour is #%06X and apps are told the theme is %s", unsigned(a & 0xFFFFFF), night ? "dark" : "light"));
}

void tell() {
    tellLocale();
    tellTheme();
    {
        std::lock_guard<std::mutex> lock(gMutex);
        if (gTold) return;
        gTold = true;
    }
    try {
        const std::string zone = narrow(std::wstring(winrt::Windows::Globalization::Calendar().GetTimeZone()));
        megler_set_timezone(zone.c_str());
        shellLog::write("phone: the time zone is " + zone);
    } catch (const winrt::hresult_error& e) {
        shellLog::write(format("phone: Windows does not say the time zone (0x%08X): an app's clock is UTC", unsigned(e.code())));
    }
    tellBattery();
    tellCellular();
    // The network itself, for an app's ConnectivityManager: whether there is one, how far it reaches, Wi-Fi or cellular, metered.
    networkState::watch();
    try {
        winrt::Windows::Networking::Connectivity::NetworkInformation::NetworkStatusChanged([](auto&&) { tellCellular(); });
    } catch (const winrt::hresult_error& e) {
        shellLog::write(format("phone: no word of the network's changes (0x%08X): an app is told the SIM as it was at its start", unsigned(e.code())));
    }
    // The handlers are never taken off: they are wanted until the process ends. They come on threads of Windows' own.
    try {
        PowerManager::RemainingChargePercentChanged([](auto&&, auto&&) { tellBattery(); });
        PowerManager::BatteryStatusChanged([](auto&&, auto&&) { tellBattery(); });
        PowerManager::PowerSupplyStatusChanged([](auto&&, auto&&) { tellBattery(); });
    } catch (const winrt::hresult_error& e) {
        shellLog::write(format("phone: no word of the battery's changes (0x%08X): an app is told how it was at its start", unsigned(e.code())));
    }
}

} // namespace megler::app::phoneState
