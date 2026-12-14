#!/usr/bin/env python3
"""Turns the CI step logs (build/logs/*.log) into GitHub annotations, so build and test
errors can be read from the run page or the public check-runs API without opening the
raw logs. GitHub keeps at most 10 error annotations per step, so errors are grouped:
one annotation with every distinct error line, then one with the tail of each failed log.

Usage: STEPS_JSON='${{ toJSON(steps) }}' ci_report.py <logs dir>
"""
import json
import os
import pathlib
import re
import sys

ERROR = re.compile(r"(\berror: |\bfatal error\b|^FAIL |\*\* (BUILD|TEST|ARCHIVE) FAILED \*\*|"
                   r"Test Case .* failed|: failed - |CMake Error|No such file or directory|"
                   r"Segmentation fault|Abort trap|could not|hash did not match)")
NOISE = re.compile(r"(error: 0|0 failures|warning: )")
MAX_MESSAGE = 60000


def escape(text):
    return text.replace("%", "%25").replace("\r", "%0D").replace("\n", "%0A")


def annotate(title, lines):
    body = "\n".join(lines)
    if len(body) > MAX_MESSAGE:
        body = body[:MAX_MESSAGE] + "\n[cut]"
    print(f"::error title={escape(title).replace(':', '%3A').replace(',', '%2C')}::{escape(body)}")


def main():
    logs = pathlib.Path(sys.argv[1])
    steps = json.loads(os.environ.get("STEPS_JSON") or "{}")
    failed = [name for name, s in steps.items() if s.get("outcome") == "failure"]
    if not failed:
        print("::notice title=CI::All steps succeeded")
        return
    print("Failed steps:", ", ".join(failed))

    errors, seen = [], set()
    files = sorted(logs.glob("*.log"))
    for f in files:
        for line in f.read_text(errors="replace").splitlines():
            line = line.rstrip()
            if ERROR.search(line) and not NOISE.search(line):
                key = re.sub(r"/Users/runner/work/[^/]+/[^/]+/", "", line)
                if key not in seen:
                    seen.add(key)
                    errors.append(f"[{f.stem}] {key[:400]}")
    annotate(f"Failed steps: {', '.join(failed)}; {len(errors)} distinct error lines",
             errors[:400] or ["(no error lines matched; see the log tails)"])

    count = 1
    for f in files:
        step = f.stem.split("-", 1)[-1]
        if step not in failed or count >= 10:
            continue
        tail = f.read_text(errors="replace").splitlines()[-120:]
        annotate(f"Tail of {f.name}", [re.sub(r"/Users/runner/work/[^/]+/[^/]+/", "", l)[:400] for l in tail])
        count += 1


if __name__ == "__main__":
    main()
