/*
 * Project: s3stor_cpp
 * Description: C++ library for syncing files to S3-compatible storage with deduplication.
 *
 * Ported from Go version by: Alexey Shvechkov <alexey@shvechkov.com>
 * License: MIT
 *
 * © 2025 Alexey Shvechkov. All rights reserved.
 */

#include "s3stor_lib.h"
#include <fstream>
#include <iostream>
#include <filesystem>
#include <sstream>
#include <chrono>
#include <thread>
#include <iomanip>
#include <unordered_set>
#include <openssl/sha.h>
#include <aws/core/Aws.h>
#include <aws/core/auth/AWSCredentials.h>
#include <aws/s3/model/PutObjectRequest.h>
#include <aws/s3/model/GetObjectRequest.h>
#include <aws/s3/model/HeadObjectRequest.h>
#include <aws/s3/model/DeleteObjectRequest.h>
#include <aws/s3/model/ListObjectsV2Request.h>

// Platform-specific includes
#ifdef _WIN32
    #include <winsock2.h>
    #pragma comment(lib, "ws2_32.lib")
    #ifdef GetObject
        #undef GetObject
    #endif
#else
    #include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace s3stor {

// JSON serialization for FileMap
nlohmann::json FileMap::to_json() const {
    return nlohmann::json{
        {"file_name", file_name},
        {"file_size", file_size},
        {"block_size", block_size},
        {"blocks", blocks}
    };
}

FileMap FileMap::from_json(const nlohmann::json& j) {
    FileMap fm;
    fm.file_name = j.at("file_name").get<std::string>();
    fm.file_size = j.at("file_size").get<int64_t>();
    fm.block_size = j.at("block_size").get<int>();
    fm.blocks = j.at("blocks").get<std::vector<std::string>>();
    return fm;
}

// JSON serialization for CatalogEntry
nlohmann::json CatalogEntry::to_json() const {
    return nlohmann::json{
        {"file_name", file_name},
        {"file_size", file_size},
        {"map_key", map_key}
    };
}

CatalogEntry CatalogEntry::from_json(const nlohmann::json& j) {
    CatalogEntry ce;
    ce.file_name = j.at("file_name").get<std::string>();
    ce.file_size = j.at("file_size").get<int64_t>();
    ce.map_key = j.at("map_key").get<std::string>();
    return ce;
}

// JSON serialization for SnapshotCatalog
nlohmann::json SnapshotCatalog::to_json() const {
    nlohmann::json files_json = nlohmann::json::array();
    for (const auto& f : files) {
        files_json.push_back(f.to_json());
    }
    return nlohmann::json{
        {"snapshot_id", snapshot_id},
        {"timestamp", timestamp},
        {"computer_id", computer_id},
        {"files", files_json}
    };
}

SnapshotCatalog SnapshotCatalog::from_json(const nlohmann::json& j) {
    SnapshotCatalog sc;
    sc.snapshot_id = j.at("snapshot_id").get<std::string>();
    sc.timestamp = j.at("timestamp").get<std::string>();
    sc.computer_id = j.at("computer_id").get<std::string>();
    for (const auto& file_json : j.at("files")) {
        sc.files.push_back(CatalogEntry::from_json(file_json));
    }
    return sc;
}

// Utility functions
std::string get_current_timestamp() {
    auto now = std::chrono::system_clock::now();
    auto time_t = std::chrono::system_clock::to_time_t(now);
    struct tm timeinfo;
#ifdef _WIN32
    gmtime_s(&timeinfo, &time_t);
#else
    gmtime_r(&time_t, &timeinfo);
#endif
    std::stringstream ss;
    ss << std::put_time(&timeinfo, "%Y-%m-%dT%H:%M:%SZ");
    return ss.str();
}

std::string get_relative_path(const std::string& full_path, const std::string& base_dir) {
    fs::path full(full_path);
    fs::path base(base_dir);
    try {
        return fs::relative(full, base).string();
    } catch (...) {
        return full.filename().string();
    }
}

