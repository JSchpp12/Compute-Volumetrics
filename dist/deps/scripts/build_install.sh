#!/bin/bash
# Configure, build and package headless Linux tarballs inside one of the dist
# packaging images (dist/deps/rockyLinux_dockerfile or amazonLinux_dockerfile).
#
# Usage: build_install.sh [Release|Debug]... [--compiler clang|gcc]
# With no build type a Release build is produced; the compiler defaults to
# clang.
set -euo pipefail

# Resolve script directory
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# Project root is three levels up from this script
ROOT_DIR="$(cd "${SCRIPT_DIR}/../../.." && pwd)"

: "${VCPKG_ROOT:?VCPKG_ROOT is not set; run this inside one of the dist packaging images (see dist/deps/*_dockerfile)}"

BUILD_TYPES=""
COMPILER="clang"

add_build_type() {
    case " ${BUILD_TYPES} " in
        *" $1 "*) ;;
        *) BUILD_TYPES="${BUILD_TYPES} $1" ;;
    esac
}

while [ "$#" -gt 0 ]; do
    case "$1" in
        --compiler)
            if [ "$#" -lt 2 ]; then
                echo "error: --compiler requires a value (clang|gcc)" >&2
                exit 1
            fi
            COMPILER="$2"
            shift 2
            ;;
        --compiler=*)
            COMPILER="${1#*=}"
            shift
            ;;
        *)
            # Normalize so "debug", "Debug", and "--debug" all work.
            normalized="$(printf '%s' "$1" | tr '[:upper:]' '[:lower:]')"
            normalized="${normalized#--}"
            case "${normalized}" in
                release)  add_build_type Release ;;
                debug)    add_build_type Debug ;;
                both|all) add_build_type Release; add_build_type Debug ;;
                *)
                    echo "error: unsupported build type '$1' (expected Release or Debug)" >&2
                    exit 1
                    ;;
            esac
            shift
            ;;
    esac
done

COMPILER="$(printf '%s' "${COMPILER}" | tr '[:upper:]' '[:lower:]')"
case "${COMPILER}" in
    clang) CC=clang; CXX=clang++ ;;
    gcc)   CC=gcc;   CXX=g++ ;;
    *)
        echo "error: unsupported compiler '${COMPILER}' (expected clang or gcc)" >&2
        exit 1
        ;;
esac

# vcpkg's native Linux toolchain does not inherit the outer CMake compiler, so
# the export is what makes the dependency ports build with the same toolchain
# instead of silently falling back to the distro default.
export CC CXX

# -----------------------------------------------------------------------------
# Persistent vcpkg caches.  /app is the host repository bind mount, so anything
# below dist/docker_working survives `docker run --rm`.  These defaults are
# overridable from `docker run -e` for debugging.
#
# STAR_BUILD_TAG separates the trees of images built on different distros (the
# create scripts set it to the distro name).  Object files, CMake caches and
# dependency binaries built against one distro's glibc must never be reused by
# another.  rockyLinux leaves it empty so the historical layout and its caches
# stay valid.
# -----------------------------------------------------------------------------
STAR_BUILD_TAG="${STAR_BUILD_TAG:-}"
VCPKG_WORK_ROOT="${ROOT_DIR}/dist/docker_working${STAR_BUILD_TAG:+/${STAR_BUILD_TAG}}"

# Target build system encoded in the packaged tarball name (e.g. amazonLinux,
# rockyLinux).  The create scripts set it; when this script is run directly it
# stays empty and CMake falls back to the platform name.
STAR_PACKAGE_TARGET="${STAR_PACKAGE_TARGET:-}"
export STAR_PACKAGE_TARGET
: "${VCPKG_DOWNLOADS:=${VCPKG_WORK_ROOT}/vcpkg_downloads}"
# The file-based binary-cache backend is "files" (not "filesystem").  "clear"
# drops the container-local default cache so results do not depend on the
# ephemeral image layer.
: "${VCPKG_BINARY_SOURCES:=clear;files,${VCPKG_WORK_ROOT}/vcpkg_cache,readwrite}"
export VCPKG_DOWNLOADS VCPKG_BINARY_SOURCES

