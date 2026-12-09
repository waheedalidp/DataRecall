#include "local_entry.hpp"

#include <utility>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__linux__)
#include <cerrno>
#include <fcntl.h>
#include <linux/openat2.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

namespace datarecall::detail {
namespace fs = std::filesystem;

bool EntryMetadata::sameIdentity(const EntryMetadata& other) const noexcept
{
    return type == other.type && device == other.device && identity == other.identity;
}

bool EntryMetadata::sameObservation(const EntryMetadata& other) const noexcept
{
    return sameIdentity(other) && size == other.size && modified == other.modified &&
           changed == other.changed;
}

namespace {

bool localName(const fs::path& name)
{
    if (name.empty() || name != name.filename() || name == "." || name == ".." ||
        name.native().find(fs::path::value_type{}) != fs::path::string_type::npos) {
        return false;
    }
#ifdef _WIN32
    return name.native().find(L':') == fs::path::string_type::npos;
#else
    return true;
#endif
}

bool validAbsolute(const fs::path& path)
{
    if (!path.is_absolute()) {
        return false;
    }
    for (const auto& component : path.relative_path()) {
        if (!component.empty() && component != "." && !localName(component)) {
            return false;
        }
    }
    return true;
}

#ifdef _WIN32
FileTimestamp timestamp(LARGE_INTEGER value)
{
    constexpr std::int64_t ticksPerSecond = 10000000;
    constexpr std::int64_t epochOffset = 11644473600;
    return {value.QuadPart / ticksPerSecond - epochOffset,
            static_cast<std::int32_t>((value.QuadPart % ticksPerSecond) * 100)};
}
#endif

}  // namespace

#ifdef _WIN32

LocalEntry::LocalEntry(void* handle, fs::path path)
    : handle_(handle), path_(std::move(path)) {}

LocalEntry::LocalEntry(LocalEntry&& other) noexcept
    : ancestors_(std::move(other.ancestors_)), handle_(std::exchange(other.handle_, nullptr)),
      path_(std::move(other.path_)) {}

LocalEntry::~LocalEntry()
{
    if (handle_) {
        CloseHandle(handle_);
    }
}

LocalEntry LocalEntry::openPath(fs::path path, std::error_code& error)
{
    // Keep the scanned path stable by holding ancestor handles without write/delete sharing.
    HANDLE handle = CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ, nullptr,
                                OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS |
                                FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        error = {static_cast<int>(GetLastError()), std::system_category()};
        return {};
    }
    return LocalEntry(handle, std::move(path));
}

LocalEntry LocalEntry::openRoot(const fs::path& absolute, std::error_code& error)
{
    if (!validAbsolute(absolute) || absolute.root_name().native().size() != 2) {
        error = std::make_error_code(std::errc::invalid_argument);
        return {};
    }
    auto driveRoot = absolute.root_path();
    driveRoot.make_preferred();
    const auto drive = GetDriveTypeW(driveRoot.c_str());
    if (drive != DRIVE_FIXED && drive != DRIVE_REMOVABLE && drive != DRIVE_RAMDISK &&
        drive != DRIVE_CDROM) {
        error = std::make_error_code(std::errc::operation_not_supported);
        return {};
    }

    // The returned root retains the guard for each ancestor.
    std::vector<LocalEntry> parents;
    fs::path path = LR"(\\?\)" + driveRoot.native();
    parents.push_back(openPath(path, error));
    for (const auto& component : absolute.relative_path()) {
        if (error) {
            return {};
        }
        if (component.empty() || component == ".") {
            continue;
        }
        if (parents.back().metadata(error).type != EntryType::directory) {
            if (!error) {
                error = std::make_error_code(std::errc::not_a_directory);
            }
            return {};
        }
        path /= component;
        parents.push_back(openPath(path, error));
    }
    if (error) {
        return {};
    }
    LocalEntry root(std::move(parents.back()));
    parents.pop_back();
    root.ancestors_ = std::move(parents);
    return root;
}

LocalEntry LocalEntry::openChild(const fs::path& name, std::error_code& error) const
{
    if (!localName(name)) {
        error = std::make_error_code(std::errc::invalid_argument);
        return {};
    }
    return openPath(path_ / name, error);
}