std::vector<std::string> list_directory_files(const std::string& root) {
    std::vector<std::string> files;
    try {
        for (const auto& entry : fs::recursive_directory_iterator(root)) {
            if (entry.is_regular_file()) {
                files.push_back(entry.path().string());
            }
        }
    } catch (const std::exception& e) {
        std::cerr << "Error listing directory: " << e.what() << std::endl;
    }
    return files;
}

// S3Stor implementation
S3Stor::S3Stor(const S3ProviderConfig& config) : config_(config) {
    Aws::Client::ClientConfiguration client_config;
    client_config.region = config.region;
    
    if (!config.endpoint.empty()) {
        client_config.endpointOverride = config.endpoint;
    }
    
    Aws::Auth::AWSCredentials credentials(config.access_key_id, config.secret_access_key);
    
    s3_client_ = std::make_shared<Aws::S3::S3Client>(
        credentials,
        client_config,
        Aws::Client::AWSAuthV4Signer::PayloadSigningPolicy::Never,
        config.force_path_style
    );
}

S3Stor::~S3Stor() = default;

std::string S3Stor::get_hostname() {
#ifdef _WIN32
    // Windows implementation
    WSADATA wsaData;
    int result = WSAStartup(MAKEWORD(2, 2), &wsaData);
    if (result != 0) {
        return "unknown";
    }
    
    char hostname[256];
    if (gethostname(hostname, sizeof(hostname)) == 0) {
        WSACleanup();
        return std::string(hostname);
    }
    
    WSACleanup();
    return "unknown";
#else
    // Unix/Linux implementation
    char hostname[256];
    if (gethostname(hostname, sizeof(hostname)) == 0) {
        return std::string(hostname);
    }
    return "unknown";
#endif
}

std::string S3Stor::hash_block(const std::vector<uint8_t>& data) {
    unsigned char hash[SHA256_DIGEST_LENGTH];
    SHA256(data.data(), data.size(), hash);
    
    std::stringstream ss;
    for (int i = 0; i < SHA256_DIGEST_LENGTH; ++i) {
        ss << std::hex << std::setw(2) << std::setfill('0') << static_cast<int>(hash[i]);
    }
    return ss.str();
}

bool S3Stor::object_exists(const std::string& key) {
    Aws::S3::Model::HeadObjectRequest request;
    request.SetBucket(config_.bucket_name);
    request.SetKey(key);
    
    auto outcome = s3_client_->HeadObject(request);
    return outcome.IsSuccess();
}

bool S3Stor::put_object(const std::string& key, const std::vector<uint8_t>& data) {
    Aws::S3::Model::PutObjectRequest request;
    request.SetBucket(config_.bucket_name);
    request.SetKey(key);
    
    auto stream = std::make_shared<Aws::StringStream>();
    stream->write(reinterpret_cast<const char*>(data.data()), data.size());
    request.SetBody(stream);
    
    auto outcome = s3_client_->PutObject(request);
    if (!outcome.IsSuccess()) {
        std::cerr << "Failed to put object " << key << ": " 
                  << outcome.GetError().GetMessage() << std::endl;
        return false;
    }
    return true;
}

bool S3Stor::put_object(const std::string& key, const std::string& data) {
    std::vector<uint8_t> bytes(data.begin(), data.end());
    return put_object(key, bytes);
}

std::string S3Stor::get_object(const std::string& key) {
    Aws::S3::Model::GetObjectRequest request;
    request.SetBucket(config_.bucket_name);
    request.SetKey(key);
    
    auto outcome = s3_client_->GetObject(request);
    if (!outcome.IsSuccess()) {
        return "";
    }
    
    std::istreambuf_iterator<char> eos;
    return std::string(std::istreambuf_iterator<char>(outcome.GetResult().GetBody()), eos);
}

