#!/bin/bash
# Build the unit tests outside the source tree, run them, and report coverage.
# Usage: unit_test/run_coverage.sh [build dir]
# Exit status: 0 = all tests pass, 1 = a test failed, 2 = the build failed.
here=$(cd "$(dirname "$0")" && pwd)
build=${1:-$(mktemp -d /tmp/base_sources_ut.XXXXXX)}
mkdir -p "$build" || exit 2
build=$(cd "$build" && pwd)
jobs=$(nproc)

if ! { cmake -S "$here" -B "$build" && cmake --build "$build" -j "$jobs"; } > "$build/build.log" 2>&1; then
    grep -E 'error|Error' "$build/build.log" | head -30
    echo "Build failed, see $build/build.log"
    exit 2
fi

# Counters from an earlier run would be added to this one
find "$build" -name '*.gcda' -delete
ctest --test-dir "$build" -j "$jobs" --output-on-failure > "$build/test.log" 2>&1
result=$?

# "<executable>: <test>" for every failed test, then crashes and timeouts
awk '/Test +#[0-9]+: / { sub(/.*Test +#[0-9]+: /, ""); name = $1; if (/Timeout|Exception/) print name ": " $0 }
     /^\[  FAILED  \] test_/ && !seen[name $4]++ { print "FAILED " name ": " $4 }' "$build/test.log"
grep -E 'tests passed' "$build/test.log" | sed 's/tests passed/test executables passed/; s/tests failed/failed/'
echo
python3 "$here/coverage_report.py" "$(dirname "$here")" "$build" | tee "$build/coverage.txt"
echo
echo "Details: $build/test.log, $build/coverage.txt"
[ "$result" -eq 0 ] || exit 1
