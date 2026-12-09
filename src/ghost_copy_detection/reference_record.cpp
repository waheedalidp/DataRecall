#include "reference_record.hpp"
#include "file_scanner.hpp"
#include "local_entry.hpp"
#include "perceptual_hash.hpp"

#include <openssl/rand.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <fstream>
#include <stdexcept>
#include <string_view>
#include <utility>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#endif

namespace datarecall {
namespace fs = std::filesystem;
namespace {

constexpr std::size_t maxRecordBytes = 16384;
constexpr std::string_view header = "DATARECALL-REFERENCE 1";
constexpr std::string_view algorithm = "datarecall-dct64-v1";
constexpr std::string_view provenance = "guarded-local-file";
constexpr char digits[] = "0123456789abcdef";

[[noreturn]] void invalid()
{
    throw std::invalid_argument("Invalid or unsupported DataRecall reference record");
}

bool validHex(std::string_view text, std::size_t length)
{
    return text.size() == length &&
           std::all_of(text.begin(), text.end(), [](char value) {
               return std::string_view(digits).find(value) != std::string_view::npos;
           });
}

bool validText(std::string_view text, std::size_t maximum)
{
    return text.size() <= maximum && text.find('\0') == std::string_view::npos;
}

bool validOriginalLocation(std::string_view path)
{
    if (!validText(path, 4096) || path.empty()) {
        return false;
    }
    const auto drive = path.front();
    return path.front() == '/' ||
           (path.size() > 3 && ((drive >= 'a' && drive <= 'z') || (drive >= 'A' && drive <= 'Z')) &&
            path.substr(1, 2) == ":/");
}

std::string hexEncode(std::string_view text)
{
    std::string encoded;
    encoded.reserve(text.size() * 2);
    for (const char character : text) {
        const auto byte = static_cast<unsigned char>(character);
        encoded.push_back(digits[byte >> 4]);
        encoded.push_back(digits[byte & 0x0f]);
    }
    return encoded;
}

std::string hexDecode(std::string_view text, std::size_t maximum)
{
    if (text.size() % 2 != 0 || text.size() > maximum * 2 || !validHex(text, text.size())) {
        invalid();
    }
    std::string decoded;
    decoded.reserve(text.size() / 2);
    for (std::size_t index = 0; index < text.size(); index += 2) {
        const auto high = std::string_view(digits).find(text[index]);
        const auto low = std::string_view(digits).find(text[index + 1]);
        decoded.push_back(static_cast<char>((high << 4) | low));
    }
    return decoded;
}

std::string hexWord(std::uint64_t word)
{
    std::string encoded(16, '0');
    for (auto current = encoded.rbegin(); current != encoded.rend(); ++current) {
        *current = digits[word & 0xf];
        word >>= 4;
    }
    return encoded;
}

template <typename Number>
Number number(std::string_view text, int base = 10)
{
    Number result{};
    if (text.empty()) {
        invalid();
    }
    const auto end = text.data() + text.size();
    const auto parsed = std::from_chars(text.data(), end, result, base);
    if (parsed.ec != std::errc{} || parsed.ptr != end) {
        invalid();
    }
    return result;
}

std::string_view nextLine(std::string_view& input)
{
    const auto end = input.find('\n');
    if (end == std::string_view::npos) {
        invalid();
    }
    const auto line = input.substr(0, end);
    input.remove_prefix(end + 1);
    return line;
}

std::string_view field(std::string_view& input, std::string_view prefix)
{
    auto line = nextLine(input);
    if (line.substr(0, prefix.size()) != prefix) {
        invalid();
    }
    line.remove_prefix(prefix.size());
    return line;
}

std::optional<std::string> optionalText(std::string_view text, std::size_t max)
{
    return text.empty() ? std::nullopt : std::make_optional(hexDecode(text, max));
}

std::string serialize(const ReferenceRecord& record)
{
    record.validate();
    std::string output(header);
    output += "\nid=" + record.id;
    output += "\nname=" + hexEncode(record.displayName.value_or(""));
    output += "\nsha256=" + record.sha256;
    output += "\nperceptual=" + (record.perceptual ? hexWord(*record.perceptual) : "");
    output += "\nalgorithm=" + record.perceptualAlgorithm;
    output += record.visualRequested ? "\nvisual=1" : "\nvisual=0";
    output += "\nsize=" + std::to_string(record.size);
    output += "\ncaptured_ms=" + std::to_string(record.capturedAtMs);
    output += "\nprovenance=" + record.provenance;
    output += "\noriginal=" + hexEncode(record.originalLocation.value_or(""));
    output += "\nlimitation=" + hexEncode(record.limitation) + "\n";
    return output;
}

fs::path absoluteRecordPath(const fs::path& path)
{
    if (path.empty() || path.filename().empty() ||
        path.native().find(fs::path::value_type{}) != fs::path::string_type::npos ||
        std::find(path.begin(), path.end(), fs::path("..")) != path.end()) {
        throw std::invalid_argument("Invalid reference record path");
    }
#ifdef _WIN32
    if (path.filename().native().find(L':') != fs::path::string_type::npos) {
        throw std::invalid_argument("Reference records must be regular files, not alternate data streams");
    }
#endif
    return fs::absolute(path);
}

void writeExclusive(const fs::path& path, const std::string& output)
{
#ifdef _WIN32
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        throw std::runtime_error("Cannot create reference record. Check that the output path is new and writable.");
    }
    DWORD written = 0;
    const auto size = static_cast<DWORD>(output.size());
    const bool success = WriteFile(file, output.data(), size, &written, nullptr) &&
                         written == size && FlushFileBuffers(file);
    const bool closed = CloseHandle(file) != 0;
#else
    const int file = open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (file < 0) {
        throw std::runtime_error("Cannot create reference record. Check that the output path is new and writable.");
    }
    std::size_t written = 0;
    while (written < output.size()) {
        const auto count = write(file, output.data() + written, output.size() - written);
        if (count < 0 && errno == EINTR) {
            continue;
        }
        if (count <= 0) {
            break;
        }
        written += static_cast<std::size_t>(count);
    }
    const bool success = written == output.size() && fsync(file) == 0;
    const bool closed = close(file) == 0;
#endif
    if (!success || !closed) {
        throw std::runtime_error("Could not finish writing the new reference record");
    }
}

}  // namespace

