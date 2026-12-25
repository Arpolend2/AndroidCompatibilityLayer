#!/usr/bin/env python3
"""What Megler's reports code made, checked the worker's way, with Python's own JSON and the cryptography package
(docs/REPORTS.md). tools/report-test.sh and tools/build-tests.sh win run it on what mg_report_tests wrote with --out.

    python tools/report-check.py CHECK_DIR FIXTURES_DIR [--worker INBOX_CHECKOUT]

- json-canonical.txt: each line read and written again as Python writes protocol v1's canonical JSON (sort_keys, compact
  separators, ensure_ascii=False, as the worker's worker/canonical.py): the same bytes, so a report Megler signs is the
  one the worker checks;
- sealed-issue.json: the issue Megler would make, taken apart independently of Megler's code: the title, the public
  header in its ```json block and nothing private in it, the parts in order, each a slice of 44000 bytes but the last,
  joined into the blob, its SHA-256 against the header's ct_sha256; the blob opened with the fixtures' TEST private key
  (u16 big-endian wrapped-key length, RSA-OAEP-SHA256, the nonce, AES-256-GCM), the ZIP read, report.json's files list
  (names, sizes, SHA-256s) held against the ZIP, the scrubbed log in it compared with the one Megler showed; report.json's
  signature verified with the device key (PKCS #1 v1.5, SHA-256 over report.json without "sig", canonical);
- with --worker (a megler-reports/inbox checkout): the same issue read by the worker's own code (its title, header and
  report checks, its assembly of the parts, its envelope, its archive); the reports made from its sample log put through
  `python -m worker check` (the app's accepted, all logs quarantined); and log-N-in.txt / log-N-out.txt, the worker's
  scrubber run on each input, which must give Megler's output byte for byte.
"""

import argparse
import base64
import hashlib
import io
import json
import os
import subprocess
import sys
import zipfile

from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import padding
from cryptography.hazmat.primitives.ciphers.aead import AESGCM

FAILED = 0
CHECKS = 0
HEADER_KEYS = {"v", "report_id", "kind", "created", "megler", "log"}


def check(ok, what):
    global FAILED, CHECKS
    CHECKS += 1
    if not ok:
        FAILED += 1
    print("  %s %s" % ("ok  " if ok else "FAIL", what))


def canonical(obj):
    """Protocol v1's canonical JSON (the worker's worker/canonical.py: RFC 8785 for what a report holds)."""
    return json.dumps(obj, sort_keys=True, separators=(",", ":"), ensure_ascii=False)


def check_json(path):
    with open(path, encoding="utf-8") as f:
        lines = [l.rstrip("\n") for l in f if l.strip()]
    for line in lines:
        again = canonical(json.loads(line))
        check(again == line, "canonical JSON: Python writes Megler's bytes: " + line[:80])


