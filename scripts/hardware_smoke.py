"""Test the authenticated file API and measure USB-over-HTTP on a test drive."""
import argparse
import base64
import getpass
import hashlib
import http.client
import json
import math
import os
import statistics
import time
from urllib.parse import urlencode
import uuid

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--host", default="192.168.4.1", help="Board IP on a trusted LAN")
parser.add_argument("--user", default="admin", help="Board login ID")
parser.add_argument("--format", choices=["FAT12", "FAT16", "FAT32", "exFAT", "ext4"])
parser.add_argument("--usb-id", help="Expected USB VID:PID, e.g. 090c:1000")
parser.add_argument("--samples", type=int, default=5)
parser.add_argument("--mib", type=int, default=1)
parser.add_argument("--hours", type=float, default=0, help="Repeat until this endurance duration elapses")
args = parser.parse_args()
if not 1 <= args.samples <= 10000 or not 1 <= args.mib <= 32 or not 0 <= args.hours <= 72:
    parser.error("Use 1–10000 samples, 1–32 MiB and 0–72 hours.")

password = getpass.getpass("Dashboard password: ")
authorization = "Basic " + base64.b64encode(f"{args.user}:{password}".encode()).decode()
host = args.host
generation = None


def request(method, endpoint, path=None, body=None, authenticated=True, write_header=True, expected=200,
            destination=None):
    values = {name: value for name, value in {"path": path, "destination": destination}.items()
              if value is not None}
    uri = "/api/" + endpoint + (("?" + urlencode(values)) if values else "")
    headers = {}
    if authenticated:
        headers["Authorization"] = authorization
    if method != "GET" and write_header:
        headers["X-Storage-Request"] = "1"
        if generation is not None:
            headers["X-Storage-Generation"] = str(generation)
    connection = http.client.HTTPConnection(host, timeout=190)
    try:
        connection.request(method, uri, body=body, headers=headers)
        response = connection.getresponse()
        data = response.read()
        if response.status != expected:
            raise RuntimeError(f"{method} {uri}: expected {expected}, received {response.status}")
        return data
    finally:
        connection.close()


initial = json.loads(request("GET", "stats"))
if initial.get("login") != args.user or not initial.get("writable"):
    raise SystemExit("Verify the login and enable writes over UART on a disposable test drive.")
if args.format and initial["format"] != args.format:
    raise SystemExit("Unexpected filesystem.")
if args.usb_id and initial["usbId"].lower() != args.usb_id.lower():
    raise SystemExit("Unexpected USB device.")
generation = initial["generation"]
request("GET", "stats", authenticated=False, expected=401)
request("POST", "mkdir", "/", write_header=False, expected=403)
if not initial["mounted"] or initial["flash"] != 16 * 1024 * 1024 or initial["psram"] < 7.5 * 1024 * 1024:
    raise SystemExit(f"Expected mounted media and N16R8 capabilities, received {initial}")
request("GET", "list", "/../", expected=400)

folder = "/T" + uuid.uuid4().hex[:7]
request("POST", "mkdir", folder)
uploads, downloads = [], []
start = time.monotonic()
size = args.mib * 1024 * 1024
sample = 0

try:
    while sample < args.samples or (args.hours and time.monotonic() - start < 3600 * args.hours):
        name = folder + "/payload.bin"
        renamed = folder + "/verified.bin"
        payload = os.urandom(size)
        t0 = time.monotonic()
        request("PUT", "upload", name, payload, expected=201)
        uploaded = time.monotonic() - t0
        if sample == 0:
            request("PUT", "upload", name, b"keep original", expected=409)
        t0 = time.monotonic()
        received = request("GET", "download", name)
        downloaded = time.monotonic() - t0
        if received != payload or hashlib.sha256(received).digest() != hashlib.sha256(payload).digest():
            raise RuntimeError("Round trip differs from uploaded payload.")
        request("POST", "move", name, destination=renamed)
        listing = json.loads(request("GET", "list", folder))
        if not any(item["name"].lower() == "verified.bin" and item["size"] == size for item in listing["items"]):
            raise RuntimeError("Renamed file was missing or had the wrong size.")
        request("POST", "delete", renamed)
        uploads.append(uploaded)
        downloads.append(downloaded)
        sample += 1
        if args.hours and sample % 10 == 0:
            print(f"Validated {sample} round trips, {time.monotonic() - start:.0f}s elapsed", flush=True)
finally:
    request("POST", "delete", folder)


def summarize(times):
    ordered = sorted(times)
    return {
        "count": len(times), "min_s": min(times), "median_s": statistics.median(times),
        "mean_s": statistics.mean(times), "max_s": max(times),
        "p95_s": ordered[math.ceil(.95 * len(times)) - 1],
        "p99_s": ordered[math.ceil(.99 * len(times)) - 1],
        "aggregate_MiB_s": len(times) * args.mib / sum(times),
    }


print(json.dumps({
    "bytes_per_sample": size, "validated_round_trips": sample, "errors": 0,
    "initial": initial, "final": json.loads(request("GET", "stats")),
    "upload": summarize(uploads), "download": summarize(downloads),
}, indent=2))
