#!/bin/bash
# SPDX-FileCopyrightText: 2026 shreyasajj
#
# SPDX-License-Identifier: BSD-2-Clause

# Writes a Markdown summary of lint checks: one row per check, and the output
# of each failed one.
#
#   lint-summary.sh TITLE NAME OUTCOME LOG [NAME OUTCOME LOG ...] >> "$GITHUB_STEP_SUMMARY"
#
# OUTCOME is the step's outcome (success, failure, skipped or cancelled); LOG
# is the file its output went to.
set -u

title=$1
shift
details=""
echo "## $title"
echo
echo "| Check | Result |"
echo "|---|---|"

while [ $# -ge 3 ]; do
    name=$1 outcome=$2 log=$3
    shift 3

    case $outcome in
    success) result="✅ passed" ;;
    failure) result="❌ failed" ;;
    *) result="⏭️ not run" ;;
    esac

    echo "| $name | $result |"

    if [ "$outcome" = failure ] && [ -s "$log" ]; then
        # Without clang-tidy's progress lines, which would hide the problems.
        output=$(grep -Ev '^\[[0-9]+/[0-9]+\] \([0-9]+/[0-9]+\) Processing file|^[0-9]+ warnings? generated\.$' "$log")
        lines=$(printf '%s\n' "$output" | wc -l)
        details+="<details><summary>$name ($lines lines of output)</summary>"$'\n\n'
        details+='```'$'\n'"$(printf '%s\n' "$output" | head -n 300)"$'\n''```'$'\n'
        [ "$lines" -gt 300 ] && details+=$'\n'"The first 300 lines; the job log has all of them."$'\n'
        details+="</details>"$'\n\n'
    fi
done

echo

if [ -n "$details" ]; then
    echo "### Output of the failed checks"
    echo
    printf '%s' "$details"
fi
