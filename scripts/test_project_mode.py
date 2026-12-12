"""Live check on a trusted LAN. Starts and stops the built-in monitor without writing files."""
import argparse
import base64
import getpass
import http.client
import json
import time
from urllib.parse import urlencode

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("host", help="Board IP or mDNS name, without a scheme")
parser.add_argument("user")
parser.add_argument("--file", help="Optional existing test file on backed-up media, up to 1 MiB")
args = parser.parse_args()
password = getpass.getpass("Board password: ")
auth = base64.b64encode(f"{args.user}:{password}".encode()).decode()


def request(endpoint, post=False, expected=200):
    conn = http.client.HTTPConnection(args.host, timeout=30)
    try:
        conn.request("POST" if post else "GET", "/api/" + endpoint, headers={
            "Authorization": "Basic " + auth, "X-Storage-Request": "1"})
        response = conn.getresponse()
        if response.status != expected:
            raise RuntimeError(f"{endpoint} returned {response.status}, expected {expected}")
        data = response.read(1048577)
        if len(data) > 1048576:
            raise RuntimeError("Select a smaller test file")
        if post or endpoint.startswith("download?"):
            return data
        return json.loads(data)
    finally:
        conn.close()


stats = request("stats")
if stats["login"] != args.user or stats["guest"] or request("project")["mode"] != "storage":
    raise SystemExit("Use a signed-in board in storage mode")
if args.file and not stats["mounted"]:
    raise SystemExit("Test volume absent")
request("project?action=start", True)
try:
    time.sleep(1.2)
    first = request("project")
    assert first["mode"] == "integrated"
    request("project?action=start", True, 409)
    if args.file:
        query = urlencode({"path": args.file})
        request("project?action=read&" + query, True)
        data = request("download?" + query)
        checksum = 2166136261
        for value in data[:512]:
            checksum = ((checksum ^ value) * 16777619) & 0xffffffff
        for _ in range(10):
            if f"FNV-1a {checksum:08x}" in request("project")["log"]:
                break
            time.sleep(0.3)
        else:
            raise RuntimeError("Project read did not match the download")
    time.sleep(1.2)
    assert request("project")["ticks"] > first["ticks"]
    assert request("stats")["slot"] == stats["slot"]
finally:
    request("project?action=stop", True)
time.sleep(0.5)
assert request("project")["mode"] == "storage"
print("PASS project lifecycle and shared file read" if args.file else "PASS project lifecycle")
