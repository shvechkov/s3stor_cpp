#!/bin/bash

# Build script for s3stor_cpp
# This script builds the project using vcpkg for dependencies
export VCPKG_ROOT=~/projects/vcpkg

set -e

echo "=== S3Stor C++ Build Script ==="

# Check if vcpkg path is set
if [ -z "$VCPKG_ROOT" ]; then
    echo "Error: VCPKG_ROOT environment variable is not set"
    echo "Please set it to your vcpkg installation directory:"
    echo "  export VCPKG_ROOT=/path/to/vcpkg"
    exit 1
fi

if [ ! -f "$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" ]; then
    echo "Error: vcpkg toolchain file not found at $VCPKG_ROOT"
    exit 1
fi

echo "Using vcpkg from: $VCPKG_ROOT"

# Create build directory
BUILD_DIR="build"
if [ -d "$BUILD_DIR" ]; then
    echo "Build directory exists, removing..."
    rm -rf "$BUILD_DIR"
fi

mkdir "$BUILD_DIR"
cd "$BUILD_DIR"

echo ""
echo "=== Running CMake ==="
cmake .. -DCMAKE_TOOLCHAIN_FILE="$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" \
         -DCMAKE_BUILD_TYPE=Release

echo ""
echo "=== Building ==="
cmake --build . --config Release -j$(nproc)

echo ""
echo "=== Build Complete ==="
echo "Executables:"
echo "  - s3stor_test: Test executable with CLI interface"
echo "  - libs3stor_lib.a: Static library"
echo ""
echo "To run the test executable:"
echo "  cd build"
echo "  ./s3stor_test <command> [args...]"
