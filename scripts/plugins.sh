#!/usr/bin/env bash
# Build the Clipper plugins (AU + VST3) and install them where Logic Pro and
# other macOS hosts look for them. Run it again any time to update.
#
#   bash scripts/plugins.sh            # build + install AU and VST3, then validate the AU
#   bash scripts/plugins.sh --pull     # git pull the current branch first
#   bash scripts/plugins.sh --clean    # wipe native/build first (use after a JUCE bump
#                                      # or if a build behaves oddly)
#   bash scripts/plugins.sh --no-auval # skip the AU validation step
#
# Flags can be combined. Installs per-user (no sudo):
#   ~/Library/Audio/Plug-Ins/Components/Clipper.component   (AU, Logic Pro)
#   ~/Library/Audio/Plug-Ins/VST3/Clipper.vst3              (VST3, Ableton/Reaper/etc.)
#
# Quit Logic before running: a host that is open keeps the old binary loaded.
set -euo pipefail
cd "$(dirname "$0")/.."

pull=0; clean=0; auval_check=1
for arg in "$@"; do
  case "$arg" in
    --pull)     pull=1 ;;
    --clean)    clean=1 ;;
    --no-auval) auval_check=0 ;;
    -h|--help)  sed -n '2,16p' "$0"; exit 0 ;;
    *) echo "error: unknown option '$arg' (try --help)" >&2; exit 1 ;;
  esac
done

if [[ "$(uname -s)" != "Darwin" ]]; then
  echo "error: AU plugins are macOS-only; run this on your Mac" >&2
  exit 1
fi
command -v cmake >/dev/null || { echo "error: cmake not found (brew install cmake)" >&2; exit 1; }
xcode-select -p >/dev/null 2>&1 || { echo "error: Xcode command line tools missing (xcode-select --install)" >&2; exit 1; }

if pgrep -xq "Logic Pro X" || pgrep -xq "Logic Pro"; then
  echo "error: Logic Pro is running. Quit it first so it picks up the new plugin." >&2
  exit 1
fi

if (( pull )); then
  echo "==> git pull ($(git rev-parse --abbrev-ref HEAD))"
  git pull --ff-only
fi

if (( clean )); then
  echo "==> Removing native/build"
  rm -rf native/build
fi

echo "==> Configuring (first run downloads JUCE, takes a few minutes)"
cmake -S native -B native/build -DCMAKE_BUILD_TYPE=Release >/dev/null

echo "==> Building AU + VST3"
cmake --build native/build --config Release -j --target Clipper_AU Clipper_VST3

art="native/build/Clipper_artefacts/Release"
[[ -d "$art" ]] || art="native/build/Clipper_artefacts"   # single-config generators
au_src="$(find "$art" -maxdepth 3 -name 'Clipper.component' -type d | head -1)"
vst_src="$(find "$art" -maxdepth 3 -name 'Clipper.vst3' -type d | head -1)"
[[ -n "$au_src"  ]] || { echo "error: Clipper.component not found under $art" >&2; exit 1; }
[[ -n "$vst_src" ]] || { echo "error: Clipper.vst3 not found under $art" >&2; exit 1; }

au_dst="$HOME/Library/Audio/Plug-Ins/Components"
vst_dst="$HOME/Library/Audio/Plug-Ins/VST3"
mkdir -p "$au_dst" "$vst_dst"

echo "==> Installing"
# Replace, never merge: a stale file left inside an old bundle can break loading.
rm -rf "$au_dst/Clipper.component" "$vst_dst/Clipper.vst3"
cp -R "$au_src"  "$au_dst/"
cp -R "$vst_src" "$vst_dst/"
# Ad-hoc sign so Apple Silicon will load a locally built bundle after copying.
codesign --force --deep --sign - "$au_dst/Clipper.component" >/dev/null 2>&1 || true
codesign --force --deep --sign - "$vst_dst/Clipper.vst3"     >/dev/null 2>&1 || true
echo "    $au_dst/Clipper.component"
echo "    $vst_dst/Clipper.vst3"

# macOS caches AU registrations; restarting the registrar makes it re-read the
# bundle instead of serving the previous build's entry.
killall -9 AudioComponentRegistrar >/dev/null 2>&1 || true

if (( auval_check )); then
  echo "==> Validating the AU (auval)"
  if auval -v aufx Clp1 Clpr > native/build/auval.log 2>&1; then
    echo "    AU VALIDATION SUCCEEDED"
  else
    echo "    auval FAILED — see native/build/auval.log (Logic will reject the plugin)" >&2
    grep -n -B3 -E "ERROR|FAIL|WARNING" native/build/auval.log | grep -v "PASS" | head -40 >&2
    exit 1
  fi
fi

commit="$(git rev-parse --short HEAD)"
echo
echo "Done: Clipper $commit ($(git rev-parse --abbrev-ref HEAD)) installed."
echo "Open Logic and add it on an audio track: Audio FX -> Audio Units -> Clipper -> Clipper."
echo "If Logic still shows an old build or 'failed validation': Logic Pro -> Settings ->"
echo "Plug-in Manager -> select Clipper -> Reset & Rescan Selection."
