#!/usr/bin/env python3
"""Summarise gcov data: line and branch coverage per file, and uncovered lines.

Usage: coverage_report.py <repository> <build dir>
Needs only gcov, which comes with gcc.
"""
import collections
import json
import os
import subprocess
import sys


def ranges(numbers):
    """[1, 2, 3, 7] -> '1-3, 7'"""
    parts = []
    for n in sorted(numbers):
        if parts and n == parts[-1][1] + 1:
            parts[-1][1] = n
        else:
            parts.append([n, n])
    return ", ".join(str(a) if a == b else f"{a}-{b}" for a, b in parts)


def percent(hit, total):
    return f"{100 * hit / total:5.1f}% ({hit}/{total})" if total else "    -"


def main():
    root, build = (os.path.realpath(p) for p in sys.argv[1:3])
    # .gcno files exist for every instrumented source, even if it never ran
    notes = [os.path.join(d, f) for d, _, fs in os.walk(build) for f in fs if f.endswith(".gcno")]
    lines = collections.defaultdict(lambda: collections.defaultdict(int))
    branches = collections.defaultdict(lambda: collections.defaultdict(int))
    for note in notes:
        out = subprocess.run(["gcov", "--json-format", "--stdout", "--branch-probabilities", note],
                             cwd=build, capture_output=True, text=True, check=True).stdout
        for doc in map(json.loads, filter(None, out.splitlines())):
            for entry in doc["files"]:
                path = os.path.realpath(os.path.join(doc["current_working_directory"], entry["file"]))
                name = os.path.relpath(path, root)
                parts = name.split(os.sep)
                if parts[0] in ("..", "third_party", "unit_test") or "test" in parts[:-1]:
                    continue
                for line in entry["lines"]:
                    number = line["line_number"]
                    lines[name][number] += line["count"]
                    for i, branch in enumerate(b for b in line["branches"] if not b["throw"]):
                        branches[name][number, i] += branch["count"]
    if not lines:
        sys.exit("No coverage data found")

    modules = collections.defaultdict(list)
    for name in lines:
        parts = name.split(os.sep)
        modules["/".join(parts[:2]) if parts[0] == "apps" else parts[0]].append(name)

    print(f"{'':<50} {'lines':<18} branches")
    total = [0] * 4
    for module in sorted(modules):
        rows = []
        for name in sorted(modules[module]):
            rows.append((name, sum(map(bool, lines[name].values())), len(lines[name]),
                         sum(map(bool, branches[name].values())), len(branches[name])))
        sums = [sum(r[i] for r in rows) for i in range(1, 5)]
        total = [a + b for a, b in zip(total, sums)]
        print(f"{module:<50} {percent(*sums[:2]):<18} {percent(*sums[2:])}")
        for name, *n in rows:
            print(f"  {name:<48} {percent(*n[:2]):<18} {percent(*n[2:])}")
    print(f"{'TOTAL':<50} {percent(*total[:2]):<18} {percent(*total[2:])}")

    print("\nUncovered lines")
    for name in sorted(lines):
        missed = [n for n, count in lines[name].items() if not count]
        if missed:
            print(f"  {name}: {ranges(missed)}")


if __name__ == "__main__":
    main()
