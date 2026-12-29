#!/usr/bin/env bash
set -eu
cd "$(dirname "$0")"
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
src="$(cd ../../mumble/src/mumble && pwd)"
build() { g++ -O2 -std=c++20 -I"$src" "$@"; }
build room_test.cpp $(pkg-config --cflags --libs Qt6Widgets) -o "$out/room"
QT_QPA_PLATFORM=offscreen "$out/room"
g++ -O2 -std=c++20 -Ibase -DBASELINE churn.cpp -o "$out/base"
"$out/base"
for t in churn eight; do build "$t.cpp" -o "$out/$t"; "$out/$t"; done
build stress.cpp -fsanitize=address,undefined -fno-omit-frame-pointer -o "$out/stress"
"$out/stress"
if [ "$#" = 2 ]; then
 build compare.cpp "$src/AudioPreprocessor.cpp" $(pkg-config --cflags --libs speexdsp) -o "$out/compare"
 "$out/compare" "$@" >"$out/results.csv"
 build dup.cpp -lopus -o "$out/dup"
 "$out/dup" "$@"
 g++ -O2 -std=c++20 -Ibase opus_churn.cpp -lopus -o "$out/r7"
 build opus_churn.cpp -lopus -o "$out/r8"
 "$out/r7" "$@" >"$out/R7.csv"
 "$out/r8" "$@" >"$out/R8.csv"
 cp stats.py opus_stats.py "$out"
 (cd "$out";python3 stats.py;python3 opus_stats.py)
fi
