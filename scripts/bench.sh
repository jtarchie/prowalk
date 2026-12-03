#!/bin/sh
# usage: scripts/bench.sh [git-ref [bench-regex]] — packages run with -p 1, since together they fight for cores and frames swing ±40%
set -eu
ref=${1:-}
pat=${2:-.}
count=${COUNT:-6}
out=$(mktemp -d)
run() { (cd "$1" && go test ./game ./world -p 1 -run '^$' -bench "$pat" -benchmem -count "$count") >"$2"; }

run . "$out/new.txt"
if [ -z "$ref" ]; then
	cat "$out/new.txt"
	exit
fi
git worktree add -q --detach "$out/base" "$ref"
trap 'git worktree remove --force "$out/base"' EXIT
# the base may predate a benchmark, so both sides run this tree's benchmark files
cp game/bench_test.go "$out/base/game/" 2>/dev/null || true
cp world/bench_test.go "$out/base/world/" 2>/dev/null || true
run "$out/base" "$out/old.txt"
if command -v benchstat >/dev/null || [ -x "$(go env GOPATH)/bin/benchstat" ]; then
	PATH="$PATH:$(go env GOPATH)/bin" benchstat "$out/old.txt" "$out/new.txt"
else
	echo "install benchstat for a comparison: go install golang.org/x/perf/cmd/benchstat@latest"
	echo "raw results in $out"
fi
