#include "observation_history.hpp"
#include "local_entry.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <utility>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace datarecall {
namespace {
namespace fs = std::filesystem;

constexpr std::string_view magic = "DATARECALL-HISTORY 1\n";
constexpr std::size_t maxBytes = 8 * 1024 * 1024;
constexpr std::size_t checksumBytes = 64;
constexpr std::size_t maxSnapshotRecords = 4096;

[[noreturn]] void corrupt()
{
    throw std::invalid_argument("Invalid, unsupported, or damaged observation history");
}

class Encoder {
public:
    void raw(std::string_view value)
    {
        if (value.size() > maxBytes - checksumBytes - bytes.size()) {
            throw std::runtime_error("History byte limit reached");
        }
        bytes.append(value);
    }

    void word(std::uint64_t value)
    {
        std::array<char, 8> encoded{};
        for (auto& byte : encoded) {
            byte = static_cast<char>(value & 255U);
            value >>= 8;
        }
        raw({encoded.data(), encoded.size()});
    }

    void string(std::string_view value)
    {
        word(value.size());
        raw(value);
    }

    std::string bytes;
};

class Decoder {
public:
    explicit Decoder(std::string_view source) : bytes_(source) {}

    std::string_view raw(std::size_t size)
    {
        if (size > bytes_.size()) {
            corrupt();
        }
        const auto content = bytes_.substr(0, size);
        bytes_.remove_prefix(size);
        return content;
    }

    std::uint64_t word()
    {
        std::uint64_t value = 0;
        const auto encoded = raw(8);
        for (unsigned offset = 0; offset < 8; ++offset) {
            value |= static_cast<std::uint64_t>(static_cast<unsigned char>(encoded[offset])) <<
                     (8U * offset);
        }
        return value;
    }

    std::size_t bound(std::size_t maximum)
    {
        const auto value = word();
        if (value > maximum) {
            corrupt();
        }
        return static_cast<std::size_t>(value);
    }

    bool flag() { return bound(1) != 0; }

