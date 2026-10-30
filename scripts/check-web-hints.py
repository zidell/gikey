#!/usr/bin/env python3
"""Check real browser discovery; open tests/fixtures/web-hints.html first.

Usage: python3 scripts/check-web-hints.py /path/to/gikey
This uses the read-only probe, never starts/replaces the tray app or sends input.
"""
import json
import subprocess
import sys

result = subprocess.run([sys.argv[1], "--probe"], capture_output=True, text=True)
if result.returncode:
    sys.exit(result.stdout + result.stderr)
data = json.loads(result.stdout)
names = {target["name"] for target in data.get("targets", []) if target["kind"] == "click"}
required = {"Native button", "Custom click action", "ARIA button",
            "Visible child of empty parent", "Outside layout wrapper",
            "Shadow button", "Frame button", "Pagination 3"}
missing = required - names
unexpected = {"Covered button", "Disabled button"} & names
if missing or unexpected:
    sys.exit(f"FAIL: missing={sorted(missing)}, unexpected={sorted(unexpected)}; "
             "keep the web-hints fixture in the foreground")
print(f"PASS: native/custom/ARIA, overflow, offscreen-parent pagination, shadow DOM, iframe; "
      f"occluded/disabled excluded ({data['query_ms']}ms)")
