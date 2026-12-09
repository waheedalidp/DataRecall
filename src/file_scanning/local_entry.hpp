#pragma once

#include "file_metadata.hpp"

#include <filesystem>
#include <system_error>
#include <vector>

namespace datarecall::detail {

enum class EntryType { directory, regular, link, other };

class EntryMetadata {
public:
    EntryType type = EntryType::other;
    std::uint64_t device = 0;
    std::uint64_t identity = 0;
    std::uintmax_t size = 0;
    FileTimestamp modified;
    FileTimestamp changed;
    std::optional<FileTimestamp> birth;

    bool sameIdentity(const EntryMetadata& other) const noexcept;
    bool sameObservation(const EntryMetadata& other) const noexcept;
};

// Owns an entry opened without dereferencing its final component.
class LocalEntry {
public:
    LocalEntry() = default;
    ~LocalEntry();
    LocalEntry(LocalEntry&& other) noexcept;
    LocalEntry& operator=(LocalEntry&& other) = delete;
    LocalEntry(const LocalEntry&) = delete;
    LocalEntry& operator=(const LocalEntry&) = delete;

    static LocalEntry openRoot(const std::filesystem::path& absolute, std::error_code& error);
    LocalEntry openChild(const std::filesystem::path& name, std::error_code& error) const;
    EntryMetadata metadata(std::error_code& error) const;
    std::filesystem::path guardedPath() const;

private:
#ifdef _WIN32
    explicit LocalEntry(void* handle, std::filesystem::path path);
    static LocalEntry openPath(std::filesystem::path path, std::error_code& error);
    std::vector<LocalEntry> ancestors_;
    void* handle_ = nullptr;
    std::filesystem::path path_;
#elif defined(__linux__)
    explicit LocalEntry(int descriptor);
    int descriptor_ = -1;
#endif
};

}  // namespace datarecall::detail
