// What a build of Megler sends its compatibility reports with (docs/REPORTS.md): the public key logs are sealed under,
// the inbox and the bot's token. tools/report-config.py writes them into a header of the build's own, ReportBuild.h
// (tools/build-appx.sh, in its object folder), never into the repository:
//   the key     app/Megler/reports/project-public.pem, the project's, once its owner made it (megler-reports/inbox's
//               tools/make-project-key.py); until then, or with MEGLER_REPORT_KEY=test, reports/fixtures/keys/
//               TEST-ONLY-project-key.public.pem, the inbox's TEST key, whose private half is public: such a build's
//               reports are for trying the reports out;
//   the token   MEGLER_REPORT_TOKEN, or the untracked build/report-token.txt: a fine-grained token of the bot that may
//               only make issues in megler-reports/inbox. Kept in the program masked (not to be read off it as text, and
//               not found by a scan for tokens); anyone with the package can still unmask it, which is why it may do
//               nothing but open issues the worker checks. Without one the form says reports are not set up.
// A build without ReportBuild.h (the tests') has neither.
#pragma once

#include "shell/ReportCrypto.h"

#include <string>

namespace megler::app::reportConfig {

/// The bot's token; empty in a build without one.
std::string token();
/// GitHub's API, the inbox ("megler-reports/inbox") and its bot.
std::string api();
std::string repo();
std::string bot();
/// Which key: "project", "test", or "" for none.
std::string keyName();
/// The key reports are sealed under; no bits where the build has none.
const reports::crypto::RsaPublic& publicKey();

} // namespace megler::app::reportConfig
