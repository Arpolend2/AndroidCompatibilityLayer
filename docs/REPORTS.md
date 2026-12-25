# Compatibility reports

How an Android app runs on Megler is told to the Megler project from Megler itself: a report of one app (from its page in
the Library, or from the screen Megler shows when the app ended with a fault) or of all logs (beside Save All Logs on the
Log screen), with the log as proof. No GitHub account is needed. The reports arrive as issues in
[megler-reports/inbox](https://github.com/megler-reports/inbox), where a GitHub Action (the "worker") checks, decrypts
and stores them; the owner approves them into the compatibility table at https://megler-reports.github.io/ , a column
per device class of Windows 10 Mobile's phones.

The wire format is the inbox's `shared/protocol-v1.md`; Megler and the worker both follow it. This page is Megler's side.

## What the user sees

- **Report How It Works** on an app's page (an app installed as an app of the phone's own), **Send the Log** on the end
  of an app that ended with a fault (or could not start), **Send All Logs** on the Log screen under Save All Logs.
- Each opens the form (`ui/ReportScreen.cpp`): what is sent of the device (its maker and model, its class T1-T4 or A64
  with what the class is, Windows, Megler), of the app (name, package, version), its Graphics (ANGLE or Mesa) and flags,
  the device key; the choice of how it works (Works, Works With Caveats, Partly Works, Doesn't Work: report.json's
  `works`, `caveats`, `partial`, `broken`); a comment of up to 1000 characters; the log as it will go, made ready while
  the form is open (gathered, scrubbed, fitted to the parts: how many pieces of personal data were taken out, how large it is, in how
  many parts); **View What Will Be Sent**, a page of the public header (all that is public), report.json and every line of every
  scrubbed log; and
  **Send**. Nothing leaves the device but from Send. Send is not offered until a status is chosen and the log is ready.
  A report has a log or there is none.
