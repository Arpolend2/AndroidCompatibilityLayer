"""Runs the channel probe between two packages (app/IpcProbe, built by tools/build-ipc-probe.sh) on the phone.

    python tools/ipc-probe-phone.py [--no-install] [--wait SECONDS]

Installs MeglerIpcA and MeglerIpcB through the phone's Device Portal, starts B (which starts A out of sight through A's app
service and measures the ways between them), waits (90 s), ends both, and prints what each wrote in its LocalState\\probe.log.

--no-install: the packages are on the phone already, installed another way (the owner's rule: packages go to the phone over
MTP, not by the portal's upload); the portal then only starts B, ends both and reads their logs.
"""
import argparse
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import phone  # noqa: E402
from importlib import import_module  # noqa: E402

probe = import_module("pubcache-probe")   # its install, installed, launch and b64

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "build", "ipc-probe-phone")
NAMES = ("MeglerIpcA", "MeglerIpcB")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--no-install", action="store_true")
    ap.add_argument("--wait", type=int, default=90)
    a = ap.parse_args()
    if not a.no_install:
        for n in NAMES:
            probe.install(os.path.join(OUT, n + ".appx"))
    pkgs = {n: probe.installed(n) for n in NAMES}
    for n, p in pkgs.items():
        if not p:
            sys.exit(f"{n} is not installed")
        try:
            phone.post("/api/filesystem/apps/file", method="DELETE", knownfolderid="LocalAppData",
                       packagefullname=p["PackageFullName"], path="\\LocalState", filename="probe.log")
        except Exception:
            pass
    probe.launch(pkgs["MeglerIpcB"])
    time.sleep(a.wait)
    # A probe that runs holds its log open, and the portal answers 404 for it: both are ended first.
    for n, p in pkgs.items():
        try:
            phone.post("/api/taskmanager/app", method="DELETE", package=probe.b64(p["PackageFullName"]))
        except Exception as e:
            print(f"stop {n}: {e}")
    time.sleep(5)
    for n, p in pkgs.items():
        log = phone.read_app_file(p["PackageFullName"], "probe.log")
        print(f"\n==== {n}'s probe.log ====")
        print(log.decode("utf-8", "replace") if log else "(not there)")


if __name__ == "__main__":
    main()
