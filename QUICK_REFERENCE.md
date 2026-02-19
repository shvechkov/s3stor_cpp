# S3Stor C++ - Quick Reference

## Files Created

### Library Files
- **s3stor_lib.h** - Header file with class definitions
- **s3stor_lib.cpp** - Implementation (31KB, all Go functions ported)

### Executable
- **s3stor_test.cpp** - Test program with main() and CLI

### Build System
- **CMakeLists.txt** - CMake configuration
- **vcpkg.json** - Dependency manifest
- **build.sh** - Build script

### Documentation
- **README_CPP.md** - Complete C++ documentation
- **CPP_PORT_SUMMARY.md** - Detailed project summary
- **example_usage.cpp** - Example code

## Quick Build

```bash
# Set vcpkg path
export VCPKG_ROOT=/path/to/vcpkg

# Build
./build.sh

# Output: build/s3stor_test and build/libs3stor_lib.a
```

## Quick Start

```bash
# Configure
export S3_BUCKET=my-bucket
export S3_REGION=us-east-1
export AWS_ACCESS_KEY_ID=xxx
export AWS_SECRET_ACCESS_KEY=yyy

# Run
cd build
./s3stor_test sync ../test_in/file.txt
./s3stor_test snapshot ../test_in sn001
./s3stor_test ls sn001
./s3stor_test get sn001 file.txt ./restored
```

## Library API

### Main Class
```cpp
s3stor::S3Stor s3stor(config);
```

### Core Functions
| Function | Description |
|----------|-------------|
| `sync_file(path, base_dir)` | Upload file with deduplication |
| `sync_dir(root)` | Upload directory recursively |
| `list_files()` | List global catalog |
| `list_snapshot_files(id)` | List snapshot contents |
| `get_file(snap_id, name, out)` | Restore file |
| `get_file_map(snap_id, name)` | Show block structure |
| `create_snapshot(dir, id, host, files)` | Create snapshot |
| `delete_snapshot(id)` | Delete snapshot |
| `cleanup_blocks(owner)` | Remove orphaned blocks |
| `delete_file(owner, name)` | Delete from catalog |

## Dependencies (vcpkg)

- `aws-sdk-cpp[s3,transfer]` - AWS SDK for S3 operations
- `nlohmann-json` - JSON library
- `openssl` - SHA-256 hashing

## Data Structures

```cpp
struct S3ProviderConfig {
    std::string bucket_name;
    std::string region;
    std::string access_key_id;
    std::string secret_access_key;
    // ... more fields
};

struct FileMap {
    std::string file_name;
    int64_t file_size;
    std::vector<std::string> blocks;
};

struct CatalogEntry {
    std::string file_name;
    int64_t file_size;
    std::string map_key;
};

struct SnapshotCatalog {
    std::string snapshot_id;
    std::string timestamp;
    std::vector<CatalogEntry> files;
};
```

## Example Usage

```cpp
#include "s3stor_lib.h"
#include <aws/core/Aws.h>

int main() {
    Aws::SDKOptions options;
    Aws::InitAPI(options);
    
    {
        s3stor::S3ProviderConfig config;
        config.bucket_name = "my-bucket";
        config.region = "us-east-1";
        config.access_key_id = "...";
        config.secret_access_key = "...";
        
        s3stor::S3Stor s3stor(config);
        
        // Sync a file
        s3stor.sync_file("/path/to/file.txt", "/path/to");
        
        // Create snapshot
        std::vector<std::string> files = {"file.txt"};
        s3stor.create_snapshot("/path/to", "snap-001", "myhost", files);
        
        // List and restore
        s3stor.list_snapshot_files("snap-001");
        s3stor.get_file("snap-001", "file.txt", "./restore");
    }
    
    Aws::ShutdownAPI(options);
    return 0;
}
```

## CMake Integration

```cmake
find_package(AWSSDK REQUIRED COMPONENTS s3 transfer-manager)
find_package(nlohmann_json REQUIRED)
find_package(OpenSSL REQUIRED)

add_executable(my_app main.cpp)
target_link_libraries(my_app PRIVATE s3stor_lib)
```

## Feature Parity

✅ All Go functions implemented  
✅ Same S3 bucket structure  
✅ Compatible JSON formats  
✅ Same locking mechanism  
✅ Block-based deduplication  
✅ Multi-writer safety  
✅ Snapshot support  
✅ Cleanup operations  

## Platform Support

- Linux (GCC 7+, Clang 5+)
- macOS (Clang 5+)
- Windows (MSVC 2017+)

## License

MIT License - © 2025 Alexey Shvechkov