- Send queues it (`LocalState\reports\queue`) and the sender takes it to GitHub at once, or when the network lets it
  (also at Megler's next start). The Log screen and Settings say where the reports stand ("Reports waiting: 1. Next try
  2026-12-01 14:05 UTC: ...", "Sent: 3, the last 2026-12-01 14:02 UTC").
- Settings, **Compatibility Reports**: On or Off (Off: no form is offered and nothing is sent, not even what waits);
  **Sign With Windows Hello** (below); Send Again, Send Now, Delete Waiting Reports.
- The texts are Megler's (`shell/Text.h`, docs/I18N.md), the keys under `report.` in `app/Megler/strings/<language>.json`,
  in Megler's language: Settings' choice, else the first of Windows' preferred languages Megler has, else English.
- Reports are offered on Windows 10 Mobile only: the table is of its phones for now, and the worker takes no other
  family. On a PC the flag `reports-anywhere` (LocalState\flags) offers them all the same, to try the form and the
  sending out (the worker rejects such a report as `family`).
- A build without the bot's token (below) shows the form but says "Reports are not set up in this build" in place of
  Send. A build sealed with the TEST key says so on every form.

## What is sent

One issue in megler-reports/inbox, titled `report v1 <report_id>` (32 random hex digits), then the ciphertext in parts,
a comment each (`part i/N` and 44000 bytes in base64), a second apart. **Only routing is public**: the issue's body is
the public header, in one ```json block --

    {"created":"2026-12-01T10:00:00Z","kind":"app","log":{"ct_sha256":"<64 hex>","enc":"rsa3072-oaep-sha256+aes256-gcm","parts":1},"megler":{"arch":"ARM","version":"0.1.0.844"},"report_id":"<32 hex>","v":1}

-- and nothing of the phone, the app or the person: an issue is deleted within minutes, but GitHub's public event stream
is copied by others the moment it is made, and what it held stays public for good (protocol-v1.md section 1).

Everything else is **report.json**, inside the encrypted ZIP with the logs (`shell/ReportFacts.cpp`, makeReport): Megler's
version, processor and build, `os.name` the device family as the log's first line says it ("Windows.Mobile"), the
device's maker and model exactly as the log's `phone:` line names them and the memory Windows sees in MB, the Snapdragon
(from the Adreno's number, which the log has) and the adapter, the class, the app (package, name, version) or for all
logs the packages whose logs are in it, the Graphics, the flags (lower case, those the worker would refuse left out),
the status, the comment (scrubbed too), `files` (each log's name, size and SHA-256 as zipped), the device key, and the
signature over report.json without it (its files list binds the logs). Both are written in protocol v1's canonical JSON
(RFC 8785 for what a report holds: `shell/ReportJson.cpp`).

At Send (`shell/Report.cpp`, sealReport): report.json made and signed, the ZIP of the logs then report.json made,
encrypted with a fresh AES-256-GCM key and nonce, the key wrapped with RSA-OAEP-SHA256 under the project's RSA-3072
public key -- `u16 big-endian length (384) || wrapped key || nonce || ciphertext || tag` -- and the header made from the
blob. Windows' CNG does all of it (`shell/ReportCrypto.cpp`: BCrypt, which Windows 10 Mobile has as a PC has it). Only
the worker, which has the private key (the inbox's secret `LOG_PRIVATE_KEY`), can read a report.

- **One app's log** is its own package's: `megler.log`, `megler.prev.log`, `megler.prev2.log`, `megler-boot.txt` and
  `package.txt`, from the shared folder's copies (`<shared>\logs\<identity>`, shell/LogMirror.h), or from LocalState in
  the app's own package (its end screen). The newest first: where they do not fit the 30 parts (1320000 bytes of
  ciphertext), the older files go, then the middle of what is left -- its first 400 lines (Megler's header and the
  `phone:` line, which the worker looks for) and its end kept, a line saying how much was left out where it was. A log
  over 8 MB is read so too, its head and its last 8 MB.
- **All logs** are what Save All Logs gathers (shell/LogArchive.h, `items()`): summary.txt, a folder per package, the
  shared settings, named as the worker takes a file (`shared/apps/x/settings.ini` becomes
  `shared.apps.x/settings.ini.txt`; a hung GPU's `.bin` dumps are left out). All logs that do not fit 30 parts are
  refused, with what to do instead (one app's log, or Save All Logs and Share). An "all" report names the apps whose
  logs it holds; one without any is refused too.

## The worker's checks, asked first

The worker answers nothing in the inbox, so what it would refuse a report for is asked before Send is offered
(`shell/ReportLogCheck.cpp`, as its `worker/logcheck.py` asks it, and held against it on real logs by the tests): every
log of Megler's in a report (`megler.log`, `megler.prev*.log`) must begin with a timed line, have a time on three lines in
ten and five at the least, times that go back only over midnight or a suspension, and Megler's header among its first 20
lines. An older run's log that fails is left out; a main log that fails means no report ("The log is not whole"). The
main log's header, not the running Megler, says report.json's Megler version and processor and Windows' family and
version: an app's log may be of a Megler before this one. Its `phone:` line must be this device's, and an app's log must
open the app. A log cut to fit is looked at again.

## Scrubbing

Every file and the comment go through the inbox's rules (`shared/scrub-rules.json`, copied to
`app/Megler/reports/scrub-rules.json` and made into `shell/ReportScrubRules.h` by `tools/report-scrub-rules.py`):
e-mail addresses, account names and ids, tokens and secrets, device identifiers (IMEI, serials, android_id, advertising
ids, MAC addresses, SIM ids, Windows' system id), public IP addresses, phone numbers, Wi-Fi names, Windows user names in
paths, locations, each replaced by `[removed:<kind>]`; then the echo, a value of those kinds found once taken out
wherever else it stands in the file. The worker scrubs again with the same rules. `shell/ReportScrub.cpp` runs them with
`std::regex`, a rule over a line only where the line has what a value it removes stands by (its key word, an `@`, four
dotted numbers...): a phone's log of 8 MB has ten rules' words on a line in a hundred, and every line has its time's dots
and colons. The tests run every case and real logs with and without these prefilters and compare.

When the inbox's rules change: copy `scrub-rules.json` and `scrub-cases.json` to `app/Megler/reports/`, run
`python tools/report-scrub-rules.py`, and the tests.

## The device key

`device_key` tells the worker how sure it can be that a report comes from a real phone (`shell/ReportKey.cpp`); the
worker quarantines every report whose key it cannot verify, which the owner then looks at himself.

- **Windows Hello, attested** (`hello-attested`): Settings' Sign With Windows Hello, or Use a Windows Hello Key on the
  form, makes the key once (`KeyCredentialManager.RequestCreateAsync`: Windows Hello asks for the PIN) and keeps
  Windows' attestation of it (`GetAttestationAsync`: `u32 LE length || AttestationBuffer || u32 LE length ||
  CertificateChainBuffer`, in `LocalState\reports\hello.json` with its public key). Each report is signed with it
  (`RequestSignAsync`, RSASSA-PKCS1-v1_5 with SHA-256 over report.json without `sig`, canonical: Windows may ask for the
  PIN again) and checked against the key kept before it goes. Used only where Windows attested the key.
- **The system id** (`system-id`): elsewhere, `id_hash`, the SHA-256 of the salt `megler-reports/v1/system-id` and the
  bytes of `SystemIdentification.GetSystemIdForPublisher().Id` (from the TPM or UEFI where the device has one), so that
  one device's reports can be counted together (rate limits) and never traced to it. No signature.
- **None** where Windows gives neither.

The kinds are a list a new one joins: a TPM key of the Platform Crypto Provider's (`tpm`) could be made in an app
container, but Windows attests none for an app (the Probe's TPM step, `host/mg_tpm_probe.c`), so it would be
quarantined like the system id; it is not made.

## Sending

`shell/ReportQueue.cpp`: one folder a report in `LocalState\reports\queue`, with `report.json` (the issue and its parts),
`state.json` (the issue's number and when it was made, the parts GitHub has, the tries, the next try, the last error)
and `payload\` (the scrubbed files and what the report was made of). GitHub's REST API through Windows.Web.Http, with
`Authorization: Bearer <token>`, `Accept: application/vnd.github+json`, `X-GitHub-Api-Version: 2022-11-28` and
`User-Agent: Megler/<version>`; nothing cached, no cookies.

- No network, a server error: tried again after 1, 2, 4 ... minutes (six hours at the most), and at once on Send Now.
  A part that fails is tried twice more within the run (3 and 10 seconds on), for the inbox gives the parts 15 minutes.
- The rate limits: 429 waits for its Retry-After, 403 with `X-RateLimit-Remaining: 0` for its `X-RateLimit-Reset`, a
  secondary limit's 403 a minute.
- A request whose answer was lost (the connection dropped, no answer in 60 s, a 5xx): what it may have made is looked
  for before anything is sent again -- the issue by its title among the bot's issues, the parts among its comments -- so
  nothing is made twice.
- **A report_id is used once.** The worker deletes an issue whose parts are not all in after 15 minutes, and takes a
  report_id it has seen as a replay. So an issue whose parts could not go within 13 minutes, an issue the inbox deleted,
  and an issue that may have been made but is not found, are given up, and the report is made afresh under a new
  report_id from its payload (a new report.json, ZIP, signature and header) -- by itself where the device key asks no one, by **Send
  Again** (Log screen, Settings) where Windows Hello must sign it. A report GitHub took whole is written in
  `accepted.txt` and never sent again.
- A token GitHub refuses (401), or another refusal: the report fails, says why, and waits for Send Now.

The sender is a thread of Megler's (`shell/Report.cpp`, startSender at start, in every package): it looks 20 s after
the start, when a report is queued or Send Now pressed, and when the next try is due (every 15 minutes at the most)
while Megler runs.

## The build

- The **bot's token**: `MEGLER_REPORT_TOKEN`, else the first line of the untracked `build/report-token.txt`. A
  fine-grained token of `megler-reports-bot` that may only read and write issues of megler-reports/inbox.
  `tools/build-appx.sh` runs `tools/report-config.py`, which writes it into `ReportBuild.h` in the build's object folder
  (`auto-config`), never into the repository, masked with 32 bytes of that build's own so that it is not text in the
  program and no scan for tokens finds it. Anyone with the package can still unmask it: it can do nothing but open issues
  the worker checks and deletes.
- The **public key**: `app/Megler/reports/project-public.pem`, the project's, which its owner makes with the inbox's
  `tools/make-project-key.py` (its `megler-project-key.public.pem` goes there). Until it is there, or with
  `MEGLER_REPORT_KEY=test`, the build seals with `app/Megler/reports/fixtures/keys/TEST-ONLY-project-key.public.pem`, the
  inbox's TEST key, whose private half is public; the form says so. `MEGLER_REPORT_KEY=project` without the file fails
  the build. The build's log says which key and whether a token is in.
- `MEGLER_REPORT_API`, `MEGLER_REPORT_REPO`, `MEGLER_REPORT_BOT` point a test build elsewhere.
- **The maps**: the worker checks a crash's `Megler.exe+0x...` offsets in a report's log against the linker map of the
  package that sent it. `tools/build-appx.sh` keeps one map for each package of a version,
  `build/maps/Megler_<version>_<ARCH>.map` (`_ARM`, `_ARM64`, `_x64`, `_x86`, `_RT_ARM`, `_Xbox_x64`), with the build's
  options in the `.txt` beside it; a release's map indexes are made from them (megler-reports/inbox's
  `tools/make-map-index.py`) and kept in megler-reports/logs (docs/RELEASES.md, Publishing one).

## Tests

`tools/report-test.sh` (and `tools/build-tests.sh win`) builds `mg_report_tests.exe` from the very files Megler.exe is
built from (core/tests/mg_report_windows.cpp) and runs it against `tools/report-inbox-mock.py`, a GitHub of its own on
127.0.0.1 (no real GitHub is ever asked; the token is made up for each run), then `tools/report-check.py`:

- JSON: the canonical form, byte for byte what Python's `json.dumps(sort_keys, compact, ensure_ascii=False)` writes;
- scrubbing: every case of scrub-cases.json, each `out` scrubbed again unchanged, the prefilters changing nothing on the
  cases and on real logs (`--log FILE`), and, with `MEGLER_REPORTS_INBOX` (an inbox checkout), the worker's own
  scrubber giving Megler's output byte for byte on those logs;
- CNG: SHA-256, base64, AES-256-GCM against NIST's vector and the fixtures' known answers, RSA-OAEP, signatures;
- the class from memory and Adreno (the model only without memory; phones that say another's model), report.json's
  members as the worker checks them, the public header holding nothing else, the words in both languages;
- sealing: a report sealed under the TEST key and opened with its private half (in C++, and in Python with the
  `cryptography` package), its parts read back, logs too large trimmed (head and end kept), all logs too large refused;
  the inbox's own sample reports (fixtures report-app and report-all) read, opened and their known answers met (signed
  bytes, signature, AES-GCM, blob); and, with the inbox checkout, reports made from its sample log put through the
  worker's own `python -m worker check`: the app's, signed and attested by the TEST keys, accepted; all logs, with no
  key, quarantined;
- the queue: sent whole and never again; no network; the issue's or a part's answer lost; 502, 429, 403 rate limits;
  a part tried again within the run; parts past the 15 minutes and an issue deleted by the inbox (made afresh under a
  new report_id); Windows Hello's case waiting for Send Again; a token refused; an answer slower than the timeout; a
  second between posts;
- the worker's log checks asked first: made-up logs it refuses and takes, and real logs (`--check-log FILE`) whose
  verdicts and headers the worker's own `worker/logcheck.py` must give alike (33 of 33 logs of release 758's users);
- the build's configuration: `ReportBuild.h` with a made-up token, which is not in it as text, read back.

`app/Megler/reports/` holds Megler's copies of the inbox's `shared/`: `protocol-v1.md`, `scrub-rules.json`,
`scrub-cases.json` and the fixtures the tests use (`fixtures/`, kept byte for byte by `.gitattributes`: their keys are
TEST-ONLY and public). When the inbox's change, copy them again.

Not tested on a PC: the screens themselves, Windows Hello's dialog and its attestation (no Windows Hello here), the
system id inside a package.

## On a phone (to do)

- Settings, Compatibility Reports: On; Sign With Windows Hello on a phone with a PIN: the dialog, then whether Windows
  attested the key (`reports: a Windows Hello key made, attested by Windows` in megler.log). LocalState\reports\hello.json
  then holds the attestation the inbox asks for (protocol-v1.md section 4, "capture one real pair from a phone"): it is
  no personal data.
- An app's page, Report How It Works: the form's facts (the class right for the phone), View What Will Be Sent, Send;
  `reports: ... queued`, `... is issue #N`, `... sent whole` in megler.log; the issue and its parts in the inbox (with a
  build that has the token), gone once the worker took it.
- An app that crashes: Send the Log on its end screen, in the app's own package.
- Log screen, Send All Logs: refused with its message where the logs are too large, sent where they fit.
- Airplane mode: Send queues it, the Log screen says it waits; network back: sent within a minute or two.
