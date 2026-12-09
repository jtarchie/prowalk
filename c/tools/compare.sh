#!/bin/sh
# Screenshots the Go build and the C build at the same seeds and frames and fails on any pixel difference.
set -eu
cd "$(dirname "$0")/.."
out=${OUT:-build/compare}
mkdir -p "$out"
(cd ../go && go build -o "$OLDPWD/$out/prowalk-go" . && go build -o "$OLDPWD/$out/imgdiff" ./cmd/imgdiff)
fail=0
for seed in 7 42 99; do
	for frames in 900 1800; do # past the startup card, which now lists ? help and Go's doesn't
		"$out/prowalk-go" -seed "$seed" -frames "$frames" -shot "$out/go-$seed-$frames.png" >/dev/null
		"${BUILD:-build}/shot" "$seed" "$frames" "$out/c-$seed-$frames.png" >/dev/null
		printf 'seed %-3s frames %-4s ' "$seed" "$frames"
		"$out/imgdiff" -diff "$out/diff-$seed-$frames.png" "$out/go-$seed-$frames.png" "$out/c-$seed-$frames.png" || fail=1
	done
done
exit $fail