std::vector<uint8_t> S3Stor::get_object_binary(const std::string& key) {
    Aws::S3::Model::GetObjectRequest request;
    request.SetBucket(config_.bucket_name);
    request.SetKey(key);
    
    auto outcome = s3_client_->GetObject(request);
    if (!outcome.IsSuccess()) {
        return {};
    }
    
    auto& stream = outcome.GetResult().GetBody();
    std::vector<uint8_t> data;
    char buffer[4096];
    while (stream.read(buffer, sizeof(buffer)) || stream.gcount() > 0) {
        size_t bytes_read = stream.gcount();
        data.insert(data.end(), 
                    reinterpret_cast<uint8_t*>(buffer), 
                    reinterpret_cast<uint8_t*>(buffer) + bytes_read);
        if (!stream) break;
    }
    
    return data;
}

bool S3Stor::delete_object(const std::string& key) {
    Aws::S3::Model::DeleteObjectRequest request;
    request.SetBucket(config_.bucket_name);
    request.SetKey(key);
    
    auto outcome = s3_client_->DeleteObject(request);
    return outcome.IsSuccess();
}

std::vector<std::string> S3Stor::list_objects(const std::string& prefix) {
    std::vector<std::string> keys;
    Aws::S3::Model::ListObjectsV2Request request;
    request.SetBucket(config_.bucket_name);
    request.SetPrefix(prefix);
    
    bool done = false;
    while (!done) {
        auto outcome = s3_client_->ListObjectsV2(request);
        if (!outcome.IsSuccess()) {
            std::cerr << "Failed to list objects: " 
                      << outcome.GetError().GetMessage() << std::endl;
            break;
        }
        
        for (const auto& object : outcome.GetResult().GetContents()) {
            keys.push_back(object.GetKey());
        }
        
        if (outcome.GetResult().GetIsTruncated()) {
            request.SetContinuationToken(outcome.GetResult().GetNextContinuationToken());
        } else {
            done = true;
        }
    }
    
    return keys;
}

bool S3Stor::acquire_lock(const std::string& lock_key, const std::string& owner) {
    for (int attempt = 1; attempt <= MAX_LOCK_RETRIES; ++attempt) {
        Aws::S3::Model::PutObjectRequest request;
        request.SetBucket(config_.bucket_name);
        request.SetKey(lock_key);
        
        auto stream = std::make_shared<Aws::StringStream>(owner);
        request.SetBody(stream);
        
        request.AddMetadata("created", get_current_timestamp());
        
        auto outcome = s3_client_->PutObject(request);
        if (outcome.IsSuccess()) {
            return true;
        }
        
        // Check if lock exists and is expired
        if (object_exists(lock_key)) {
            int delay_ms = RETRY_BASE_DELAY_MS * (1 << (attempt - 1));
            std::cerr << "Lock " << lock_key << " held, retrying after " 
                      << delay_ms << "ms (attempt " << attempt << "/" 
                      << MAX_LOCK_RETRIES << ")" << std::endl;
            std::this_thread::sleep_for(std::chrono::milliseconds(delay_ms));
            continue;
        }
        
        std::cerr << "Failed to acquire lock: " << outcome.GetError().GetMessage() << std::endl;
    }
    
    std::cerr << "Failed to acquire lock after " << MAX_LOCK_RETRIES << " attempts" << std::endl;
    return false;
}

bool S3Stor::release_lock(const std::string& lock_key) {
    return delete_object(lock_key);
}

bool S3Stor::upload_block(const std::string& hash, const std::vector<uint8_t>& data) {
    std::string key = "blocks/" + hash;
    
    if (object_exists(key)) {
        std::cout << "Block exists: " << hash << std::endl;
        return true;
    }
    
    if (!put_object(key, data)) {
        std::cerr << "Failed to upload block: " << hash << std::endl;
        return false;
    }
    
    std::cout << "Uploaded block: " << hash << std::endl;
    return true;
}