void ReferenceRecord::validate() const
{
    if (!validHex(id, 32) || !validHex(sha256, 64) ||
        (displayName && (displayName->empty() || !validText(*displayName, 256))) ||
        (originalLocation && !validOriginalLocation(*originalLocation)) ||
        !validText(limitation, 1024) || capturedAtMs < 0 || capturedAtMs > 253402300799999LL ||
        provenance != datarecall::provenance) {
        invalid();
    }
    if (visualRequested) {
        if (perceptualAlgorithm != algorithm || (visualCaptured() && !limitation.empty()) ||
            (!visualCaptured() && limitation.empty())) {
            invalid();
        }
    } else if (visualCaptured() || !perceptualAlgorithm.empty() || !limitation.empty()) {
        invalid();
    }
}

ReferenceRecord readReferenceRecord(std::istream& input)
{
    std::array<char, maxRecordBytes + 1> buffer{};
    input.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
    if (input.bad() || !input.eof() || input.gcount() <= 0 ||
        static_cast<std::size_t>(input.gcount()) > maxRecordBytes) {
        invalid();
    }
    std::string_view fields(buffer.data(), static_cast<std::size_t>(input.gcount()));
    if (nextLine(fields) != header) {
        invalid();
    }
    ReferenceRecord record;
    record.id = field(fields, "id=");
    record.displayName = optionalText(field(fields, "name="), 256);
    record.sha256 = field(fields, "sha256=");
    const auto visual = field(fields, "perceptual=");
    if (!visual.empty()) {
        if (!validHex(visual, 16)) {
            invalid();
        }
        record.perceptual = number<std::uint64_t>(visual, 16);
    }
    record.perceptualAlgorithm = field(fields, "algorithm=");
    const auto requested = field(fields, "visual=");
    if (requested != "0" && requested != "1") {
        invalid();
    }
    record.visualRequested = requested == "1";
    record.size = number<std::uint64_t>(field(fields, "size="));
    record.capturedAtMs = number<std::int64_t>(field(fields, "captured_ms="));
    record.provenance = field(fields, "provenance=");
    record.originalLocation = optionalText(field(fields, "original="), 4096);
    record.limitation = hexDecode(field(fields, "limitation="), 1024);
    if (!fields.empty()) {
        invalid();
    }
    record.validate();
    return record;
}

