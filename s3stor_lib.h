/*
 * Project: s3stor_cpp
 * Description: C++ library for syncing files to S3-compatible storage with deduplication.
 *
 * Ported from Go version by: Alexey Shvechkov <alexey@shvechkov.com>
 * License: MIT
 *
 * © 2025 Alexey Shvechkov. All rights reserved.
 */

#ifndef S3STOR_LIB_H
#define S3STOR_LIB_H

#include <string>
#include <vector>
#include <memory>
#include <cstdint>
#include <nlohmann/json.hpp>
#include <aws/s3/S3Client.h>

namespace s3stor {

// Constants
constexpr int DEFAULT_BLOCK_SIZE = 1024 * 1024; // 1 MB
constexpr const char* DEFAULT_CATALOG_KEY = "catalog.json";
constexpr int LOCK_TTL_SECONDS = 300; // 5 minutes
constexpr int MAX_LOCK_RETRIES = 3;
constexpr int RETRY_BASE_DELAY_MS = 1000;

// Configuration structure
struct S3ProviderConfig {
    std::string provider;
    std::string bucket_name;
    std::string endpoint;
    std::string region;
    std::string access_key_id;
    std::string secret_access_key;
    std::string catalog_key;
    int block_size;
    bool force_path_style;

    S3ProviderConfig()
        : provider("aws")
        , catalog_key(DEFAULT_CATALOG_KEY)
        , block_size(DEFAULT_BLOCK_SIZE)
        , force_path_style(false) {}
};

// File map structure
struct FileMap {
    std::string file_name;
    int64_t file_size;
    int block_size;
    std::vector<std::string> blocks;

    nlohmann::json to_json() const;
    static FileMap from_json(const nlohmann::json& j);
};

// Catalog entry structure
struct CatalogEntry {
    std::string file_name;
    int64_t file_size;
    std::string map_key;

    nlohmann::json to_json() const;
    static CatalogEntry from_json(const nlohmann::json& j);
};

// Snapshot catalog structure
struct SnapshotCatalog {
    std::string snapshot_id;
    std::string timestamp;
    std::string computer_id;
    std::vector<CatalogEntry> files;

    nlohmann::json to_json() const;
    static SnapshotCatalog from_json(const nlohmann::json& j);
};

// Main S3Stor class
class S3Stor {
public:
    explicit S3Stor(const S3ProviderConfig& config);
    ~S3Stor();

    // Core operations
    bool sync_file(const std::string& full_path, const std::string& base_dir);
    bool sync_dir(const std::string& root);
    
    void list_files();
    void list_snapshot_files(const std::string& snapshot_id);
    
    bool get_file(const std::string& snapshot_id, const std::string& file_name, 
                  const std::string& output_dir);
    
    void get_file_map(const std::string& snapshot_id, const std::string& file_name);
    
    bool create_snapshot(const std::string& dir, const std::string& snapshot_id,
                        const std::string& hostname, 
                        const std::vector<std::string>& changed_files);
    
    bool delete_snapshot(const std::string& snapshot_id);
    void cleanup_blocks(const std::string& owner);
    bool delete_file(const std::string& owner, const std::string& file_name);

private:
    // Helper functions
    std::string hash_block(const std::vector<uint8_t>& data);
    bool upload_block(const std::string& hash, const std::vector<uint8_t>& data);
    bool put_object(const std::string& key, const std::vector<uint8_t>& data);
    bool put_object(const std::string& key, const std::string& data);
    
    bool acquire_lock(const std::string& lock_key, const std::string& owner);
    bool release_lock(const std::string& lock_key);
    
    bool update_catalog(const FileMap& fm, const std::string& map_key);
    
    std::string get_object(const std::string& key);
    std::vector<uint8_t> get_object_binary(const std::string& key);
    bool object_exists(const std::string& key);
    bool delete_object(const std::string& key);
    
    std::vector<std::string> list_objects(const std::string& prefix);
    std::string get_hostname();

    S3ProviderConfig config_;
    std::shared_ptr<Aws::S3::S3Client> s3_client_;
};

// Utility functions
std::string get_current_timestamp();
std::string get_relative_path(const std::string& full_path, const std::string& base_dir);
std::vector<std::string> list_directory_files(const std::string& root);

} // namespace s3stor

#endif // S3STOR_LIB_H