def check_issue(path, fixtures):
    with open(path, encoding="utf-8") as f:
        issue = json.load(f)
    title, body, comments = issue["title"], issue["body"], issue["comments"]
    check(title.startswith("report v1 ") and len(title) == 42, "the title: " + title)
    open_, close = "```json\n", "\n```"
    check(body.startswith(open_) and body.endswith(close), "the body is one ```json block")
    header = json.loads(body[len(open_):-len(close)])
    check(set(header) == HEADER_KEYS and set(header["megler"]) == {"version", "arch"} and set(header["log"]) == {"enc", "parts", "ct_sha256"},
          "the body is the public header alone: " + ", ".join(sorted(header)))
    check(canonical(header) == body[len(open_):-len(close)], "... in its canonical form")
    report_id = header["report_id"]
    check(title == "report v1 " + report_id, "the title's report_id is the header's")
    log = header["log"]
    n = len(comments)
    check(log["parts"] == n and all(len(c) <= 60000 for c in comments), "%d parts, each comment of 60000 characters at most" % n)
    blob = b""
    for i, c in enumerate(comments):
        head = "part %d/%d\n" % (i + 1, n)
        check(c.startswith(head), "part %d says so" % (i + 1))
        piece = base64.b64decode(c[len(head):], validate=True)
        check(i == n - 1 or len(piece) == 44000, "part %d carries %d bytes (44000 but the last)" % (i + 1, len(piece)))
        blob += piece
    check(hashlib.sha256(blob).hexdigest() == log["ct_sha256"], "the blob's SHA-256 is ct_sha256")
    with open(os.path.join(fixtures, "keys", "TEST-ONLY-project-key.private.pem"), "rb") as f:
        key = serialization.load_pem_private_key(f.read(), password=None)
    wrapped_len = int.from_bytes(blob[:2], "big")
    wrapped = blob[2:2 + wrapped_len]
    nonce = blob[2 + wrapped_len:2 + wrapped_len + 12]
    ciphertext = blob[2 + wrapped_len + 12:]
    aes_key = key.decrypt(wrapped, padding.OAEP(mgf=padding.MGF1(algorithm=hashes.SHA256()), algorithm=hashes.SHA256(), label=None))
    check(len(aes_key) == 32 and wrapped_len == 384, "the AES key unwrapped with the TEST private key (RSA-OAEP-SHA256, 384 bytes)")
    zip_bytes = AESGCM(aes_key).decrypt(nonce, ciphertext, None)
    check(True, "AES-256-GCM opened: %d bytes of ZIP" % len(zip_bytes))
    with zipfile.ZipFile(io.BytesIO(zip_bytes)) as z:
        names = z.namelist()
        check(z.testzip() is None and names[-1] == "report.json", "the ZIP's CRCs are right, report.json last: " + ", ".join(names))
        raw = z.read("report.json")
        report = json.loads(raw)
        check(canonical(report).encode("utf-8") == raw, "report.json is canonical JSON")
        for member in ("report_id", "kind", "created"):
            check(report[member] == header[member], "report.json's %s is the header's" % member)
        check(report["megler"]["version"] == header["megler"]["version"] and report["megler"]["arch"] == header["megler"]["arch"],
              "report.json's Megler is the header's")
        listed = [e["name"] for e in report["files"]]
        check(sorted(listed) == sorted(n for n in names if n != "report.json"), "report.json lists every other file of the ZIP")
        for entry in report["files"]:
            data = z.read(entry["name"])
            check(len(data) == entry["size"] and hashlib.sha256(data).hexdigest() == entry["sha256"],
                  "report.json's size and SHA-256 of %s" % entry["name"])
        check(z.read("megler.log").decode("utf-8") == issue["scrubbed_log"], "the log in the ZIP is the scrubbed log the form showed")
    sig = base64.b64decode(report["sig"])
    unsigned = dict(report)
    del unsigned["sig"]
    pub = serialization.load_der_public_key(base64.b64decode(issue["device_pub"]))
    try:
        pub.verify(sig, canonical(unsigned).encode("utf-8"), padding.PKCS1v15(), hashes.SHA256())
        verified = True
    except Exception:
        verified = False
    check(verified, "the signature verifies over report.json without sig, canonical")
    check(report["device_key"]["pub"] == issue["device_pub"], "report.json carries the device key's public half")


def check_with_worker_code(path, fixtures, inbox):
    """The issue read by the worker's own code: its title, the header's and the report's checks, the parts put together,
    the envelope opened, the ZIP read."""
    sys.path.insert(0, inbox)
    from worker import archive, envelope, summary as wsummary  # megler-reports/inbox's worker
    with open(path, encoding="utf-8") as f:
        issue = json.load(f)
    report_id = wsummary.parse_title(issue["title"])
    header = wsummary.parse_body(issue["body"])
    try:
        wsummary.check_header(header, report_id)
        ok, why = True, ""
    except Exception as e:  # the worker's Reject
        ok, why = False, str(e)
    check(ok, "the worker's check_header takes the header " + why)
    blob = wsummary.assemble([("megler-reports-bot", c) for c in issue["comments"]], header["log"]["parts"])
    check(blob is not None and envelope.sha256_hex(blob) == header["log"]["ct_sha256"], "the worker's assemble puts the parts together")
    with open(os.path.join(fixtures, "keys", "TEST-ONLY-project-key.private.pem"), "rb") as f:
        key = envelope.load_private_key(f.read())
    files, report = archive.read(envelope.decrypt(blob, key), header["kind"])
    check("megler.log" in files, "the worker's envelope and archive open it: " + ", ".join(sorted(files)))
    try:
        wsummary.check_report(report, header)
        ok, why = True, ""
    except Exception as e:
        ok, why = False, str(e)
    check(ok, "the worker's check_report takes report.json " + why)