    std::string string(std::size_t limit) { return std::string(raw(bound(limit))); }
    bool empty() const noexcept { return bytes_.empty(); }

private:
    std::string_view bytes_;
};

std::int64_t signedNumber(const std::string& text)
{
    std::int64_t result = 0;
    const auto end = text.data() + text.size();
    const auto parsed = std::from_chars(text.data(), end, result);
    if (parsed.ec != std::errc{} || parsed.ptr != end) {
        corrupt();
    }
    return result;
}

void encodeMatches(Encoder& out, const std::vector<ObservedLocation>& matches, bool visual)
{
    out.word(matches.size());
    for (const auto& match : matches) {
        out.string(match.path);
        out.word(match.known);
        if (visual) {
            out.word(*match.distance);
        }
    }
}

std::vector<ObservedLocation> decodeMatches(Decoder& in, bool visual)
{
    const auto count = in.bound(256);
    std::vector<ObservedLocation> matches;
    for (std::size_t index = 0; index < count; ++index) {
        ObservedLocation match;
        match.path = in.string(4096);
        match.known = in.flag();
        if (visual) {
            match.distance = static_cast<unsigned>(in.bound(64));
        }
        matches.push_back(std::move(match));
    }
    return matches;
}

void encodeObservation(Encoder& out, const Observation& record)
{
    out.string(record.id);
    out.string(record.referenceId);
    out.string(record.sha256);
    out.string(record.scopeId);
    out.string(record.configuration);
    out.word(record.identity.has_value());
    if (record.identity) {
        out.word(record.identity->device);
        out.word(record.identity->object);
        out.word(record.identity->birth.has_value());
        if (record.identity->birth) {
            out.string(std::to_string(record.identity->birth->seconds));
            out.word(static_cast<std::uint64_t>(record.identity->birth->nanoseconds));
        }
    }
    out.word(record.identityAmbiguous);
    out.word(static_cast<unsigned>(record.policy));
    if (record.threshold) {
        out.word(*record.threshold);
        out.string(record.algorithm);
        out.word(record.perceptual.has_value());
        if (record.perceptual) {
            out.word(*record.perceptual);
        }
    }
    out.word(static_cast<std::uint64_t>(record.startedMs));
    out.word(static_cast<std::uint64_t>(record.completedMs));
    out.word(static_cast<unsigned>(record.state));
    out.word(record.checked);
    out.word(record.interrupted);
    encodeMatches(out, record.exact, false);
    encodeMatches(out, record.visual, true);
    out.word(record.gaps.size());
    for (const auto& gap : record.gaps) {
        out.string(gap.path);
        out.string(gap.reason);
    }
}

Observation decodeObservation(Decoder& in)
{
    Observation value;
    value.id = in.string(32);
    value.referenceId = in.string(32);
    value.sha256 = in.string(64);
    value.scopeId = in.string(64);
    value.configuration = in.string(4096);
    if (in.flag()) {
        DirectoryIdentity id;
        id.device = in.word();
        id.object = in.word();
        if (in.flag()) {
            const auto seconds = signedNumber(in.string(24));
            const auto fraction = static_cast<std::int32_t>(in.bound(999999999));
            id.birth = FileTimestamp{seconds, fraction};
        }
        value.identity = id;
    }
    value.identityAmbiguous = in.flag();
    value.policy = static_cast<VerificationPolicy>(in.bound(1));
    if (value.policy == VerificationPolicy::exactAndVisual) {
        value.threshold = static_cast<unsigned>(in.bound(64));
        value.algorithm = in.string(64);
        if (in.flag()) {
            value.perceptual = in.word();
        }
    }
    const auto started = in.word();
    const auto completed = in.word();
    if (started > completed || completed > 253402300799999ULL) {
        corrupt();
    }
    value.startedMs = static_cast<std::int64_t>(started);
    value.completedMs = static_cast<std::int64_t>(completed);
    value.state = static_cast<VerificationState>(in.bound(2));
    value.checked = in.flag();
    value.interrupted = in.flag();
    value.exact = decodeMatches(in, false);
    value.visual = decodeMatches(in, true);
    const auto count = in.bound(256);
    for (std::size_t index = 0; index < count; ++index) {
        value.gaps.push_back({in.string(4096), in.string(1024)});
    }
    return value;
}

std::string encode(const std::vector<Observation>& records)
{
    Encoder out;
    out.raw(magic);
    out.word(records.size());
    for (const auto& record : records) {
        encodeObservation(out, record);
    }
    const auto checksum = observationDigest(out.bytes);
    return std::move(out.bytes) + checksum;
}

std::vector<Observation> decode(std::string bytes)
{
    if (bytes.size() < magic.size() + 8 + checksumBytes) {
        corrupt();
    }
    const auto payloadSize = bytes.size() - checksumBytes;
    const auto expected = bytes.substr(payloadSize);
    bytes.resize(payloadSize);
    if (observationDigest(bytes) != expected) {
        corrupt();
    }
    Decoder in(bytes);
    if (in.raw(magic.size()) != magic) {
        corrupt();
    }
    const auto count = in.bound(maxSnapshotRecords);
    std::vector<Observation> records;
    for (std::size_t index = 0; index < count; ++index) {
        records.push_back(decodeObservation(in));
    }
    if (!in.empty()) {
        corrupt();
    }
    validateAppend({}, records);
    return records;
}

#ifndef _WIN32
bool privateRegular(const struct stat& info)
{
    return S_ISREG(info.st_mode) && info.st_uid == geteuid() && info.st_nlink == 1 &&
           (info.st_mode & (S_IRWXG | S_IRWXO)) == 0;
}
#endif

class HistoryLock {
public:
    explicit HistoryLock(const fs::path& path)
    {
#ifdef _WIN32
        handle_ = CreateFileW(path.c_str(), GENERIC_READ, 0, nullptr, OPEN_ALWAYS,
                              FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        if (handle_ == INVALID_HANDLE_VALUE) {
            throw std::runtime_error("History is busy or its lock is inaccessible");
        }
        BY_HANDLE_FILE_INFORMATION info{};
        if (!GetFileInformationByHandle(handle_, &info) || GetFileType(handle_) != FILE_TYPE_DISK ||
            (info.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)) != 0 ||
            info.nNumberOfLinks != 1) {
            CloseHandle(handle_);
            throw std::runtime_error("History lock must be a regular file without aliases");
        }
#else
        handle_ = open(path.c_str(), O_RDWR | O_CREAT | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC, 0600);
        if (handle_ < 0) {
            throw std::runtime_error("Cannot open the private history lock");
        }
        struct stat info {};
        if (fstat(handle_, &info) != 0 || !privateRegular(info) ||
            flock(handle_, LOCK_EX | LOCK_NB) != 0) {
            close(handle_);
            throw std::runtime_error("History is busy or its lock is not a private regular file");
        }
#endif
    }

