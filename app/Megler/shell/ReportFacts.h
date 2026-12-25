// What a compatibility report says of the device, Windows, Megler and the app (docs/REPORTS.md): the facts the form shows
// and the summary carries, and the device class of the compatibility table, worked out from them as the spec has it --
// the memory, held to what the phone's Snapdragon can be in (the model, often another phone's, only where no memory is
// known); the ARM64 build of Windows 10 Mobile its own class.
#pragma once

#include "shell/ReportJson.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace megler::app::reports {

struct Facts {
    // Megler
    std::string meglerVersion;  // "0.1.0.825"
    std::string meglerArch;     // the package's processor: "ARM", "ARM64", "x64", "x86"
    std::string meglerBuild;    // "825": the version's last number
    // Windows
    std::string family;         // "Windows.Mobile", "Windows.Desktop", "Windows.Xbox"
    std::string osVersion;      // "10.0.15254.603"
    std::string osArch;         // the machine's own processor, as Windows runs: "ARM", "ARM64", "x64", "x86"
    // The device
    std::string manufacturer;   // "NOKIA", "Microsoft Corporation", "HP"
    std::string model;          // "RM-1045_1003", "Lumia 950 XL", "HP Elite x3"
    uint64_t ramBytes = 0;      // the memory Windows sees (a 2 GB phone's 1.88 GB)
    std::string gpu;            // the graphics adapter's name: "Qualcomm Adreno 330"
};

/// "Windows 10 Mobile", "Windows 10", "Windows 11" (from build 22000 on), "Xbox".
std::string osName(const Facts& f);
/// The Snapdragon a phone's Adreno belongs to, "Snapdragon 800/801" for an Adreno 330; empty for any other adapter.
std::string socFromGpu(const std::string& gpu);
/// The memory as a phone is sold with it, in MB: what Windows sees rounded up to the next half GB under 1 GB, the next GB
/// above (a 2 GB phone's 1.88 GB is 2048).
uint64_t nominalRamMb(uint64_t ramBytes);
/// The device class of the compatibility table: "T1" to "T4" for a phone of Windows 10 Mobile -- by its memory, held to
/// what its Adreno's Snapdragon can be in; by its model only where no memory is known, the model being often another
/// phone's --, "A64" for one on its ARM64 build; "pc" for desktop Windows and "xbox" for a console, which the table has
/// no column for.
std::string tierFor(const Facts& f);
/// What a class is, for the form, in Megler's language (shell/Text.h): "1 GB, Snapdragon 200-400 (Lumia 550, 640, 650...)".
std::string tierDescription(const std::string& tier);

/// What a report (report.json, protocol v1 section 4) is made of.
struct ReportInput {
    std::string reportId;
    bool allLogs = false;              // kind "all"; else "app"
    std::string created;               // "2026-12-01T14:02:33Z"
    Facts facts;
    std::string package, name, versionName; // the app's (kind "app")
    int64_t versionCode = 0;
    std::vector<std::string> packages; // the apps whose logs are in it (kind "all")
    std::string graphics;              // "ANGLE", "Mesa"; empty: none said
    std::vector<std::string> flags;
    std::string status, comment;
    Json files;                        // the logs as zipped: [{"name", "size", "sha256"}] (filesList)
    Json deviceKey;
};
/// report.json as protocol v1 has it, which travels encrypted with the logs (the worker's worker/summary.py checks every
/// member): os.name the device family the log's header says ("Windows.Mobile"), ram_mb the memory Windows sees (the
/// log's), texts without control characters and cut to their lengths, the flags as the worker takes them, an empty soc or
/// gpu left out; no "sig" (the device key signs it without one).
Json makeReport(const ReportInput& in);
/// The public header, the issue's body: what routes a report and nothing more -- v, report_id, kind, created, Megler's
/// version and processor, and the log's encryption, parts and ciphertext's SHA-256.
Json makeHeader(const Json& report, const std::string& ctSha256, size_t parts);
/// `text` with control characters (but line ends and tabs where `lines`) and DEL taken out, cut to `maxChars` characters
/// (code points) at the most.
std::string cleanText(std::string_view text, size_t maxChars, bool lines);
/// Flags as the summary may have them: lower case, [a-z0-9][a-z0-9._=:+-]*, 80 characters, each once, 32 at the most.
std::vector<std::string> cleanFlags(const std::vector<std::string>& flags);
/// Whether `name` is an Android package's name as the worker takes one.
bool packageName(const std::string& name);

} // namespace megler::app::reports
