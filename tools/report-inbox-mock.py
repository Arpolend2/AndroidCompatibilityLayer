#!/usr/bin/env python3
"""A GitHub of the tests' own, for the compatibility reports' sender (app/Megler/shell/ReportQueue.cpp; mg_report_tests,
which tools/build-tests.sh win and tools/report-test.sh run against this). No real GitHub is ever asked.

    python tools/report-inbox-mock.py --ready FILE --token TOKEN [--repo OWNER/NAME] [--bot LOGIN] [--log FILE]

It answers the few calls of GitHub's REST API the sender makes, for the one repository --repo (megler-reports/inbox):

- POST /repos/R/issues {title, body}: an issue made by --bot, 201 with its number;
- POST /repos/R/issues/N/comments {body}: a comment, 201; 404 for an issue that is not there (or was deleted);
- GET /repos/R/issues?state=all&creator=LOGIN&per_page=..: the issues that login made, the newest first;
- GET /repos/R/issues/N/comments?per_page=..&page=..: its comments, the oldest first.

Every call must carry "Authorization: Bearer TOKEN" (401 "Bad credentials" otherwise), "Accept: application/vnd.github+json"
and a User-Agent (403 otherwise, as GitHub refuses a request without one).

The tests steer it through calls of their own:
- POST /__mock/plan [{"call": "create"|"comment"|"list-issues"|"list-comments", "fault": F, ...}, ...]: the next calls of
  each kind answered so, in turn (calls of a kind with no fault left are answered as GitHub would). F is
    "status": answer with that status ("status": 500, 429, 403, 401...), with "headers" and "message" as given;
    "drop-before": the connection closed with no answer and nothing done;
    "drop-after": what was asked done, then the connection closed with no answer (a response lost on the way);
    "slow": what was asked done, the answer sent after "seconds" (past the client's timeout);
- POST /__mock/delete {"number": N}: the issue deleted, as the inbox's worker deletes one;
- POST /__mock/now {"now": SECONDS}: the time issues are made at (their created_at), as the tests' clock has it;
- POST /__mock/reset: no issues, no plan;
- GET /__mock/state: every issue, with its comments, and the count of each kind of call.

It listens on 127.0.0.1 alone, on a port of its own choosing, and writes "http://127.0.0.1:<port>" to --ready once it
listens. --log has a line for each request: method, path, status, and whether the token was the one expected (never it).
"""

import argparse
import http.server
import json
import os
import socket
import sys
import threading
import time
import urllib.parse


class Inbox:
    def __init__(self, args):
        self.args = args
        self.lock = threading.Lock()
        self.reset()

    def reset(self):
        self.clock = None
        self.issues = {}
        self.next_number = 1
        self.next_comment = 1000
        self.plan = []
        self.calls = {}

    def take_fault(self, call):
        for i, entry in enumerate(self.plan):
            if entry.get("call") == call:
                return self.plan.pop(i)
        return None