    ~HistoryLock()
    {
#ifdef _WIN32
        CloseHandle(handle_);
#else
        close(handle_);
#endif
    }
    HistoryLock(const HistoryLock&) = delete;
    HistoryLock& operator=(const HistoryLock&) = delete;

private:
#ifdef _WIN32
    HANDLE handle_;
#else
    int handle_;
#endif
};

detail::LocalEntry openParent(const fs::path& file)
{
    std::error_code error;
    auto folder = detail::LocalEntry::openRoot(file.parent_path(), error);
    if (error || folder.metadata(error).type != detail::EntryType::directory) {
        throw std::runtime_error("Cannot open the authorized history folder without following links");
    }
    return folder;
}

std::vector<Observation> loadLocked(const detail::LocalEntry& folder, const fs::path& name)
{
    std::error_code error;
    auto file = folder.openChild(name, error);
    if (error == std::errc::no_such_file_or_directory) {
        return {};
    }
    const auto before = error ? detail::EntryMetadata{} : file.metadata(error);
    if (error || before.type != detail::EntryType::regular || before.size > maxBytes) {
        throw std::runtime_error("History must be a bounded regular file without links");
    }
#ifndef _WIN32
    struct stat info {};
    if (stat(file.guardedPath().c_str(), &info) != 0 || !privateRegular(info)) {
        throw std::runtime_error("History must be a private owner-only file without aliases");
    }
#endif
    std::ifstream input(file.guardedPath(), std::ios::binary);
    auto bytes = std::string(static_cast<std::size_t>(before.size) + 1, '\0');
    input.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    if (input.bad() || !input.eof() || static_cast<std::uintmax_t>(input.gcount()) != before.size) {
        throw std::runtime_error("History changed or could not be read");
    }
    const auto after = file.metadata(error);
    if (error || !before.sameObservation(after)) {
        throw std::runtime_error("History changed while being read");
    }
    auto named = folder.openChild(name, error);
    const auto namedMetadata = error ? detail::EntryMetadata{} : named.metadata(error);
    if (error || !before.sameObservation(namedMetadata)) {
        throw std::runtime_error("History path changed while being read");
    }
    bytes.pop_back();
    return decode(std::move(bytes));
}

void publish(const detail::LocalEntry& folder, const fs::path& name, const std::string& bytes)
{
    const auto parent = folder.guardedPath();
    auto tempName = name;
    tempName += ".tmp." + newObservationId();
    const auto temporary = parent / tempName;
    const auto destination = parent / name;
#ifdef _WIN32
    HANDLE file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        throw std::runtime_error("Cannot create a private history snapshot");
    }
    DWORD written = 0;
    const auto count = static_cast<DWORD>(bytes.size());
    const bool success = WriteFile(file, bytes.data(), count, &written, nullptr) &&
                         written == count && FlushFileBuffers(file);
    const bool closed = CloseHandle(file) != 0;
    const bool committed = success && closed &&
        MoveFileExW(temporary.c_str(), destination.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
#else
    const int file = open(temporary.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (file < 0) {
        throw std::runtime_error("Cannot create a private history snapshot");
    }
    std::size_t written = 0;
    while (written < bytes.size()) {
        const auto count = write(file, bytes.data() + written, bytes.size() - written);
        if (count < 0 && errno == EINTR) {
            continue;
        }
        if (count <= 0) {
            break;
        }
        written += static_cast<std::size_t>(count);
    }
    const bool success = written == bytes.size() && fsync(file) == 0;
    const bool closed = close(file) == 0;
    const bool committed = success && closed && rename(temporary.c_str(), destination.c_str()) == 0;
#endif
    if (!committed) {
        std::error_code ignored;
        fs::remove(temporary, ignored);
        throw std::runtime_error("Could not commit the new history snapshot");
    }
#ifndef _WIN32
    const int directory = open(parent.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (directory < 0) {
        throw std::runtime_error("History was replaced, but directory durability could not be confirmed");
    }
    const bool flushed = fsync(directory) == 0;
    close(directory);
    if (!flushed) {
        throw std::runtime_error("History was replaced, but directory durability could not be confirmed");
    }
#endif
}

}  // namespace

LocalObservationStore::LocalObservationStore(std::filesystem::path file)
{
    if (file.empty() || file.extension() != ".drh" ||
        file.native().find(fs::path::value_type{}) != fs::path::string_type::npos ||
        std::find(file.begin(), file.end(), fs::path("..")) != file.end()) {
        throw std::invalid_argument("An explicit private .drh history path is required");
    }
#ifdef _WIN32
    if (file.filename().native().find(L':') != fs::path::string_type::npos) {
        throw std::invalid_argument("History cannot use a Windows alternate data stream");
    }
#endif
    file_ = fs::absolute(file);
}

std::vector<Observation> LocalObservationStore::load() const
{
    auto folder = openParent(file_);
    auto lockName = file_.filename();
    lockName += ".lock";
    const HistoryLock lock(folder.guardedPath() / lockName);
    return loadLocked(folder, file_.filename());
}

std::vector<EventAssessment> LocalObservationStore::append(const std::vector<Observation>& added) const
{
    if (added.empty()) {
        return {};
    }
    auto folder = openParent(file_);
    auto lockName = file_.filename();
    lockName += ".lock";
    const HistoryLock lock(folder.guardedPath() / lockName);
    auto timeline = loadLocked(folder, file_.filename());
    if (added.size() > maxSnapshotRecords - timeline.size()) {
        throw std::invalid_argument("Local snapshot observation limit reached");
    }
    validateAppend(timeline, added);
    const auto start = timeline.size();
    timeline.insert(timeline.end(), added.begin(), added.end());
    auto assessments = assessTimeline(timeline);
    publish(folder, file_.filename(), encode(timeline));
    assessments.erase(assessments.begin(), assessments.begin() +
                      static_cast<std::vector<EventAssessment>::difference_type>(start));
    return assessments;
}

}  // namespace datarecall
