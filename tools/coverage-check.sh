#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
#
# Runs the host tests of an instrumented build tree and fails when the line
# coverage of the files under --source-dir is below --threshold percent.
# Called by the 'coverage' target in tests/CMakeLists.txt.

set -euo pipefail

build_dir=""
source_dir=""
threshold=80
gcov="gcov"

while [[ $# -gt 0 ]]; do
    case "$1" in
        --build-dir) build_dir="$2"; shift 2 ;;
        --source-dir) source_dir="$2"; shift 2 ;;
        --threshold) threshold="$2"; shift 2 ;;
        --gcov) gcov="$2"; shift 2 ;;
        *) echo "coverage-check: unknown option: $1" >&2; exit 2 ;;
    esac
done

[[ -d "$build_dir" && -d "$source_dir" ]] || {
    echo "usage: coverage-check.sh --build-dir DIR --source-dir DIR [--threshold N] [--gcov CMD]" >&2
    exit 2
}
source_dir="$(cd "$source_dir" && pwd)"

# Fresh counters, then run the tests.
find "$build_dir" -name '*.gcda' -delete
ctest --test-dir "$build_dir" --output-on-failure

gcda_files=()
while IFS= read -r f; do gcda_files+=("$f"); done < <(find "$build_dir" -name '*.gcda' | sort)
if [[ ${#gcda_files[@]} -eq 0 ]]; then
    echo "coverage: no instrumented sources under $source_dir yet, nothing to measure."
    exit 0
fi

# gcov -n prints, per source file:
#   File '/abs/path/file.cpp'
#   Lines executed:85.71% of 7
# A header can appear once per object file; keep its best result.
scratch="$(mktemp -d)"
trap 'rm -rf "$scratch"' EXIT
# shellcheck disable=SC2086  # $gcov may be a command with arguments
(cd "$scratch" && $gcov -n "${gcda_files[@]}" 2>/dev/null) | awk \
    -v root="$source_dir/" -v threshold="$threshold" '
    /^File / {
        file = $0
        sub(/^File \047/, "", file); sub(/\047$/, "", file)
        next
    }
    /^Lines executed:/ && file != "" {
        if (index(file, root) == 1) {
            split($0, parts, /[:% ]+/)    # Lines executed <pct> of <total>
            pct = parts[3]; total = parts[5]
            # A file without executable lines reads "nan% of 0"; awk would turn
            # "nan" into NaN, and a NaN sum never fails the threshold check.
            if (total + 0 > 0 && pct ~ /^[0-9.]+$/) {
                hit = int(pct * total / 100 + 0.5)
                if (!(file in totals) || hit > hits[file]) { hits[file] = hit; totals[file] = total }
            }
        }
        file = ""
    }
    END {
        n = 0
        for (f in totals) {
            n++
            sum_hit += hits[f]; sum_total += totals[f]
            printf "  %6.2f%%  %5d/%-5d  %s\n", (totals[f] ? 100 * hits[f] / totals[f] : 100), hits[f], totals[f], substr(f, length(root) + 1)
        }
        if (n == 0 || sum_total == 0) {
            print "coverage: no executable lines under " root ", nothing to measure."
            exit 0
        }
        result = 100 * sum_hit / sum_total
        printf "coverage: %.2f%% of %d lines (threshold %s%%)\n", result, sum_total, threshold
        if (result + 1e-9 < threshold) { print "coverage: FAILED, below threshold"; exit 1 }
    }'