bool S3Stor::update_catalog(const FileMap& fm, const std::string& map_key) {
    std::string hostname = get_hostname();
    std::string lock_key = "locks/global/catalog.lock";
    
    if (!acquire_lock(lock_key, hostname)) {
        std::cerr << "Failed to acquire catalog lock" << std::endl;
        return false;
    }
    
    // Get existing catalog
    std::vector<CatalogEntry> catalog;
    std::string catalog_data = get_object(config_.catalog_key);
    
    if (!catalog_data.empty()) {
        try {
            auto json_catalog = nlohmann::json::parse(catalog_data);
            for (const auto& entry_json : json_catalog) {
                catalog.push_back(CatalogEntry::from_json(entry_json));
            }
        } catch (const std::exception& e) {
            std::cerr << "Failed to parse catalog: " << e.what() << std::endl;
        }
    } else {
        std::cout << "Global catalog not found, creating new" << std::endl;
    }
    
    // Update catalog
    std::vector<CatalogEntry> new_catalog;
    for (const auto& entry : catalog) {
        if (entry.file_name != fm.file_name) {
            new_catalog.push_back(entry);
        }
    }
    
    CatalogEntry new_entry;
    new_entry.file_name = fm.file_name;
    new_entry.file_size = fm.file_size;
    new_entry.map_key = map_key;
    new_catalog.push_back(new_entry);
    
    // Save catalog
    nlohmann::json json_catalog = nlohmann::json::array();
    for (const auto& entry : new_catalog) {
        json_catalog.push_back(entry.to_json());
    }
    
    std::string json_str = json_catalog.dump(2);
    bool result = put_object(config_.catalog_key, json_str);
    
    release_lock(lock_key);
    return result;
}

bool S3Stor::sync_file(const std::string& full_path, const std::string& base_dir) {
    std::string rel_path = get_relative_path(full_path, base_dir);
    
    std::ifstream file(full_path, std::ios::binary);
    if (!file) {
        std::cerr << "Failed to open file: " << full_path << std::endl;
        return false;
    }
    
    file.seekg(0, std::ios::end);
    int64_t file_size = file.tellg();
    file.seekg(0, std::ios::beg);
    
    std::vector<std::string> blocks;
    std::vector<uint8_t> buffer(config_.block_size);
    
    while (file.read(reinterpret_cast<char*>(buffer.data()), config_.block_size) || file.gcount() > 0) {
        size_t bytes_read = file.gcount();
        std::vector<uint8_t> block_data(buffer.begin(), buffer.begin() + bytes_read);
        
        std::string block_hash = hash_block(block_data);
        if (!upload_block(block_hash, block_data)) {
            std::cerr << "Failed to upload block for " << full_path << std::endl;
            return false;
        }
        blocks.push_back(block_hash);
    }
    
    FileMap fm;
    fm.file_name = rel_path;
    fm.file_size = file_size;
    fm.block_size = config_.block_size;
    fm.blocks = blocks;
    
    std::string map_key = "maps/" + rel_path + ".json";
    std::string hostname = get_hostname();
    std::string lock_key = "locks/global/" + rel_path + ".lock";
    
    if (!acquire_lock(lock_key, hostname)) {
        std::cerr << "Failed to acquire lock for " << rel_path << std::endl;
        return false;
    }
    
    std::string map_json = fm.to_json().dump();
    bool success = put_object(map_key, map_json);
    
    if (success) {
        success = update_catalog(fm, map_key);
    }
    
    release_lock(lock_key);
    
    if (success) {
        std::cout << "Synced " << rel_path << " (" << file_size << " bytes)" << std::endl;
    }
    
    return success;
}

bool S3Stor::sync_dir(const std::string& root) {
    auto files = list_directory_files(root);
    bool all_success = true;
    
    for (const auto& file_path : files) {
        std::cout << "Syncing: " << file_path << std::endl;
        if (!sync_file(file_path, root)) {
            std::cerr << "Failed to sync file: " << file_path << std::endl;
            all_success = false;
        }
    }
    
    return all_success;
}