class Handler(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    server_version = "GitHubMock/1"

    def log_message(self, fmt, *args):
        pass

    def note(self, status, extra=""):
        if self.server.inbox.args.log:
            with open(self.server.inbox.args.log, "a", encoding="utf-8") as f:
                f.write("%s %s %s%s\n" % (self.command, self.path, status, extra))

    def body(self):
        n = int(self.headers.get("Content-Length") or 0)
        data = self.rfile.read(n) if n else b""
        return json.loads(data.decode("utf-8")) if data else None

    def answer(self, status, obj, headers=None):
        data = json.dumps(obj).encode("utf-8")
        self.send_response(status)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(data)))
        for k, v in (headers or {}).items():
            self.send_header(k, str(v))
        self.end_headers()
        self.wfile.write(data)
        self.note(status)

    def drop(self, why):
        self.note("dropped", " (" + why + ")")
        self.close_connection = True
        try:
            self.wfile.flush()
            self.connection.shutdown(socket.SHUT_RDWR)
        except OSError:
            pass

    def mock(self, parsed):
        inbox = self.server.inbox
        with inbox.lock:
            if parsed.path == "/__mock/reset":
                self.body()
                inbox.reset()
                return self.answer(200, {"ok": True})
            if parsed.path == "/__mock/plan":
                inbox.plan.extend(self.body() or [])
                return self.answer(200, {"ok": True, "plan": len(inbox.plan)})
            if parsed.path == "/__mock/now":
                inbox.clock = (self.body() or {}).get("now")
                return self.answer(200, {"ok": True})
            if parsed.path == "/__mock/delete":
                number = int((self.body() or {}).get("number", 0))
                if number in inbox.issues:
                    inbox.issues[number]["deleted"] = True
                return self.answer(200, {"ok": True})
            if parsed.path == "/__mock/state":
                return self.answer(200, {"issues": [inbox.issues[k] for k in sorted(inbox.issues)], "calls": inbox.calls,
                                         "plan": len(inbox.plan)})
        return self.answer(404, {"message": "Not Found"})

    def handle_call(self):
        inbox = self.server.inbox
        args = inbox.args
        parsed = urllib.parse.urlparse(self.path)
        if parsed.path.startswith("/__mock/"):
            return self.mock(parsed)
        payload = self.body() if self.command == "POST" else None
        token_ok = self.headers.get("Authorization") == "Bearer " + args.token
        if not self.headers.get("User-Agent"):
            return self.answer(403, {"message": "Request forbidden by administrative rules. Please make sure your request has a User-Agent header"})
        if not token_ok:
            self.note(401, " (token: not the one expected)")
            return self.answer(401, {"message": "Bad credentials"})
        if self.headers.get("Accept") != "application/vnd.github+json":
            return self.answer(415, {"message": "Accept is not application/vnd.github+json"})
        base = "/repos/" + args.repo + "/issues"
        parts = parsed.path[len(base):].strip("/").split("/") if parsed.path.startswith(base) else None
        if parts is None:
            return self.answer(404, {"message": "Not Found"})
        if parts == [""] and self.command == "POST":
            call = "create"
        elif parts == [""] and self.command == "GET":
            call = "list-issues"
        elif len(parts) == 2 and parts[1] == "comments" and self.command == "POST":
            call = "comment"
        elif len(parts) == 2 and parts[1] == "comments" and self.command == "GET":
            call = "list-comments"
        else:
            return self.answer(404, {"message": "Not Found"})
        with inbox.lock:
            inbox.calls[call] = inbox.calls.get(call, 0) + 1
            fault = inbox.take_fault(call)
        kind = fault.get("fault") if fault else None
        if kind == "status":
            return self.answer(int(fault["status"]), {"message": fault.get("message", "a fault of the plan")}, fault.get("headers"))
        if kind == "drop-before":
            return self.drop("nothing done")
        with inbox.lock:
            status, obj = self.do(call, parts, parsed, payload)
        if kind == "drop-after":
            return self.drop("done, the answer lost")
        if kind == "slow":
            time.sleep(float(fault.get("seconds", 5)))
        try:
            self.answer(status, obj)
        except OSError:
            self.note("unsent", " (the client had gone)")

    def do(self, call, parts, parsed, payload):
        inbox = self.server.inbox
        args = inbox.args
        query = urllib.parse.parse_qs(parsed.query)
        if call == "create":
            if not payload or not payload.get("title"):
                return 422, {"message": "Validation Failed"}
            number = inbox.next_number
            inbox.next_number += 1
            at = inbox.clock if inbox.clock is not None else time.time()
            inbox.issues[number] = {"number": number, "title": payload["title"], "body": payload.get("body", ""),
                                    "user": {"login": args.bot}, "comments": [], "deleted": False,
                                    "created_at": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime(at))}
            issue = dict(inbox.issues[number])
            issue.pop("comments")
            return 201, issue
        if call == "list-issues":
            creator = (query.get("creator") or [""])[0]
            listed = [dict(i) for k, i in sorted(inbox.issues.items(), reverse=True)
                      if not i["deleted"] and (not creator or i["user"]["login"] == creator)]
            for i in listed:
                i["comments"] = len(i["comments"])
            return 200, listed[:int((query.get("per_page") or ["30"])[0])]
        number = int(parts[0]) if parts[0].isdigit() else 0
        issue = inbox.issues.get(number)
        if issue is None or issue["deleted"]:
            return 404, {"message": "Not Found"}
        if call == "comment":
            if not payload or "body" not in payload:
                return 422, {"message": "Validation Failed"}
            if len(payload["body"]) > 65536:
                return 422, {"message": "Body is too long (maximum is 65536 characters)"}
            comment = {"id": inbox.next_comment, "body": payload["body"], "user": {"login": args.bot}}
            inbox.next_comment += 1
            issue["comments"].append(comment)
            return 201, comment
        per_page = int((query.get("per_page") or ["30"])[0])
        page = int((query.get("page") or ["1"])[0])
        return 200, issue["comments"][(page - 1) * per_page:page * per_page]

    def do_GET(self):
        self.handle_call()

    def do_POST(self):
        self.handle_call()


class Server(http.server.ThreadingHTTPServer):
    daemon_threads = True

    def handle_error(self, request, client_address):
        # (A client that went while its answer was on the way -- the plan's faults, the timeouts -- is no error here.)
        if not isinstance(sys.exc_info()[1], (ConnectionError, OSError)):
            super().handle_error(request, client_address)

    def __init__(self, inbox):
        self.inbox = inbox
        super().__init__(("127.0.0.1", 0), Handler)


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--ready", required=True)
    parser.add_argument("--token", required=True)
    parser.add_argument("--repo", default="megler-reports/inbox")
    parser.add_argument("--bot", default="megler-reports-bot")
    parser.add_argument("--log")
    args = parser.parse_args()
    server = Server(Inbox(args))
    with open(args.ready + ".part", "w") as f:
        f.write("http://127.0.0.1:%d\n" % server.server_address[1])
    os.replace(args.ready + ".part", args.ready)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    return 0


if __name__ == "__main__":
    sys.exit(main())
