# S3Stor C++ Port - Project Index

## Project Description
Complete C++ port of the s3stor Go utility - a tool for backing up files to S3-compatible storage with block-based deduplication and snapshot support.

## Quick Links

### Getting Started
1. **[QUICK_REFERENCE.md](QUICK_REFERENCE.md)** - Start here for quick build and usage
2. **[README_CPP.md](README_CPP.md)** - Complete documentation
3. **[build.sh](build.sh)** - Run this to build the project

### Source Code
- **[s3stor_lib.h](s3stor_lib.h)** - Library header (API definitions)
- **[s3stor_lib.cpp](s3stor_lib.cpp)** - Library implementation (31KB)
- **[s3stor_test.cpp](s3stor_test.cpp)** - Test executable with CLI
- **[example_usage.cpp](example_usage.cpp)** - Usage examples

### Build Configuration
- **[CMakeLists.txt](CMakeLists.txt)** - CMake build file
- **[vcpkg.json](vcpkg.json)** - Dependency manifest

### Documentation
- **[CPP_PORT_SUMMARY.md](CPP_PORT_SUMMARY.md)** - Detailed project summary
- **[README.md](README.md)** - Original Go version documentation

## What's Included

### Core Library (`s3stor_lib`)
A static library implementing all s3stor functionality:
- File synchronization with deduplication
- Snapshot creation and management
- File restoration
- Block cleanup
- Distributed locking

### Test Executable (`s3stor_test`)
Command-line tool with interface matching the Go version:
```bash
./s3stor_test sync <file>
./s3stor_test snapshot <dir> <id>
./s3stor_test ls [snapshot_id]
./s3stor_test get [snapshot_id] <file> <dir>
./s3stor_test delete <file>
./s3stor_test cleanup-blocks
```

## Dependencies (via vcpkg)
- AWS SDK for C++ (S3 + Transfer Manager)
- nlohmann-json (JSON library)
- OpenSSL (SHA-256 hashing)

## Build Instructions

### Prerequisites
1. CMake 3.15+
2. C++17 compiler
3. vcpkg installed

### Quick Build
```bash
export VCPKG_ROOT=/path/to/vcpkg
./build.sh
```

### Manual Build
```bash
mkdir build && cd build
cmake .. -DCMAKE_TOOLCHAIN_FILE=$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake
cmake --build .
```

## Usage Example

### CLI
```bash
export S3_BUCKET=my-bucket
export S3_REGION=us-east-1
export AWS_ACCESS_KEY_ID=xxx
export AWS_SECRET_ACCESS_KEY=yyy

./build/s3stor_test sync test_in/file.txt
```

### Library
```cpp
#include "s3stor_lib.h"

s3stor::S3ProviderConfig config;
config.bucket_name = "my-bucket";
// ... configure

s3stor::S3Stor s3stor(config);
s3stor.sync_file("file.txt", ".");
```

## Feature Comparison

| Feature | Go Version | C++ Port |
|---------|-----------|----------|
| Block deduplication | ✓ | ✓ |
| Snapshot support | ✓ | ✓ |
| Multi-writer locks | ✓ | ✓ |
| File sync | ✓ | ✓ |
| Directory sync | ✓ | ✓ |
| File restoration | ✓ | ✓ |
| Block cleanup | ✓ | ✓ |
| S3 compatibility | ✓ | ✓ |
| Wasabi support | ✓ | ✓ |

## File Sizes
- Library header: 4.1 KB
- Library implementation: 30.7 KB
- Test executable: 8.7 KB
- Total C++ code: ~43 KB

## Compatibility
- Compatible with snapshots created by Go version
- Uses same S3 bucket structure
- Can coexist with Go version (proper locking)

## Platform Support
- Linux (GCC 7+, Clang 5+)
- macOS (Clang 5+)
- Windows (MSVC 2017+)

## Next Steps
1. Read [QUICK_REFERENCE.md](QUICK_REFERENCE.md) for quick start
2. Install vcpkg and dependencies
3. Build with `./build.sh`
4. Configure S3 credentials
5. Run tests with `./build/s3stor_test`
6. See [example_usage.cpp](example_usage.cpp) for library integration

## License
MIT License - © 2025 Alexey Shvechkov

## Original Project
This is a C++ port of the original Go project in this repository.
See [main.go](main.go) for the original implementation.