void S3Stor::list_files() {
    std::string hostname = get_hostname();
    
    // List snapshots
    auto snapshot_keys = list_objects(hostname + "/snapshots/");
    std::vector<std::string> snapshots;
    
    for (const auto& key : snapshot_keys) {
        if (key.find("/catalog.json") != std::string::npos) {
            size_t start = key.find("/snapshots/") + 11;
            size_t end = key.find("/catalog.json");
            if (start != std::string::npos && end != std::string::npos) {
                snapshots.push_back(key.substr(start, end - start));
            }
        }
    }
    
    if (!snapshots.empty()) {
        std::cout << "Available snapshots:" << std::endl;
        for (const auto& snapshot : snapshots) {
            std::cout << "- " << snapshot << std::endl;
        }
    }
    
    // List global catalog
    std::string catalog_data = get_object(config_.catalog_key);
    
    if (catalog_data.empty()) {
        std::cout << "Global catalog not found, creating new ..." << std::endl;
        nlohmann::json empty_catalog = nlohmann::json::array();
        put_object(config_.catalog_key, empty_catalog.dump(2));
        catalog_data = "[]";
    }
    
    try {
        auto json_catalog = nlohmann::json::parse(catalog_data);
        std::cout << "Files in global catalog:" << std::endl;
        for (const auto& entry_json : json_catalog) {
            auto entry = CatalogEntry::from_json(entry_json);
            std::cout << "- " << entry.file_name << " (" << entry.file_size << " bytes)" << std::endl;
        }
    } catch (const std::exception& e) {
        std::cerr << "Failed to parse global catalog: " << e.what() << std::endl;
    }
}

void S3Stor::list_snapshot_files(const std::string& snapshot_id) {
    std::string hostname = get_hostname();
    std::string snapshot_catalog_key = hostname + "/snapshots/" + snapshot_id + "/catalog.json";
    
    std::string catalog_data = get_object(snapshot_catalog_key);
    if (catalog_data.empty()) {
        std::cerr << "Snapshot catalog " << snapshot_id << " not found" << std::endl;
        return;
    }
    
    try {
        auto json_catalog = nlohmann::json::parse(catalog_data);
        auto snapshot = SnapshotCatalog::from_json(json_catalog);
        
        std::cout << "Files in snapshot " << snapshot.snapshot_id 
                  << " (created " << snapshot.timestamp 
                  << " by " << snapshot.computer_id << "):" << std::endl;
        
        for (const auto& entry : snapshot.files) {
            std::cout << "- " << entry.file_name << " (" << entry.file_size << " bytes)" << std::endl;
        }
    } catch (const std::exception& e) {
        std::cerr << "Failed to parse snapshot catalog: " << e.what() << std::endl;
    }
}

bool S3Stor::get_file(const std::string& snapshot_id, const std::string& file_name, 
                      const std::string& output_dir) {
    std::string hostname = get_hostname();
    std::string map_key;
    
    if (!snapshot_id.empty()) {
        map_key = hostname + "/snapshots/" + snapshot_id + "/maps/" + file_name + ".json";
    } else {
        map_key = "maps/" + file_name + ".json";
    }
    
    std::string map_data = get_object(map_key);
    if (map_data.empty()) {
        std::cerr << "File map not found for " << file_name << std::endl;
        return false;
    }
    
    FileMap fm;
    try {
        auto json_map = nlohmann::json::parse(map_data);
        fm = FileMap::from_json(json_map);
    } catch (const std::exception& e) {
        std::cerr << "Failed to parse file map: " << e.what() << std::endl;
        return false;
    }
    
    fs::create_directories(output_dir);
    fs::path output_path = fs::path(output_dir) / fs::path(file_name).filename();
    
    std::ofstream output_file(output_path, std::ios::binary);
    if (!output_file) {
        std::cerr << "Failed to create output file: " << output_path << std::endl;
        return false;
    }
    
    for (const auto& block_hash : fm.blocks) {
        std::string block_key = "blocks/" + block_hash;
        auto block_data = get_object_binary(block_key);
        
        if (block_data.empty()) {
            std::cerr << "Failed to get block: " << block_hash << std::endl;
            return false;
        }
        
        output_file.write(reinterpret_cast<const char*>(block_data.data()), block_data.size());
    }
    
    std::cout << "File reconstructed to: " << output_path << std::endl;
    return true;
}

