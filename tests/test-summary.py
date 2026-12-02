#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 shreyasajj
#
# SPDX-License-Identifier: BSD-2-Clause
"""Turns the JUnit XML files of the tests into a Markdown summary.

    test-summary.py TITLE RESULTS_DIR >> "$GITHUB_STEP_SUMMARY"

One row per test program, then every failed and skipped test with its message.
A test program that crashed writes no file; tests.json in RESULTS_DIR (from
"ctest --show-only=json-v1") lists the programs that should have one."""
import glob
import json
import os
import sys
import xml.etree.ElementTree as ElementTree


def cell(text):
    return " ".join((text or "").split()).replace("|", "\\|")


def main():
    title, directory = sys.argv[1], sys.argv[2]
    files = sorted(glob.glob(os.path.join(directory, "*.xml")))
    print("## %s\n" % title)

    rows = []
    failures = []
    skips = []
    totals = [0, 0, 0]

    for path in files:
        program = os.path.splitext(os.path.basename(path))[0]

        try:
            root = ElementTree.parse(path).getroot()
        except ElementTree.ParseError as error:
            # A test that crashed leaves its file unfinished.
            rows.append("| %s | | | | crashed (%s) |" % (program, cell(str(error))))
            failures.append((program, "", "The test crashed before finishing."))
            totals[1] += 1

            continue

        passed = failed = skipped = 0

        for case in root.iter("testcase"):
            name = case.get("name", "")
            problem = case.find("failure")

            if problem is None:
                problem = case.find("error")

            if problem is not None:
                failed += 1
                failures.append((program, name, problem.get("message") or problem.text))
            elif case.find("skipped") is not None:
                skipped += 1
                skip = case.find("skipped")
                skips.append((program, name, skip.get("message") or skip.text))
            elif name not in ("initTestCase", "cleanupTestCase"):
                # Setup and cleanup aren't tests of their own unless they fail or skip.
                passed += 1

        totals[0] += passed
        totals[1] += failed
        totals[2] += skipped
        mark = "❌" if failed else ("⏭️" if not passed else "✅")
        rows.append("| %s %s | %d | %d | %d | %ss |"
                    % (mark, program, passed, failed, skipped, root.get("time", "")))

    try:
        with open(os.path.join(directory, "tests.json")) as listing:
            expected = [test["name"] for test in json.load(listing)["tests"]]
    except (OSError, ValueError, KeyError):
        expected = []

    written = {os.path.splitext(os.path.basename(path))[0] for path in files}

    for program in expected:
        if program not in written:
            rows.append("| ❌ %s | | | | no results |" % program)
            failures.append((program, "", "No results: the test crashed or did not run."))
            totals[1] += 1

    print("%d passed, %d failed, %d skipped\n" % tuple(totals))
    print("| Test | Passed | Failed | Skipped | Time |")
    print("|---|---:|---:|---:|---:|")
    print("\n".join(rows))

    for heading, entries in (("Failed", failures), ("Skipped", skips)):
        if entries:
            print("\n### %s\n" % heading)

            for program, name, message in entries:
                where = "**%s** `%s`" % (program, name) if name else "**%s**" % program
                print("- %s: %s" % (where, cell(message)))

    print()


main()
