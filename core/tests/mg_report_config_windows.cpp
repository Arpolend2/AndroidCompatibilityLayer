// A build's reports configuration (shell/ReportConfig.cpp with the header tools/report-config.py writes) read back:
// tools/report-test.sh writes a header with a made-up token and the TEST key, compiles shell/ReportConfig.cpp against it
// into this program, and runs it with what it expects.
//
// Usage: mg_report_config_tests <the token expected> <the key's name expected> <the key's bits expected>
#include "pch.h"

#include "shell/ReportConfig.h"

#include <cstdio>
#include <cstring>

int main(int argc, char** argv) {
    using namespace megler::app;
    if (argc < 4) return 2;
    int failed = 0;
    const auto check = [&failed](bool ok, const char* what) {
        if (!ok) failed++;
        printf("  %s %s\n", ok ? "ok  " : "FAIL", what);
    };
    check(reportConfig::token() == argv[1], "the token unmasked is the one given");
    check(reportConfig::keyName() == argv[2], "the key's name");
    check(reportConfig::publicKey().bits() == unsigned(atoi(argv[3])), "the public key read from the header, its bits");
    check(reportConfig::api() == "https://api.github.com" && reportConfig::repo() == "megler-reports/inbox" &&
              reportConfig::bot() == "megler-reports-bot",
          "GitHub's API, the inbox and its bot");
    printf("report config: %d failed\n", failed);
    return failed ? 1 : 0;
}
