#!/usr/bin/env python3
"""What a build of Megler sends its compatibility reports with, written into a header of the build's own (docs/REPORTS.md).

    python tools/report-config.py OUT.h

tools/build-appx.sh runs it into its object folder (never the repository), where shell/ReportConfig.cpp includes it:

- the public key reports are sealed under: app/Megler/reports/project-public.pem, the project's, once its owner has made
  it (megler-reports/inbox's tools/make-project-key.py writes megler-project-key.public.pem, which goes there); else
  app/Megler/reports/fixtures/keys/TEST-ONLY-project-key.public.pem, the inbox's TEST key, whose private half is public --
  a build with it says so on every report's form. MEGLER_REPORT_KEY=test or =project chooses; =project with no project
  key is an error;
- the bot's token: MEGLER_REPORT_TOKEN, else the first line of build/report-token.txt (untracked: /build/ is ignored);
  none, and the build's reports are not set up. It goes in masked with bytes of this run's own, so that it cannot be read
  off the program as text nor found by a scan for tokens; whoever has the package can unmask it all the same, which is why
  the token may do nothing but open issues in megler-reports/inbox, which the worker checks;
- MEGLER_REPORT_API, MEGLER_REPORT_REPO, MEGLER_REPORT_BOT where they are set (a test build against another inbox).

The header is written only when it changes; what is said of it never shows the token.
"""

import os
import secrets
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def c_string(text):
    out = []
    for line in text.splitlines():
        out.append('"' + line.replace("\\", "\\\\").replace('"', '\\"') + '\\n"')
    return "\n    ".join(out) if out else '""'


def main():
    if len(sys.argv) != 2:
        print(__doc__.strip(), file=sys.stderr)
        return 2
    out_path = sys.argv[1]
    reports = os.path.join(ROOT, "app", "Megler", "reports")
    project = os.path.join(reports, "project-public.pem")
    test = os.path.join(reports, "fixtures", "keys", "TEST-ONLY-project-key.public.pem")
    choice = os.environ.get("MEGLER_REPORT_KEY", "")
    if choice not in ("", "test", "project"):
        print("MEGLER_REPORT_KEY is test or project, not " + choice, file=sys.stderr)
        return 2
    if choice == "project" and not os.path.exists(project):
        print("MEGLER_REPORT_KEY=project, and there is no app/Megler/reports/project-public.pem (megler-reports/inbox's "
              "tools/make-project-key.py makes it)", file=sys.stderr)
        return 2
    name = choice or ("project" if os.path.exists(project) else "test")
    key_path = project if name == "project" else test
    with open(key_path, encoding="ascii") as f:
        pem = f.read()
    if "-----BEGIN PUBLIC KEY-----" not in pem:
        print(key_path + " holds no PUBLIC KEY", file=sys.stderr)
        return 2

    token = os.environ.get("MEGLER_REPORT_TOKEN", "").strip()
    where = "MEGLER_REPORT_TOKEN"
    if not token:
        path = os.path.join(ROOT, "build", "report-token.txt")
        if os.path.exists(path):
            with open(path, encoding="utf-8") as f:
                token = (f.readline() or "").strip()
            where = "build/report-token.txt"
    data = token.encode("utf-8")

    def header(mask):
        masked = bytes(b ^ mask[i % len(mask)] for i, b in enumerate(data))
        lines = [
            "// Written by tools/report-config.py for this build alone: never in the repository (docs/REPORTS.md).",
            "#pragma once",
            '#define MEGLER_REPORT_KEY_NAME "%s"' % name,
            "#define MEGLER_REPORT_PUBLIC_KEY \\\n    " + c_string(pem).replace("\n", " \\\n"),
            "#define MEGLER_REPORT_TOKEN_LENGTH %d" % len(data),
            "#define MEGLER_REPORT_TOKEN_MASK {%s}" % ", ".join("0x%02x" % b for b in mask),
            "#define MEGLER_REPORT_TOKEN_BYTES {%s}" % (", ".join("0x%02x" % b for b in masked) or "0"),
        ]
        for env, macro in (("MEGLER_REPORT_API", "MEGLER_REPORT_API"), ("MEGLER_REPORT_REPO", "MEGLER_REPORT_REPO"), ("MEGLER_REPORT_BOT", "MEGLER_REPORT_BOT")):
            if os.environ.get(env):
                lines.append('#define %s "%s"' % (macro, os.environ[env].replace("\\", "\\\\").replace('"', '\\"')))
        return "\n".join(lines) + "\n"

    # (A new mask only when what it masks changed: the header, and the object compiled from it, stay as they were.)
    old = None
    if os.path.exists(out_path):
        with open(out_path, encoding="utf-8") as f:
            old = f.read()
    text = None
    if old:
        for line in old.splitlines():
            if line.startswith("#define MEGLER_REPORT_TOKEN_MASK {"):
                mask = bytes(int(x, 16) for x in line[line.index("{") + 1:line.index("}")].split(","))
                candidate = header(mask)
                if candidate == old:
                    text = old
    if text is None:
        text = header(secrets.token_bytes(32))
    if text != old:
        with open(out_path, "w", encoding="utf-8", newline="\n") as f:
            f.write(text)
    key_said = "the project's key" if name == "project" else "the TEST key of megler-reports/inbox's fixtures (reports for trying out only)"
    print("    reports: sealed with %s; %s" % (key_said, ("a token from " + where) if data else "no token: reports are not set up in this build"))
    return 0


if __name__ == "__main__":
    sys.exit(main())
