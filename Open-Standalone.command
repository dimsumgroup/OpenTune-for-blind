#!/bin/bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")" && pwd)"

if [ "$(uname -s)" != "Darwin" ]; then
    echo "Error: Open-Standalone.command only supports macOS (Darwin)." >&2
    exit 1
fi

CANDIDATES=(
    "${ROOT_DIR}/Build-cache/standalone-build/OpenTuneStandalone_artefacts/Release/Standalone/OpenTune.app"
    "${ROOT_DIR}/Build-cache/au/OpenTuneStandalone_artefacts/Release/Standalone/OpenTune.app"
    "${ROOT_DIR}/build-macos-universal2-ninja/OpenTuneStandalone_artefacts/Release/Standalone/OpenTune.app"
    "${ROOT_DIR}/build/OpenTuneStandalone_artefacts/Release/Standalone/OpenTune.app"
)

APP_BUNDLE=""
for candidate in "${CANDIDATES[@]}"; do
    if [ -d "${candidate}" ]; then
        APP_BUNDLE="${candidate}"
        break
    fi
done

if [ -z "${APP_BUNDLE}" ]; then
    echo "OpenTune.app was not found." >&2
    echo "Please run: bash ./Build-Standalone.command" >&2
    exit 1
fi

xattr -dr com.apple.quarantine "${APP_BUNDLE}" 2>/dev/null || true
echo "Opening ${APP_BUNDLE}..."
open "${APP_BUNDLE}"
