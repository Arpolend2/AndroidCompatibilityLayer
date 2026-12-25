r"""Installs Touch Tool (build/touch-tool/TouchTool_arm.appx) on the phone through its Device Portal and starts it.
    python tools/touch-tool/install.py
The phone is tools/phone.py's target (MEGLER_PHONE_NAME / MEGLER_PHONE_IP override it)."""
import base64, json, os, sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import phone  # noqa: E402

phone.PACKAGE_PREFIX = "TouchTool_"
APPX = os.path.join(ROOT, "build", "touch-tool", "TouchTool_arm.appx")

rc = phone.install_through_portal(APPX)
p = phone.package(required=False)
if not p:
    sys.exit("Touch Tool is not on the phone")
print("installed:", p["PackageFullName"], "(install step returned", rc, ")")
b64 = lambda s: base64.b64encode(s.encode("utf-8")).decode("ascii")
phone.post("/api/taskmanager/app", appid=b64(p.get("PackageRelativeId") or "App"), package=b64(p["PackageFullName"]))
print("launched")
