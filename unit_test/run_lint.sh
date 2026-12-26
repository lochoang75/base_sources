#!/bin/bash
# Report syntax, naming, bug-pattern and format problems. Never changes a file.
# Usage: unit_test/run_lint.sh [--errors-only] [output dir]
#   --errors-only: report everything, but only syntax errors give exit status 1
# Exit status: 0 = nothing found, 1 = problems found, 2 = the check could not run.
errors_only=
[ "$1" = "--errors-only" ] && { errors_only=1; shift; }
here=$(cd "$(dirname "$0")" && pwd)
root=$(dirname "$here")
out=${1:-$(mktemp -d /tmp/base_sources_lint.XXXXXX)}
mkdir -p "$out/logs" || exit 2
out=$(cd "$out" && pwd)
rm -f "$out"/logs/*
cd "$root" || exit 2

for tool in gcc g++ clang-tidy clang-format cppcheck cmake; do
    command -v "$tool" > /dev/null || { echo "$tool is not installed"; exit 2; }
done

# Only for the generated header module_config.h
cmake -S "$here" -B "$out/config" > "$out/config.log" 2>&1 || { echo "See $out/config.log"; exit 2; }

# Project code only: no third party code (readline_example.c is a GNU sample),
# and not the tester's own files
mapfile -t files < <(git ls-files -co --exclude-standard -- '*.c' '*.cpp' '*.h' |
    grep -vE '^(third_party|build|unit_test)/|/unit_[a-z_]*\.(c|cpp)$|/readline_example\.c$' |
    while read -r f; do [ -s "$f" ] && echo "$f"; done)
[ ${#files[@]} -gt 0 ] || { echo "No source files found (is this a git checkout?)"; exit 2; }
mapfile -t sources < <(printf '%s\n' "${files[@]}" | grep -v '\.h$')
mapfile -t includes < <(find "${files[@]}" -name '*.h' -printf '-I%h\n' | sort -u)
includes+=("-I$out/config/config_gen" -Iapps/readline_shell/include)
export out root
export flags="${includes[*]} -DSUPPORT_TIMER_FD_WITH_POLL=1"

check_source() {
    f=$1
    log=$out/logs/${f//\//_}
    case $f in
        *.cpp) compiler=g++ std=-std=gnu++11 strict= ;;
        *) compiler=gcc std=-std=gnu11 strict="-Wstrict-prototypes -Wold-style-definition" ;;
    esac
    # shellcheck disable=SC2086
    $compiler $std -fsyntax-only -Wall -Wextra -Wshadow -Wformat=2 $strict $flags "$f" > "$log.gcc" 2>&1
    missing=$(grep -oE 'fatal error: [^:]+: No such file' "$log.gcc")
    if [ -n "$missing" ]; then
        echo "$f (${missing#fatal error: })" > "$log.skipped"
        rm "$log.gcc"
        return
    fi
    # shellcheck disable=SC2086
    clang-tidy --quiet "$f" -- $std -Wno-everything $flags > "$log.tidy" 2> /dev/null
}
export -f check_source

jobs=$(nproc)
printf '%s\0' "${sources[@]}" | xargs -0 -P "$jobs" -I{} bash -c 'check_source "$1"' _ {} &
# shellcheck disable=SC2086
cppcheck -j "$jobs" --quiet --inline-suppr --enable=warning,performance,portability \
    --suppress=missingInclude --suppress=nullPointerOutOfMemory --suppress='*:third_party/*' --template='{file}:{line}:{column}: {severity}: {message} [{id}]' \
    $flags "${sources[@]}" > "$out/logs/all.cppcheck" 2>&1 &
clang-format --dry-run "${files[@]}" > "$out/logs/all.format" 2>&1 &
wait

# "path:line:col: severity: message", once each, with paths inside the project.
# A header is seen through many sources, hence sort -u.
collect() {
    cat "$out"/logs/*."$1" 2> /dev/null | sed "s#$root/##g; s#^\./##" |
        grep -E '^[^ :]+:[0-9]+:([0-9]+:)? (fatal error|error|warning|performance|portability|style):' |
        grep -v '^third_party/' | sort -u -t: -k1,1 -k2,2n -k3,3n -k4
}
collect gcc > "$out/syntax.txt"
collect tidy | grep 'readability-identifier-naming' > "$out/naming.txt"
collect tidy | grep -v 'readability-identifier-naming' > "$out/bugs.txt"
collect cppcheck > "$out/cppcheck.txt"
collect format > "$out/format.txt"
cat "$out"/logs/*.skipped > "$out/skipped.txt" 2> /dev/null

echo "Checked ${#files[@]} files"
printf '  %-28s %5d   (errors: %d)\n' "syntax (gcc)" "$(wc -l < "$out/syntax.txt")" "$(grep -c 'error:' "$out/syntax.txt")"
printf '  %-28s %5d\n' "naming (clang-tidy)" "$(wc -l < "$out/naming.txt")" \
    "bug patterns (clang-tidy)" "$(wc -l < "$out/bugs.txt")" "bug patterns (cppcheck)" "$(wc -l < "$out/cppcheck.txt")"
printf '  %-28s %5d   (in %d files)\n' "format (clang-format)" "$(wc -l < "$out/format.txt")" "$(cut -d: -f1 "$out/format.txt" | sort -u | wc -l)"
for report in syntax naming bugs cppcheck; do
    [ -s "$out/$report.txt" ] && { echo; echo "== $report"; cat "$out/$report.txt"; }
done
[ -s "$out/skipped.txt" ] && { echo; echo "== not checked, a header is missing"; cat "$out/skipped.txt"; }
echo
echo "Reports: $out/{syntax,naming,bugs,cppcheck,format}.txt"
if [ -n "$errors_only" ]; then
    ! grep -q 'error:' "$out/syntax.txt" || exit 1
    exit 0
fi
[ -z "$(cat "$out"/{syntax,naming,bugs,cppcheck,format}.txt)" ] || exit 1
