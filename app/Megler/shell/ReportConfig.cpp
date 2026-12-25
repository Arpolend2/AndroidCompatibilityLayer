#include "pch.h"

#include "shell/ReportConfig.h"

// (Written by tools/report-config.py into the build's own folder; a build without it has no token and no key.)
#if defined(__has_include)
#if __has_include("ReportBuild.h")
#include "ReportBuild.h"
#endif
#endif

#ifndef MEGLER_REPORT_KEY_NAME
#define MEGLER_REPORT_KEY_NAME ""
#define MEGLER_REPORT_PUBLIC_KEY ""
#define MEGLER_REPORT_TOKEN_LENGTH 0
#define MEGLER_REPORT_TOKEN_MASK {0}
#define MEGLER_REPORT_TOKEN_BYTES {0}
#endif
#ifndef MEGLER_REPORT_API
#define MEGLER_REPORT_API "https://api.github.com"
#endif
#ifndef MEGLER_REPORT_REPO
#define MEGLER_REPORT_REPO "megler-reports/inbox"
#endif
#ifndef MEGLER_REPORT_BOT
#define MEGLER_REPORT_BOT "megler-reports-bot"
#endif

namespace megler::app::reportConfig {

std::string token() {
    static const unsigned char mask[] = MEGLER_REPORT_TOKEN_MASK;
    static const unsigned char bytes[] = MEGLER_REPORT_TOKEN_BYTES;
    std::string out;
    for (size_t i = 0; i < size_t(MEGLER_REPORT_TOKEN_LENGTH) && i < sizeof(bytes); i++) out += char(bytes[i] ^ mask[i % sizeof(mask)]);
    return out;
}

std::string api() { return MEGLER_REPORT_API; }
std::string repo() { return MEGLER_REPORT_REPO; }
std::string bot() { return MEGLER_REPORT_BOT; }
std::string keyName() { return MEGLER_REPORT_KEY_NAME; }

const reports::crypto::RsaPublic& publicKey() {
    static const reports::crypto::RsaPublic key = [] {
        reports::crypto::RsaPublic k;
        std::string der, error;
        if (reports::crypto::pemToDer(MEGLER_REPORT_PUBLIC_KEY, "PUBLIC KEY", der)) reports::crypto::parsePublicKey(der, k, error);
        return k;
    }();
    return key;
}

} // namespace megler::app::reportConfig
