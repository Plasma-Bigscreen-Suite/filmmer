#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 shreyasajj
#
# SPDX-License-Identifier: BSD-2-Clause
"""Turns gcovr JSON summaries into a Markdown table of the code coverage of src/.

    coverage-summary.py TITLE LABEL SUMMARY.json [LABEL SUMMARY.json ...] >> "$GITHUB_STEP_SUMMARY"

Each summary comes from "gcovr --json-summary", for example one after the
component tests and one after the integration tests as well. The totals of
each come first, then the lines covered per file in each."""
import json
import sys


def percent(covered, total):
    return "%.1f%%" % (100.0 * covered / total) if total else "–"


def main():
    title = sys.argv[1]
    runs = []

    for i in range(2, len(sys.argv) - 1, 2):
        with open(sys.argv[i + 1]) as summary:
            runs.append((sys.argv[i], json.load(summary)))

    print("## %s\n" % title)
    print("| Tests | Lines | Functions | Branches |")
    print("|---|---:|---:|---:|")

    for label, data in runs:
        print("| %s | **%s** (%d of %d) | %s | %s |" % (
            label,
            percent(data["line_covered"], data["line_total"]),
            data["line_covered"], data["line_total"],
            percent(data["function_covered"], data["function_total"]),
            percent(data["branch_covered"], data["branch_total"])))

    files = sorted({f["filename"] for _, data in runs for f in data["files"]})
    print("\n<details><summary>Lines covered per file</summary>\n")
    print("| File | " + " | ".join(label for label, _ in runs) + " |")
    print("|---|" + "---:|" * len(runs))

    for name in files:
        cells = []

        for _, data in runs:
            entry = next((f for f in data["files"] if f["filename"] == name), None)
            cells.append(percent(entry["line_covered"], entry["line_total"]) if entry else "–")

        print("| %s | %s |" % (name, " | ".join(cells)))

    print("\n</details>\n")


main()
