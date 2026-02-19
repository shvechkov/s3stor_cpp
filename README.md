# s3stor_cpp: C++ Port of S3 Backup Utility

This is a C++ port of the s3stor utility - a command-line tool for backing up files to S3-compatible storage (e.g., AWS S3, Wasabi) with block-based deduplication, point-in-time snapshots, and efficient file management.

## Features

- **Block-Based Deduplication**: Splits files into blocks, stores unique blocks by SHA-256 hash
- **Point-in-Time Snapshots**: Creates consistent backups with independent file maps
- **Multi-Writer Safety**: Uses S3-based locking to prevent conflicts
- **S3 Compatibility**: Works with AWS S3, Wasabi, and other S3-compatible providers
- **Full Feature Parity**: Implements all functions from the Go version

## Building

### Prerequisites

- CMake 3.15 or higher
- C++17 compatible compiler (GCC 7+, Clang 5+, MSVC 2017+)
- vcpkg for dependency management

### Dependencies (managed by vcpkg)

- AWS SDK for C++ (S3 and Transfer Manager components)
- nlohmann-json (JSON library)
- OpenSSL (for SHA-256 hashing)

### Build Instructions

```bash
# Install vcpkg if not already installed
git clone https://github.com/Microsoft/vcpkg.git
cd vcpkg
./bootstrap-vcpkg.sh  # or bootstrap-vcpkg.bat on Windows
./vcpkg integrate install

# Build the project
cd /path/to/s3stor_cpp
mkdir build && cd build
cmake .. -DCMAKE_TOOLCHAIN_FILE=/path/to/vcpkg/scripts/buildsystems/vcpkg.cmake
cmake --build .
```

## Configuration

Configure using environment variables (same as Go version):

```bash
export S3_PROVIDER=wasabi
export S3_BUCKET=your-bucket-name
export S3_REGION=us-east-1
export S3_ENDPOINT=https://s3.us-east-1.wasabisys.com
export AWS_ACCESS_KEY_ID=your-wasabi-access-key
export AWS_SECRET_ACCESS_KEY=your-wasabi-secret-key
```

## Usage

The C++ version provides the same command-line interface as the Go version:

```bash
# Sync a file to S3
./s3stor_test sync test_out/file1.txt

# Create a snapshot
./s3stor_test snapshot test_out sn001 file1.txt

# List files in global catalog
./s3stor_test ls

# List files in snapshot
./s3stor_test ls sn001

# Restore a file from snapshot
./s3stor_test get sn001 file1.txt ./restore

# Display file block map
./s3stor_test map file1.txt

# Delete a file from global catalog
./s3stor_test delete file1.txt

# Delete a snapshot
./s3stor_test delete-snapshot sn001

# Cleanup unreferenced blocks
./s3stor_test cleanup-blocks
```

## Library Usage

You can also use s3stor as a library in your C++ projects:

```cpp
#include "s3stor_lib.h"

int main() {
    // Setup configuration
    s3stor::S3ProviderConfig config;
    config.bucket_name = "my-bucket";
    config.region = "us-east-1";
    config.access_key_id = "...";
    config.secret_access_key = "...";
    
    // Initialize AWS SDK
    Aws::SDKOptions options;
    Aws::InitAPI(options);
    
    {
        // Create S3Stor instance
        s3stor::S3Stor s3stor(config);
        
        // Sync a file
        s3stor.sync_file("/path/to/file.txt", "/path/to");
        
        // Create snapshot
        std::vector<std::string> files = {"file.txt"};
        s3stor.create_snapshot("/path/to", "snapshot-001", "my-host", files);
        
        // List files
        s3stor.list_files();
    }
    
    Aws::ShutdownAPI(options);
    return 0;
}
```

## Project Structure

- `s3stor_lib.h` - Library header with class and structure definitions
- `s3stor_lib.cpp` - Library implementation
- `s3stor_test.cpp` - Test executable with command-line interface
- `CMakeLists.txt` - CMake build configuration
- `vcpkg.json` - vcpkg dependency manifest

## Implemented Functions

All functions from the Go version are implemented:

### Core Operations
- `sync_file()` - Upload a file with deduplication
- `sync_dir()` - Upload a directory recursively
- `list_files()` - List files in global catalog
- `list_snapshot_files()` - List files in a snapshot
- `get_file()` - Restore a file from catalog or snapshot
- `get_file_map()` - Display block mappings for a file
- `create_snapshot()` - Create a point-in-time snapshot
- `delete_snapshot()` - Delete a snapshot
- `cleanup_blocks()` - Remove unreferenced blocks
- `delete_file()` - Remove file from global catalog

### Helper Functions
- `hash_block()` - Compute SHA-256 hash of a block
- `upload_block()` - Upload a block to S3
- `put_object()` - Upload an object to S3
- `get_object()` - Download an object from S3
- `acquire_lock()` - Acquire distributed lock
- `release_lock()` - Release distributed lock
- `update_catalog()` - Update global catalog
- And more...

## Differences from Go Version

The C++ version maintains full functional parity with minor implementation differences:

1. Uses AWS SDK for C++ instead of Go's AWS SDK v2
2. Uses nlohmann-json for JSON handling instead of Go's encoding/json
3. Uses OpenSSL for SHA-256 instead of Go's crypto/sha256
4. Uses C++17 filesystem library instead of Go's filepath
5. Error handling uses exceptions and return values instead of Go's error values

## License

MIT License - Same as the original Go version

© 2025 Alexey Shvechkov. All rights reserved.