def check_end_to_end(check_dir, inbox):
    """The reports made from the inbox's sample log, through the worker's own `python -m worker check`: the app's (signed by
    the TEST device key, its attestation the fixture's) accepted, all logs (no key) quarantined."""
    fixtures = os.path.join(inbox, "shared", "fixtures")
    for name, want in (("e2e-app", "accepted"), ("e2e-all", "quarantined")):
        folder = os.path.join(check_dir, name)
        if not os.path.isdir(folder):
            check(False, name + " was written")
            continue
        run = subprocess.run([sys.executable, "-m", "worker", "check", folder,
                              "--key", os.path.join(fixtures, "keys", "TEST-ONLY-project-key.private.pem"),
                              "--trust", os.path.join(fixtures, "trust"), "--maps", os.path.join(fixtures, "maps")],
                             cwd=inbox, capture_output=True, text=True, encoding="utf-8")
        said = (run.stdout + run.stderr).strip()
        first = said.splitlines()[0] if said else ""
        ok = run.returncode == 0 and want in first
        if not ok:
            print("    " + said.replace("\n", "\n    ")[:3000])
        check(ok, "%s: the worker says \"%s\" (%s wanted)" % (name, first[:160], want))


def check_log_verdicts(check_dir, inbox):
    """Megler's verdicts on real logs (shell/ReportLogCheck.cpp) against the worker's own (worker/logcheck.py): the same
    logs taken and refused, the same header read."""
    path = os.path.join(check_dir, "log-checks.txt")
    if not os.path.exists(path):
        return
    sys.path.insert(0, inbox)
    from worker import archive, logcheck  # megler-reports/inbox's worker
    agree = 0
    total = 0
    with open(path, encoding="utf-8") as f:
        rows = [line.rstrip("\n").split("\t") for line in f if line.strip()]
    for log, problem, header in rows:
        with open(log, "rb") as f:
            text, _ = archive.text_of(f.read())
        try:
            logcheck.check_timestamps(os.path.basename(log), text)
            h = logcheck.header_of(os.path.basename(log), text)
            worker_ok, worker_header = True, " ".join((h.version, h.arch, h.family, h.os_version))
        except Exception as e:  # the worker's Reject
            worker_ok, worker_header = False, str(e)
        total += 1
        same = worker_ok == (problem == "") and (not worker_ok or worker_header == header)
        if same:
            agree += 1
        else:
            print("    %s: Megler says %r (%s), the worker %s" % (log, problem, header, worker_header))
    check(agree == total, "Megler's log checks agree with the worker's on %d of %d real logs" % (agree, total))


def check_worker(check_dir, inbox):
    sys.path.insert(0, inbox)
    from worker import scrub  # the inbox's own scrubber (megler-reports/inbox, worker/scrub.py)
    s = scrub.Scrubber(os.path.join(inbox, "shared", "scrub-rules.json"))
    n = 0
    while os.path.exists(os.path.join(check_dir, "log-%d-in.txt" % n)):
        with open(os.path.join(check_dir, "log-%d-in.txt" % n), "rb") as f:
            text = scrub.decode_log(f.read())
        with open(os.path.join(check_dir, "log-%d-out.txt" % n), "rb") as f:
            megler = f.read().decode("utf-8", errors="replace")
        worker, counts = s.scrub(text)
        same = worker == megler
        if not same:
            wl, ml = worker.split("\n"), megler.split("\n")
            for i, (a, b) in enumerate(zip(wl, ml)):
                if a != b:
                    print("    line %d:\n      worker: %s\n      Megler: %s" % (i + 1, a[:300], b[:300]))
                    break
        check(same, "log %d: the worker's scrubber gives Megler's result (%d lines, %s)" %
              (n, text.count("\n"), ", ".join("%s %d" % kv for kv in sorted(counts.items())) or "nothing removed"))
        n += 1


def main():
    # (A console of another code page prints what the logs hold all the same.)
    try:
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    except (AttributeError, ValueError):
        pass
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("check_dir")
    parser.add_argument("fixtures")
    parser.add_argument("--worker")
    args = parser.parse_args()
    print("what Megler made, checked with Python (tools/report-check.py)")
    if os.path.exists(os.path.join(args.check_dir, "json-canonical.txt")):
        check_json(os.path.join(args.check_dir, "json-canonical.txt"))
    else:
        check(False, "json-canonical.txt was written")
    issue = os.path.join(args.check_dir, "sealed-issue.json")
    if os.path.exists(issue):
        check_issue(issue, args.fixtures)
    else:
        check(False, "sealed-issue.json was written (the fixtures' TEST key there?)")
    if args.worker:
        if os.path.exists(issue):
            check_with_worker_code(issue, args.fixtures, args.worker)
        check_end_to_end(args.check_dir, args.worker)
        check_log_verdicts(args.check_dir, args.worker)
        check_worker(args.check_dir, args.worker)
    print("report-check: %d checks, %d failed" % (CHECKS, FAILED))
    return 1 if FAILED else 0


if __name__ == "__main__":
    sys.exit(main())
