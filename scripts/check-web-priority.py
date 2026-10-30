#!/usr/bin/env python3
"""Linux: open web-hints.html or hint-latency.html, then check the real first phase.
Uses read-only KWin metadata and an isolated Gikey worker; sends no GUI input.
"""
import argparse
import json
import subprocess
import gi

gi.require_version("Gio", "2.0")
from gi.repository import Gio

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("binary")
parser.add_argument("--fixture", choices=("latency", "discovery"), default="latency")
args = parser.parse_args()
latency = args.fixture == "latency"
expected_title = "Gikey hint latency fixture" if latency else "Gikey web hint discovery"
expected = {f"Latency target {i}" for i in range(1, 49)} if latency else {
    "Native button", "Custom click action", "ARIA button", "Visible child of empty parent",
    "Outside layout wrapper", "Shadow button", "Frame button", "Pagination 3", "Clickable image"}
bus = Gio.bus_get_sync(Gio.BusType.SESSION, None)
def snapshot():
    reply = bus.call_sync("org.kde.KWin", "/Gikey", "org.gikey.Input", "Snapshot",
                          None, None, Gio.DBusCallFlags.NONE, 1000, None)
    return json.loads(reply.unpack()[0])
window = snapshot()
if not window.get("title", "").startswith(expected_title):
    raise SystemExit(f"Open {expected_title} in the foreground first")
requests = [{"window": window, "page_priority": True, "budget_ms": 4400,
             "request_id": f"priority-{i}"} for i in range(3)]
result = subprocess.run([args.binary, "--worker"],
    input="".join(json.dumps(r) + "\n" for r in requests), text=True,
    capture_output=True, timeout=20)
if result.returncode:
    raise SystemExit(result.stderr or "worker failed")
rows = [json.loads(line) for line in result.stdout.splitlines()]
rows = [r for r in rows if r.get("request_id", "").startswith("priority-")]
if len(rows) != 3:
    raise SystemExit("Missing worker reply")
for row in rows:
    names = {t["name"] for t in row.get("targets", []) if t["kind"] == "click"}
    missing = expected - names
    unexpected = {"Covered button", "Disabled button", "Passive image"} & names
    if row.get("stage") != "web" or row.get("error") or missing or unexpected:
        raise SystemExit(f"FAIL: stage={row.get('stage')}, error={row.get('error')}, "
                         f"missing={sorted(missing)}, unexpected={sorted(unexpected)}")
current = snapshot()
if any(current.get(k) != window.get(k) for k in ("id", "pid", "title", "clientBox")):
    raise SystemExit("Foreground changed during the check; results discarded")
print(f"PASS: {len(expected)} targets, web phase first, no missing/disabled/covered targets; "
      f"first/repeated query ms: {[r['query_ms'] for r in rows]}")
