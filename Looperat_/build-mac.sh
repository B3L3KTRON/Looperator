#!/bin/bash
# Baut Looperat.app auf dem Mac (Apple Silicon + Intel, Universal Binary).
# Voraussetzungen: Xcode (App Store) oder die Command Line Tools + CMake.
set -e
cd "$(dirname "$0")"

if ! xcode-select -p >/dev/null 2>&1; then
  echo "Xcode Command Line Tools fehlen – Installation wird gestartet ..."
  xcode-select --install
  echo "Nach der Installation dieses Skript nochmal starten."
  exit 1
fi

if ! command -v cmake >/dev/null 2>&1; then
  if command -v brew >/dev/null 2>&1; then
    brew install cmake
  else
    echo "CMake fehlt. Entweder Homebrew installieren (https://brew.sh) und 'brew install cmake',"
    echo "oder CMake von https://cmake.org/download/ laden und 'Install Command Line Tools' wählen."
    exit 1
  fi
fi

echo "== Konfigurieren (lädt beim ersten Mal JUCE + Ableton Link, ~2 Minuten) =="
# Immer mit Makefiles bauen: funktioniert mit den Command Line Tools und mit vollem Xcode.
# Reste eines früheren (Xcode-)Versuchs entfernen, sonst bricht CMake ab.
if [ -f build-mac/CMakeCache.txt ] && ! grep -q "CMAKE_GENERATOR:INTERNAL=Unix Makefiles" build-mac/CMakeCache.txt; then
  rm -rf build-mac
fi
cmake -S . -B build-mac -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=Release -DLOOPERAT_BUILD_TESTS=OFF

echo "== Bauen (Release, 5–15 Minuten) =="
cmake --build build-mac --target Looperat -j "$(sysctl -n hw.ncpu)"

APP="build-mac/Looperat_artefacts/Release/Looperat.app"
mkdir -p dist
rm -rf dist/Looperat.app
cp -R "$APP" dist/
# Ad-hoc signieren, damit macOS die selbst gebaute App startet
codesign --force --deep --sign - dist/Looperat.app >/dev/null 2>&1 || true

echo ""
echo "Fertig: $(pwd)/dist/Looperat.app"
echo "Tipp: in den Programme-Ordner ziehen. Beim ersten Start Mikrofon- und Netzwerkzugriff erlauben."
open dist