# One installed tree per compiler.  The packaging triplet is release-only
# (VCPKG_BUILD_TYPE=release), so the Release and Debug application builds can
# share one tree.  clang and gcc must stay apart: their dependency binaries
# have different ABIs.
STAR_VCPKG_INSTALLED_DIR="${VCPKG_WORK_ROOT}/${COMPILER}/vcpkg_installed"
mkdir -p "${VCPKG_DOWNLOADS}" "${VCPKG_WORK_ROOT}/vcpkg_cache" \
    "${STAR_VCPKG_INSTALLED_DIR}"

# The media prep step (CMake's prepare_media target) runs the managed
# StarlightAppBuilder, whose pip wheel embeds a native basisu executable.  The
# default install lives at out/extern/StarlightAppBuilder inside the repository,
# which is also the host's dev install and therefore contains a basisu compiled
# against the host's glibc.  /app is bind-mounted, so without an override the
# container finds that install, skips its own pip build, and media prep dies
# with "GLIBC_2.xx not found (required by basisu)" on the older image glibc.
# Keep a container-native install under the packaging work tree instead, so pip
# compiles basisu against the image's toolchain and libc.  Like the vcpkg tree
# it is compiler-specific and separated per distro by STAR_BUILD_TAG.
STARLIGHT_APP_BUILDER_DIR="${VCPKG_WORK_ROOT}/${COMPILER}/StarlightAppBuilder"
mkdir -p "${STARLIGHT_APP_BUILDER_DIR}"

if [ -z "${BUILD_TYPES}" ]; then
    BUILD_TYPES="Release"
fi

# shellcheck disable=SC2086  # intentional word splitting of the build type list
for BUILD_TYPE in ${BUILD_TYPES}; do

    # Keep each compiler/variant pair in its own build tree so the CMake cache
    # and packaged tarball from one cannot leak into another.  The compiler is
    # part of the path because CMake refuses to reuse a tree configured with a
    # different toolchain.  It hangs off VCPKG_WORK_ROOT so that STAR_BUILD_TAG
    # also keeps the object files of one distro image away from another's.
    WORK_DIR="${VCPKG_WORK_ROOT}/${COMPILER}/$(printf '%s' "${BUILD_TYPE}" | tr '[:upper:]' '[:lower:]')"
    mkdir -p "${WORK_DIR}"
    cd "${WORK_DIR}"

    echo "=== Building ${BUILD_TYPE} headless with ${COMPILER} ==="
    echo "USING $VCPKG_ROOT"
    "${CXX}" --version | head -n 1

    # The packaging triplet (dist/deps/triplets) is release-only, so a Debug
    # build links against the release dependency libraries.  The application
    # itself is still compiled with -g and without NDEBUG.
    cmake -S "${ROOT_DIR}" -B ./build -G Ninja \
        -DCMAKE_BUILD_TYPE="${BUILD_TYPE}" \
        -DVCPKG_TARGET_TRIPLET=x64-linux-dynamic-release \
        -DVCPKG_INSTALLED_DIR="${STAR_VCPKG_INSTALLED_DIR}" \
        -DVCPKG_OVERLAY_TRIPLETS="${ROOT_DIR}/dist/deps/triplets" \
        -DCMAKE_TOOLCHAIN_FILE="$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" \
        -DSTARLIGHT_APP_BUILDER_DIR="${STARLIGHT_APP_BUILDER_DIR}" \
        -DSTAR_PACKAGE_TARGET="${STAR_PACKAGE_TARGET}" \
        -DHEADLESS=ON \
        -DCMAKE_C_COMPILER="${CC}" \
        -DCMAKE_CXX_COMPILER="${CXX}" \
        -DCMAKE_EXE_LINKER_FLAGS=-latomic

    cmake --build ./build

    # CMakeLists.txt selects the TGZ generator on Linux, so this writes a .tar.gz.
    cd build
    cpack .
    ls -1 ./*.tar.gz
    cd "${ROOT_DIR}"
done
