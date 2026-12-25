// A compatibility report put together as protocol v1 has it (megler-reports/inbox's shared/protocol-v1.md; docs/REPORTS.md):
// the logs scrubbed (shell/ReportScrub.h) into files of their own, which the form shows as they will go, cut to fit the
// parts first; report.json, the report itself, listing them (shell/ReportFacts.h) and signed by the device key over its
// canonical form without "sig"; a ZIP of the logs and report.json, encrypted (AES-256-GCM, the key wrapped with
// RSA-OAEP-SHA256 under the project's public key: shell/ReportCrypto.h) into the blob,
//     u16 big-endian length of the wrapped key (384) || the wrapped key || the 12-byte nonce || the ciphertext || the tag
// cut into slices of 44000 bytes, each the base64 of a comment "part i/N"; and the public header made from the blob, the
// issue's body: the title "report v1 <report_id>", the header's canonical JSON in one ```json block, the parts. Nothing of
// the phone, the app or the person is public: it all travels encrypted.
#pragma once

#include "shell/ReportCrypto.h"
#include "shell/ReportJson.h"
#include "shell/ReportQueue.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace megler::app::reports {

/// Protocol v1's numbers (the worker's worker/config.py).
namespace v1 {
constexpr const char* encryption = "rsa3072-oaep-sha256+aes256-gcm";
/// The ciphertext's bytes a part carries: every part but the last exactly this many.
constexpr size_t sliceBytes = 44000;
/// The most parts a report may have; more is refused (v2 may carry it in a gist).
constexpr size_t maxParts = 30;
/// The comment's characters at the most.
constexpr size_t commentMaxChars = 1000;
/// The files of an app's report at the most (report.json not counted), and of all logs'.
constexpr size_t maxFilesApp = 16, maxFilesAll = 400;
/// One file of the ZIP, unpacked, at the most; all of them.
constexpr uint64_t maxFile = 16ull << 20, maxTotal = 48ull << 20;
/// The packages of an "all" report.
constexpr size_t maxAllPackages = 64;
} // namespace v1

/// A log to go: read from `path`, or the text given; `name` is its name in the ZIP ("megler.log",
/// "MeglerApp.x/megler.log": zipName makes one of any).
struct LogInput {
    std::string name;
    std::wstring path;
    std::string text;
    /// Kept whole however large (a summary); the others may lose lines to fit a report.
    bool keep = false;
};

/// A name the worker takes for a file of the ZIP: letters, digits, '.', '_' and '-', a folder at the most (none with
/// `folders` false: an app's report), ending in .log or .txt ("shared/apps/x/settings.ini" ->
/// "shared.apps.x/settings.ini.txt").
std::string zipName(const std::string& name, bool folders);

/// A log scrubbed, in a file of its own (`path`), as it is sent.
struct ScrubbedFile {
    std::string name;
    std::wstring path;
    uint64_t originalSize = 0, size = 0;
    unsigned removed = 0;      // the pieces of personal data taken out
    bool trimmed = false;      // lines left out of its middle (to fit a report, or past maxInputBytes)
    bool keep = false;
};

/// The most of one log read: its first lines (its head: Megler's header and the device, which the worker looks for) and
/// what fits of its end in 8 MB.
constexpr uint64_t maxInputBytes = 8ull << 20;
/// A log's head, kept whenever lines are left out: its first 400 lines, 256 KB at the most.
constexpr unsigned headLines = 400;
constexpr uint64_t headBytes = 256u << 10;

/// Each log scrubbed into `folder` (made), lines past maxInputBytes left out of its middle. `progress` told of the bytes read.
bool scrubLogs(const std::vector<LogInput>& logs, const std::wstring& folder, std::vector<ScrubbedFile>& out, std::string& error,
               const std::function<void(uint64_t done, uint64_t total)>& progress = {});

/// How much room report.json is given beside the logs when they are fitted to the parts: its own size at the most (its
/// attestation and signature are a few KB; protocol v1 allows 256 KB).
constexpr uint64_t reportReserve = 32u << 10;

/// The logs fitted to the parts.
struct Fitted {
    uint64_t zipBytes = 0;   // the ZIP of the logs alone, as it stands
    uint64_t blobBytes = 0;  // ... and about what its blob comes to with report.json
    size_t parts = 0;        // ... in how many parts
    bool trimmed = false;    // lines or files were left out to fit
    bool tooBig = false;     // more than maxParts with nothing left to leave out
};

/// The logs' ZIP (made at `zipPath` to be measured, and taken away) fitted to maxParts parts with reportReserve to spare.
/// Where it does not fit and `trim` is true, files not marked keep go -- the last given first, while another is left --
/// and then the middle of what is left, its head and its end kept, the cut said in a line where it was, written back so
/// that `files` are what is sent; otherwise `tooBig` is said and false returned.
bool fit(std::vector<ScrubbedFile>& files, const crypto::RsaPublic& key, const std::wstring& zipPath, bool trim, Fitted& out,
         std::string& error, size_t maxParts = v1::maxParts);

/// report.json's "files": each log as it is zipped, its name, size and SHA-256.
Json filesList(const std::vector<ScrubbedFile>& files);

/// The report sealed: the blob and its parts.
struct Sealed {
    std::string reportId;
    std::string blob;
    std::string ctSha256;      // lower-case hex of the blob's SHA-256
    uint64_t zipBytes = 0;     // the ZIP's size
    std::vector<std::string> parts; // each slice's base64
    bool tooBig = false;       // more than maxParts
};

/// The ZIP of `files` then report.json (`reportJson`, canonical, signed), made at `zipPath` (and taken away), encrypted
/// under `key` and cut into parts.
bool seal(const std::vector<ScrubbedFile>& files, const std::string& reportJson, const std::string& reportId, const crypto::RsaPublic& key,
          const std::wstring& zipPath, Sealed& out, std::string& error, size_t maxParts = v1::maxParts);

/// The bytes of ciphertext maxParts parts carry.
uint64_t maxBlobBytes(size_t maxParts = v1::maxParts);

/// A fresh report_id: 32 lower-case hex characters.
std::string newReportId();
/// "2026-12-01T14:02:33Z".
std::string utcIso(int64_t seconds);

/// The bytes the device key signs: report.json without "sig", canonical (its files list binds the logs).
std::string signedBytes(const Json& report);

/// What goes to GitHub: the title "report v1 <report_id>", the body the public header's canonical JSON in one ```json
/// block, the parts ("part i/N", a line end, the slice's base64).
Outgoing outgoing(const Json& header, const Sealed& sealed);
/// A report read back from GitHub's issue and comments (the tests', and the fixtures'): the public header out of the body,
/// the blob out of the parts in order, checked against the header's ct_sha256 and part count.
bool readBack(const std::string& title, const std::string& body, const std::vector<std::string>& comments, Json& header,
              std::string& blob, std::string& error);
/// The blob opened with the project's private key (the tests' TEST key): the ZIP.
bool openBlob(const std::string& blob, const crypto::RsaPrivate& key, std::string& zip, std::string& error);
/// One file of a ZIP (stored or deflated), by its name; false where it is not there or does not unpack.
bool zipEntry(const std::string& zip, const std::string& name, std::string& out);

} // namespace megler::app::reports