RegistrationResult registerReference(const fs::path& source, const RegistrationOptions& options,
                                     const CancelCheck& cancelled)
{
    const CapturePolicy capture = options.visual
        ? CapturePolicy{PerceptualHash::maxEncodedBytes, PerceptualHash::imageCandidate}
        : CapturePolicy{};
    auto observed = FileScanner{}.inspect(source, cancelled, capture);
    if (!observed.file) {
        return {{}, std::move(observed.error), observed.interrupted};
    }

    std::array<unsigned char, 16> random{};
    if (RAND_bytes(random.data(), static_cast<int>(random.size())) != 1) {
        return {{}, "Could not generate a reference ID", false};
    }
    ReferenceRecord record;
    record.id = hexEncode({reinterpret_cast<const char*>(random.data()), random.size()});
    record.displayName = options.displayName;
    record.sha256 = *observed.file->fingerprint;
    record.size = observed.file->size;
    record.capturedAtMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        observed.file->scannedAt.time_since_epoch()).count();
    record.provenance = provenance;
    if (options.rememberPath) {
        record.originalLocation = observed.file->relativePath.generic_u8string();
    }
    record.visualRequested = options.visual;
    if (options.visual) {
        record.perceptualAlgorithm = algorithm;
        if (!observed.bytes.selected) {
            record.limitation = "Reference has no recognized image format";
        } else if (observed.bytes.overLimit) {
            record.limitation = "Image exceeded the encoded byte limit";
        } else {
            auto visual = PerceptualHash::fromEncoded(observed.bytes.data);
            record.perceptual = visual.fingerprint;
            record.limitation = std::move(visual.error);
        }
    }
    if (cancelled && cancelled()) {
        return {{}, {}, true};
    }
    record.validate();
    return {std::move(record), {}, false};
}

ReferenceRecord loadReferenceRecord(const fs::path& path)
{
    const auto absolute = absoluteRecordPath(path);
    std::error_code error;
    auto folder = detail::LocalEntry::openRoot(absolute.parent_path(), error);
    if (error || folder.metadata(error).type != detail::EntryType::directory) {
        throw std::runtime_error("Cannot open reference record directory without following links");
    }
    auto entry = folder.openChild(absolute.filename(), error);
    const auto before = error ? detail::EntryMetadata{} : entry.metadata(error);
    if (error || before.type != detail::EntryType::regular || before.size > maxRecordBytes) {
        throw std::runtime_error("Reference record must be a bounded regular file without links");
    }
    std::ifstream input(entry.guardedPath(), std::ios::binary);
    if (!input) {
        throw std::runtime_error("Cannot read reference record");
    }
    auto record = readReferenceRecord(input);
    const auto after = entry.metadata(error);
    if (error || !before.sameObservation(after) ||
        static_cast<std::uintmax_t>(input.gcount()) != before.size) {
        throw std::runtime_error("Reference record changed while it was being read");
    }
    auto current = folder.openChild(absolute.filename(), error);
    const auto named = error ? detail::EntryMetadata{} : current.metadata(error);
    if (error || !before.sameObservation(named)) {
        throw std::runtime_error("Reference record path changed while it was being read");
    }
    return record;
}

void saveReferenceRecord(const fs::path& path, const ReferenceRecord& record)
{
    const auto output = serialize(record);
    const auto absolute = absoluteRecordPath(path);
    if (absolute.extension() != ".drr") {
        throw std::invalid_argument("Reference record output must use the .drr extension");
    }
    std::error_code error;
    auto folder = detail::LocalEntry::openRoot(absolute.parent_path(), error);
    if (error || folder.metadata(error).type != detail::EntryType::directory) {
        throw std::runtime_error("Cannot open reference record directory without following links");
    }
    writeExclusive(folder.guardedPath() / absolute.filename(), output);
}

}  // namespace datarecall