void S3Stor::get_file_map(const std::string& snapshot_id, const std::string& file_name) {
    std::string hostname = get_hostname();
    std::string map_key;
    
    if (!snapshot_id.empty()) {
        map_key = hostname + "/snapshots/" + snapshot_id + "/maps/" + file_name + ".json";
    } else {
        map_key = "maps/" + file_name + ".json";
    }
    
    std::string map_data = get_object(map_key);
    if (map_data.empty()) {
        std::cerr << "File map not found for " << file_name << std::endl;
        return;
    }
    
    try {
        auto json_map = nlohmann::json::parse(map_data);
        auto fm = FileMap::from_json(json_map);
        
        std::cout << "File Map for " << file_name << ":" << std::endl;
        std::cout << "  File Name: " << fm.file_name << std::endl;
        std::cout << "  File Size: " << fm.file_size << " bytes" << std::endl;
        std::cout << "  Block Size: " << fm.block_size << " bytes" << std::endl;
        std::cout << "  Blocks:" << std::endl;
        
        for (size_t i = 0; i < fm.blocks.size(); ++i) {
            std::cout << "    " << (i + 1) << ": " << fm.blocks[i] << std::endl;
        }
    } catch (const std::exception& e) {
        std::cerr << "Failed to parse file map: " << e.what() << std::endl;
    }
}

bool S3Stor::create_snapshot(const std::string& dir, const std::string& snapshot_id,
                             const std::string& hostname, 
                             const std::vector<std::string>& changed_files) {
    SnapshotCatalog snapshot_catalog;
    snapshot_catalog.snapshot_id = snapshot_id;
    snapshot_catalog.timestamp = get_current_timestamp();
    snapshot_catalog.computer_id = hostname;
    
    std::vector<std::string> files_to_process;
    
    if (!changed_files.empty()) {
        for (const auto& rel_path : changed_files) {
            fs::path full_path = fs::path(dir) / rel_path;
            if (fs::exists(full_path) && fs::is_regular_file(full_path)) {
                files_to_process.push_back(full_path.string());
            } else {
                std::cerr << "Skipping invalid or directory file: " << full_path << std::endl;
            }
        }
    } else {
        files_to_process = list_directory_files(dir);
    }
    
    for (const auto& full_path : files_to_process) {
        std::string rel_path = get_relative_path(full_path, dir);
        std::cout << "Processing for snapshot: " << full_path << std::endl;
        
        std::ifstream file(full_path, std::ios::binary);
        if (!file) {
            std::cerr << "Failed to open file: " << full_path << std::endl;
            continue;
        }
        
        file.seekg(0, std::ios::end);
        int64_t file_size = file.tellg();
        file.seekg(0, std::ios::beg);
        
        std::string lock_key = "locks/" + hostname + "/snapshots/" + snapshot_id + "/" + rel_path + ".lock";
        if (!acquire_lock(lock_key, hostname)) {
            std::cerr << "Skipping file " << rel_path << " due to lock failure" << std::endl;
            continue;
        }
        
        std::vector<std::string> blocks;
        std::vector<uint8_t> buffer(config_.block_size);
        
        while (file.read(reinterpret_cast<char*>(buffer.data()), config_.block_size) || file.gcount() > 0) {
            size_t bytes_read = file.gcount();
            std::vector<uint8_t> block_data(buffer.begin(), buffer.begin() + bytes_read);
            
            std::string block_hash = hash_block(block_data);
            if (!upload_block(block_hash, block_data)) {
                std::cerr << "Failed to upload block for " << full_path << std::endl;
                break;
            }
            blocks.push_back(block_hash);
        }
        
        FileMap fm;
        fm.file_name = rel_path;
        fm.file_size = file_size;
        fm.block_size = config_.block_size;
        fm.blocks = blocks;
        
        std::string map_key = hostname + "/snapshots/" + snapshot_id + "/maps/" + rel_path + ".json";
        std::string map_json = fm.to_json().dump();
        
        if (!put_object(map_key, map_json)) {
            std::cerr << "Failed to put map object for " << full_path << std::endl;
            release_lock(lock_key);
            continue;
        }
        
        CatalogEntry entry;
        entry.file_name = rel_path;
        entry.file_size = file_size;
        entry.map_key = map_key;
        snapshot_catalog.files.push_back(entry);
        
        release_lock(lock_key);
    }
    
    std::string snapshot_catalog_key = hostname + "/snapshots/" + snapshot_id + "/catalog.json";
    std::string catalog_json = snapshot_catalog.to_json().dump(2);
    
    if (!put_object(snapshot_catalog_key, catalog_json)) {
        std::cerr << "Failed to put snapshot catalog" << std::endl;
        return false;
    }
    
    std::cout << "Snapshot " << snapshot_id << " created with " 
              << snapshot_catalog.files.size() << " files" << std::endl;
    return true;
}