EntryMetadata LocalEntry::metadata(std::error_code& error) const
{
    BY_HANDLE_FILE_INFORMATION info{};
    FILE_BASIC_INFO basic{};
    if (!GetFileInformationByHandle(handle_, &info) ||
        !GetFileInformationByHandleEx(handle_, FileBasicInfo, &basic,
                                      static_cast<DWORD>(sizeof(basic)))) {
        error = {static_cast<int>(GetLastError()), std::system_category()};
        return {};
    }

    EntryMetadata result;
    if (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) {
        result.type = EntryType::link;
    } else if (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
        result.type = EntryType::directory;
    } else if (GetFileType(handle_) == FILE_TYPE_DISK) {
        result.type = EntryType::regular;
    }
    result.device = info.dwVolumeSerialNumber;
    result.identity = (static_cast<std::uint64_t>(info.nFileIndexHigh) << 32) | info.nFileIndexLow;
    result.size = (static_cast<std::uint64_t>(info.nFileSizeHigh) << 32) | info.nFileSizeLow;
    result.modified = timestamp(basic.LastWriteTime);
    result.changed = timestamp(basic.ChangeTime);
    if (basic.CreationTime.QuadPart > 0) {
        result.birth = timestamp(basic.CreationTime);
    }
    return result;
}

fs::path LocalEntry::guardedPath() const
{
    return path_;
}

#elif defined(__linux__)

LocalEntry::LocalEntry(int descriptor) : descriptor_(descriptor) {}

LocalEntry::LocalEntry(LocalEntry&& other) noexcept
    : descriptor_(std::exchange(other.descriptor_, -1)) {}

LocalEntry::~LocalEntry()
{
    if (descriptor_ >= 0) {
        close(descriptor_);
    }
}

LocalEntry LocalEntry::openRoot(const fs::path& absolute, std::error_code& error)
{
    if (!validAbsolute(absolute)) {
        error = std::make_error_code(std::errc::invalid_argument);
        return {};
    }

    constexpr int flags = O_PATH | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC;
    int descriptor = open("/", flags);
    for (const auto& component : absolute.relative_path()) {
        if (descriptor < 0) {
            break;
        }
        if (component.empty() || component == ".") {
            continue;
        }
        LocalEntry previous(descriptor);
        descriptor = openat(previous.descriptor_, component.c_str(), flags);
        if (descriptor < 0) {
            error = {errno, std::generic_category()};
            return {};
        }
    }
    if (descriptor < 0) {
        error = {errno, std::generic_category()};
    }
    return LocalEntry(descriptor);
}

LocalEntry LocalEntry::openChild(const fs::path& name, std::error_code& error) const
{
    if (!localName(name)) {
        error = std::make_error_code(std::errc::invalid_argument);
        return {};
    }
    // Open the entry itself, even if it's a link, and reject mount crossings below the root.
    struct open_how how {};
    how.flags = O_PATH | O_NOFOLLOW | O_CLOEXEC;
    how.resolve = RESOLVE_BENEATH | RESOLVE_NO_SYMLINKS | RESOLVE_NO_XDEV;
    const auto descriptor = static_cast<int>(
        syscall(SYS_openat2, descriptor_, name.c_str(), &how, sizeof(how)));
    if (descriptor < 0) {
        error = {errno, std::generic_category()};
    }
    return LocalEntry(descriptor);
}

EntryMetadata LocalEntry::metadata(std::error_code& error) const
{
    struct stat info {};
    if (fstat(descriptor_, &info) != 0) {
        error = {errno, std::generic_category()};
        return {};
    }

    EntryMetadata result;
    if (S_ISLNK(info.st_mode)) {
        result.type = EntryType::link;
    } else if (S_ISDIR(info.st_mode)) {
        result.type = EntryType::directory;
    } else if (S_ISREG(info.st_mode)) {
        result.type = EntryType::regular;
    }
    result.device = static_cast<std::uint64_t>(info.st_dev);
    result.identity = static_cast<std::uint64_t>(info.st_ino);
    result.size = static_cast<std::uintmax_t>(info.st_size);
    result.modified = {static_cast<std::int64_t>(info.st_mtim.tv_sec),
                       static_cast<std::int32_t>(info.st_mtim.tv_nsec)};
    result.changed = {static_cast<std::int64_t>(info.st_ctim.tv_sec),
                      static_cast<std::int32_t>(info.st_ctim.tv_nsec)};
    if (result.type == EntryType::directory) {
        struct statx details {};
        if (statx(descriptor_, "", AT_EMPTY_PATH, STATX_BTIME, &details) == 0 &&
            (details.stx_mask & STATX_BTIME) != 0) {
            result.birth = FileTimestamp{details.stx_btime.tv_sec,
                                         static_cast<std::int32_t>(details.stx_btime.tv_nsec)};
        }
    }
    return result;
}

fs::path LocalEntry::guardedPath() const
{
    return fs::path("/proc/self/fd") / std::to_string(descriptor_);
}

#endif

}  // namespace datarecall::detail
