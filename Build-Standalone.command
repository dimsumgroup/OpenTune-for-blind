#!/bin/bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")" && pwd)"
CACHE_DIR="${ROOT_DIR}/Build-cache"
BUILD_DIR="${CACHE_DIR}/standalone-build"
TOOLS_VENV="${CACHE_DIR}/build-tools"
LOG_FILE="${CACHE_DIR}/standalone-build.log"

ARCHS="${OPENTUNE_MACOS_ARCHS:-$(uname -m)}"
CLEAN=false

for arg in "$@"; do
    case "${arg}" in
        --universal)
            ARCHS="x86_64;arm64"
            ;;
        --clean)
            CLEAN=true
            ;;
        -h|--help)
            cat << 'USAGE'
Usage: bash ./Build-Standalone.command [--universal] [--clean]
  --universal   Build Universal2 (x86_64 + arm64) instead of host architecture
  --clean       Remove Build-cache/standalone-build before configuring
USAGE
            exit 0
            ;;
        *)
            echo "Unknown option: ${arg}" >&2
            exit 1
            ;;
    esac
done

mkdir -p "${CACHE_DIR}"
exec > >(tee "${LOG_FILE}") 2>&1

echo "============================================================"
echo "OpenTune Standalone macOS Build"
echo "Log file: ${LOG_FILE}"
echo "Target architectures: ${ARCHS}"
echo "============================================================"

if [ "$(uname -s)" != "Darwin" ]; then
    echo "Error: Build-Standalone.command only supports macOS (Darwin)." >&2
    exit 1
fi

if ! xcode-select -p >/dev/null 2>&1; then
    echo "Error: Xcode Command Line Tools are not installed." >&2
    echo "Run: xcode-select --install" >&2
    exit 1
fi

if ! command -v git >/dev/null 2>&1; then
    echo "Error: git is required. Run: xcode-select --install" >&2
    exit 1
fi

if [ -z "${SSL_CERT_FILE:-}" ] && [ -f /etc/ssl/cert.pem ]; then
    export SSL_CERT_FILE="/etc/ssl/cert.pem"
fi
if [ -z "${REQUESTS_CA_BUNDLE:-}" ] && [ -f /etc/ssl/cert.pem ]; then
    export REQUESTS_CA_BUNDLE="/etc/ssl/cert.pem"
fi

export PATH="${TOOLS_VENV}/bin:/opt/homebrew/bin:/usr/local/bin:${PATH}"

cmake_version_ok() {
    if ! command -v cmake >/dev/null 2>&1; then
        return 1
    fi
    local version
    version="$(cmake --version 2>/dev/null | awk 'NR==1 { print $3 }')"
    if [ -z "${version}" ]; then
        return 1
    fi
    printf '%s\n' "${version}" | awk -F. '{ exit ($1 > 3 || ($1 == 3 && $2 >= 22)) ? 0 : 1 }'
}

MISSING_PKGS=()
if ! cmake_version_ok; then
    MISSING_PKGS+=("cmake")
fi
if ! command -v ninja >/dev/null 2>&1; then
    MISSING_PKGS+=("ninja")
fi

if [ "${#MISSING_PKGS[@]}" -gt 0 ]; then
    echo "Bootstrapping build tools (${MISSING_PKGS[*]}) into ${TOOLS_VENV}..."
    if [ -x /usr/bin/python3 ]; then
        BOOTSTRAP_PY="/usr/bin/python3"
    elif command -v python3 >/dev/null 2>&1; then
        BOOTSTRAP_PY="$(command -v python3)"
    else
        echo "Error: Python 3 is required to install CMake/Ninja." >&2
        exit 1
    fi

    if [ ! -x "${TOOLS_VENV}/bin/python3" ]; then
        "${BOOTSTRAP_PY}" -m venv "${TOOLS_VENV}"
    fi
    "${TOOLS_VENV}/bin/python3" -m pip install --disable-pip-version-check --upgrade "${MISSING_PKGS[@]}"
fi

if ! cmake_version_ok; then
    echo "Error: CMake >= 3.22 is required after bootstrapping." >&2
    exit 1
fi
if ! command -v ninja >/dev/null 2>&1; then
    echo "Error: Ninja is required after bootstrapping." >&2
    exit 1
fi

echo "Using cmake: $(command -v cmake) ($(cmake --version | awk 'NR==1 {print $3}'))"
echo "Using ninja: $(command -v ninja)"

cd "${ROOT_DIR}"

if [ "${CLEAN}" = true ] && [ -d "${BUILD_DIR}" ]; then
    echo "Cleaning ${BUILD_DIR}..."
    rm -rf "${BUILD_DIR}"
fi

echo "Fetching macOS source dependencies and AI models..."
bash "${ROOT_DIR}/scripts/github_actions/fetch-macos-deps.sh"

echo "Assembling ONNX Runtime 1.20.0 universal2..."
bash "${ROOT_DIR}/scripts/build-onnxruntime-macos.sh"
rm -rf "${ROOT_DIR}/ThirdParty/.onnxruntime-1.20.0-package"

echo "Configuring OpenTune Standalone (${ARCHS})..."
cmake -S "${ROOT_DIR}" -B "${BUILD_DIR}" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    "-DCMAKE_OSX_ARCHITECTURES=${ARCHS}"

echo "Building OpenTuneStandalone_Standalone..."
cmake --build "${BUILD_DIR}" --target OpenTuneStandalone_Standalone --parallel

APP_BUNDLE="${BUILD_DIR}/OpenTuneStandalone_artefacts/Release/Standalone/OpenTune.app"
if [ ! -d "${APP_BUNDLE}" ]; then
    echo "Error: Expected bundle not found at ${APP_BUNDLE}" >&2
    exit 1
fi

echo "Verifying bundled runtime and models..."
test -f "${APP_BUNDLE}/Contents/Frameworks/libonnxruntime.1.20.0.dylib"
test -f "${APP_BUNDLE}/Contents/Resources/models/hifigan.onnx"
test -f "${APP_BUNDLE}/Contents/Resources/models/fcpe.onnx"

echo "Ad-hoc signing ${APP_BUNDLE}..."
codesign --force --deep --sign - "${APP_BUNDLE}"
codesign --verify --deep --strict --verbose=2 "${APP_BUNDLE}"
xattr -cr "${APP_BUNDLE}" 2>/dev/null || true

echo ""
echo "============================================================"
echo "Build succeeded!"
echo "App bundle: ${APP_BUNDLE}"
echo "Architectures: $(lipo -archs "${APP_BUNDLE}/Contents/MacOS/OpenTune")"
echo "Launch with: bash ./Open-Standalone.command"
echo "============================================================"