bool S3Stor::delete_snapshot(const std::string& snapshot_id) {
    std::string hostname = get_hostname();
    std::string snapshot_catalog_key = hostname + "/snapshots/" + snapshot_id + "/catalog.json";
    
    std::string catalog_data = get_object(snapshot_catalog_key);
    if (catalog_data.empty()) {
        std::cerr << "Snapshot " << snapshot_id << " not found" << std::endl;
        return false;
    }
    
    SnapshotCatalog snapshot;
    try {
        auto json_catalog = nlohmann::json::parse(catalog_data);
        snapshot = SnapshotCatalog::from_json(json_catalog);
    } catch (const std::exception& e) {
        std::cerr << "Failed to parse snapshot catalog: " << e.what() << std::endl;
        return false;
    }
    
    // Delete file maps
    for (const auto& entry : snapshot.files) {
        delete_object(entry.map_key);
    }
    
    // Delete catalog
    delete_object(snapshot_catalog_key);
    
    // Clean up locks
    auto lock_keys = list_objects("locks/" + hostname + "/snapshots/" + snapshot_id + "/");
    for (const auto& lock_key : lock_keys) {
        delete_object(lock_key);
    }
    
    std::cout << "Snapshot " << snapshot_id << " deleted" << std::endl;
    return true;
}

void S3Stor::cleanup_blocks(const std::string& owner) {
    std::string cleanup_lock_key = "locks/global/cleanup.lock";
    if (!acquire_lock(cleanup_lock_key, owner)) {
        std::cerr << "Failed to acquire cleanup lock" << std::endl;
        return;
    }
    
    std::unordered_set<std::string> referenced_blocks;
    
    // Scan snapshot catalogs
    auto snapshot_keys = list_objects(owner + "/snapshots/");
    for (const auto& key : snapshot_keys) {
        if (key.find("/catalog.json") != std::string::npos) {
            std::string catalog_data = get_object(key);
            if (catalog_data.empty()) continue;
            
            try {
                auto json_catalog = nlohmann::json::parse(catalog_data);
                auto snapshot = SnapshotCatalog::from_json(json_catalog);
                
                for (const auto& entry : snapshot.files) {
                    std::string map_data = get_object(entry.map_key);
                    if (!map_data.empty()) {
                        auto json_map = nlohmann::json::parse(map_data);
                        auto fm = FileMap::from_json(json_map);
                        for (const auto& block_hash : fm.blocks) {
                            referenced_blocks.insert(block_hash);
                        }
                    }
                }
            } catch (const std::exception& e) {
                std::cerr << "Error processing snapshot: " << e.what() << std::endl;
            }
        }
    }
    
    // Scan global catalog
    std::string global_catalog_data = get_object(config_.catalog_key);
    if (!global_catalog_data.empty()) {
        try {
            auto json_catalog = nlohmann::json::parse(global_catalog_data);
            for (const auto& entry_json : json_catalog) {
                auto entry = CatalogEntry::from_json(entry_json);
                std::string map_data = get_object(entry.map_key);
                if (!map_data.empty()) {
                    auto json_map = nlohmann::json::parse(map_data);
                    auto fm = FileMap::from_json(json_map);
                    for (const auto& block_hash : fm.blocks) {
                        referenced_blocks.insert(block_hash);
                    }
                }
            }
        } catch (const std::exception& e) {
            std::cerr << "Error processing global catalog: " << e.what() << std::endl;
        }
    }
    
    // Delete unreferenced blocks
    auto block_keys = list_objects("blocks/");
    int deleted_blocks = 0;
    
    for (const auto& block_key : block_keys) {
        std::string block_hash = block_key.substr(7); // Remove "blocks/" prefix
        if (referenced_blocks.find(block_hash) == referenced_blocks.end()) {
            if (delete_object(block_key)) {
                std::cout << "Deleted unreferenced block: " << block_hash << std::endl;
                deleted_blocks++;
            }
        }
    }
    
    release_lock(cleanup_lock_key);
    std::cout << "Block cleanup completed: " << deleted_blocks << " blocks deleted" << std::endl;
}

