#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"/..
cmake -S mumble -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_FLAGS_RELEASE="-O1 -DNDEBUG" \
 -DCMAKE_UNITY_BUILD=ON -Dserver=OFF -Doverlay=OFF -Dplugins=OFF -Dupdate=OFF -Dzeroconf=OFF \
 -Dwarnings-as-errors=OFF -Dbundled-speex=OFF -Dportaudio=OFF -Djackaudio=OFF -Doss=OFF \
 -Dspeechd=OFF -Dlto=OFF -Dtranslations=ON -Dmanual-plugin=OFF -Dstatic=OFF
cmake --build build --target mumble -j "${JOBS:-2}"
bash linux-kit/package.sh
