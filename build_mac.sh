#!/bin/bash
# MOON PHASE: build on a Mac (AU + VST3 + Standalone), run the test bench, install the
# plugins for the current user and validate the AU. Run from this folder:
#     bash build_mac.sh
# Needs: Xcode Command Line Tools (xcode-select --install) and CMake (brew install cmake
# or https://cmake.org/download). JUCE 9.0.4 is downloaded automatically (~1-2 min).
set -e
cd "$(dirname "$0")"

command -v cmake >/dev/null || { echo "Нужен CMake: brew install cmake  (или https://cmake.org/download)"; exit 1; }
xcode-select -p >/dev/null 2>&1 || { echo "Нужны Xcode Command Line Tools: xcode-select --install"; exit 1; }

echo "== Сборка (universal: Apple Silicon + Intel)"
cmake -S . -B build-mac -DCMAKE_BUILD_TYPE=Release -DMOONPHASE_JUCE_DIR=/nonexistent
cmake --build build-mac --config Release -j"$(sysctl -n hw.ncpu)"

echo "== Тест-стенд"
./build-mac/MoonPhaseTests_artefacts/Release/MoonPhaseTests build-mac/snapshots | tail -3

echo "== Установка в ~/Library/Audio/Plug-Ins"
A="build-mac/MoonPhase_artefacts/Release"
COMP=~/Library/Audio/Plug-Ins/Components
VST=~/Library/Audio/Plug-Ins/VST3
mkdir -p "$COMP" "$VST"
rm -rf "$COMP/MOON PHASE.component" "$VST/MOON PHASE.vst3"
cp -R "$A/AU/MOON PHASE.component" "$COMP/"
cp -R "$A/VST3/MOON PHASE.vst3" "$VST/"
codesign --force --deep --sign - "$COMP/MOON PHASE.component"
codesign --force --deep --sign - "$VST/MOON PHASE.vst3"

echo "== Проверка AU (auval)"
killall -9 AudioComponentRegistrar 2>/dev/null || true
sleep 2
if auval -v aufx Mph1 Mnph > build-mac/auval.txt 2>&1; then
    echo "auval: PASSED"
else
    echo "auval: есть замечания, см. build-mac/auval.txt"
fi
tail -3 build-mac/auval.txt

echo
echo "Готово. Standalone: $A/Standalone/MOON PHASE.app"
echo "Откройте Logic / другую DAW и пересканируйте плагины."