bool S3Stor::delete_file(const std::string& owner, const std::string& file_name) {
    // Acquire global catalog lock
    std::string catalog_lock_key = "locks/global/catalog.lock";
    if (!acquire_lock(catalog_lock_key, owner)) {
        std::cerr << "Failed to acquire catalog lock" << std::endl;
        return false;
    }
    
    // Read global catalog
    std::string catalog_data = get_object(config_.catalog_key);
    if (catalog_data.empty()) {
        std::cout << "File " << file_name << " not found in global catalog" << std::endl;
        release_lock(catalog_lock_key);
        return false;
    }
    
    std::vector<CatalogEntry> catalog;
    CatalogEntry* target_entry = nullptr;
    
    try {
        auto json_catalog = nlohmann::json::parse(catalog_data);
        for (const auto& entry_json : json_catalog) {
            catalog.push_back(CatalogEntry::from_json(entry_json));
        }
    } catch (const std::exception& e) {
        std::cerr << "Failed to parse global catalog: " << e.what() << std::endl;
        release_lock(catalog_lock_key);
        return false;
    }
    
    // Find target file
    for (auto& entry : catalog) {
        if (entry.file_name == file_name) {
            target_entry = &entry;
            break;
        }
    }
    
    if (!target_entry) {
        std::cout << "File " << file_name << " not found in global catalog" << std::endl;
        release_lock(catalog_lock_key);
        return false;
    }
    
    // Acquire lock for file map deletion
    std::string lock_key = "locks/global/" + file_name + ".lock";
    if (!acquire_lock(lock_key, owner)) {
        std::cerr << "Failed to acquire lock for " << file_name << std::endl;
        release_lock(catalog_lock_key);
        return false;
    }
    
    // Delete file map
    if (!delete_object(target_entry->map_key)) {
        std::cerr << "Failed to delete file map for " << file_name << std::endl;
        release_lock(lock_key);
        release_lock(catalog_lock_key);
        return false;
    }
    
    // Update global catalog
    std::vector<CatalogEntry> new_catalog;
    for (const auto& entry : catalog) {
        if (entry.file_name != file_name) {
            new_catalog.push_back(entry);
        }
    }
    
    nlohmann::json json_catalog = nlohmann::json::array();
    for (const auto& entry : new_catalog) {
        json_catalog.push_back(entry.to_json());
    }
    
    std::string json_str = json_catalog.dump(2);
    if (!put_object(config_.catalog_key, json_str)) {
        std::cerr << "Failed to update global catalog" << std::endl;
        release_lock(lock_key);
        release_lock(catalog_lock_key);
        return false;
    }
    
    release_lock(lock_key);
    release_lock(catalog_lock_key);
    
    std::cout << "Deleted file: " << file_name << std::endl;
    
    // Cleanup unreferenced blocks
    cleanup_blocks(owner);
    
    return true;
}

} // namespace s3stor
