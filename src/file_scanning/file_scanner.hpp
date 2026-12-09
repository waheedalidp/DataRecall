#pragma once

#include "file_metadata.hpp"
#include "general_tree.hpp"
#include "hash_table.hpp"
#include "queue.hpp"
#include "sha256.hpp"

#include <chrono>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace datarecall {

class FileRecord {
public:
    std::filesystem::path name;
    std::filesystem::path relativePath;
    std::uintmax_t size;
    FileTimestamp modifiedAt;
    std::chrono::system_clock::time_point scannedAt;
    std::optional<std::string> fingerprint;
};

class ScanIssue {
public:
    std::filesystem::path relativePath;
    std::string message;
};

class CapturePolicy {
public:
    std::size_t maxBytes = 0;
    std::function<bool(const std::filesystem::path&, std::string_view)> select;
};

class CapturedBytes {
public:
    bool selected = false;
    bool overLimit = false;
    std::vector<unsigned char> data;
};

class FileObservation {
public:
    std::optional<FileRecord> file;
    CapturedBytes bytes;
    std::string error;
    bool interrupted = false;
};

using FileVisitor = std::function<void(const FileRecord&, const CapturedBytes&)>;

class ScanResult {
public:
    std::filesystem::path root;
    std::chrono::system_clock::time_point startedAt;
    std::chrono::steady_clock::duration elapsed{};
    std::vector<FileRecord> files;
    std::vector<ScanIssue> issues;
    std::size_t fingerprinted = 0;
    std::size_t skippedEntries = 0;
    bool interrupted = false;

    bool complete() const noexcept;
    std::optional<DirectoryIdentity> directoryIdentity;
    bool directoryIdentityAmbiguous = false;
    const dsa::GeneralTree& hierarchy() const noexcept;
    const dsa::HashTable& fingerprintIndex() const noexcept;
    const std::vector<std::string>& distinctFingerprints() const noexcept;

private:
    friend class FileScanner;
    std::unique_ptr<dsa::GeneralTree> hierarchy_ = std::make_unique<dsa::GeneralTree>();
    std::unique_ptr<dsa::HashTable> index_ = std::make_unique<dsa::HashTable>();
    std::vector<std::string> distinctFingerprints_;
};

class FileScanner {
public:
    ScanResult scan(const std::filesystem::path& authorizedRoot,
                    const CancelCheck& cancelled = {}, const CapturePolicy& capture = {},
                    const FileVisitor& visit = {}) const;
    FileObservation inspect(const std::filesystem::path& authorizedFile,
                            const CancelCheck& cancelled = {},
                            const CapturePolicy& capture = {}) const;
    // Queue payloads are UTF-8 paths already authorized by the caller.
    std::optional<ScanResult> scanNext(dsa::Queue& authorizedRoots,
                                       const CancelCheck& cancelled = {}) const;

private:
    void scanRoot(ScanResult& result, const CancelCheck& cancelled,
                  const CapturePolicy& capture, const FileVisitor& visit) const;
};

}  // namespace datarecall
