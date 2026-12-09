#include "file_scanner.hpp"
#include "local_entry.hpp"

#include <algorithm>
#include <fstream>
#include <utility>

namespace datarecall {
namespace fs = std::filesystem;
using detail::EntryMetadata;
using detail::EntryType;
using detail::LocalEntry;

namespace {

class DirectoryFrame {
public:
    fs::path relative;
    LocalEntry entry;
    EntryMetadata before;
    fs::directory_iterator next;
};

std::string pathId(const fs::path& relative)
{
    return relative.empty() ? "." : relative.generic_u8string();
}

void report(ScanResult& result, const fs::path& relative, std::string message,
            std::error_code error = {})
{
    if (error) {
        message += ": " + error.message();
    }
    result.issues.push_back({relative.empty() ? fs::path(".") : relative, std::move(message)});
}

bool openDirectory(ScanResult& result, const fs::path& relative, LocalEntry entry,
                   EntryMetadata before, std::vector<DirectoryFrame>& stack)
{
    std::error_code error;
    fs::directory_iterator iterator(entry.guardedPath(), error);
    if (error) {
        report(result, relative, "Cannot enumerate directory", error);
        return false;
    }
    stack.push_back({relative, std::move(entry), before, std::move(iterator)});
    return true;
}

void finishDirectory(ScanResult& result, const std::vector<DirectoryFrame>& stack)
{
    const auto& directory = stack.back();
    std::error_code error;
    auto current = stack.size() == 1
        ? LocalEntry::openRoot(result.root, error)
        : stack[stack.size() - 2].entry.openChild(directory.relative.filename(), error);
    const auto after = error ? EntryMetadata{} : current.metadata(error);
    if (stack.size() == 1 && !error) {
        if (!directory.before.sameIdentity(after) || !(directory.before.birth == after.birth)) {
            result.directoryIdentityAmbiguous = true;
        } else if (after.identity != 0) {
            result.directoryIdentity = DirectoryIdentity{after.device, after.identity, after.birth};
        }
    }
    if (error || !directory.before.sameObservation(after)) {
        report(result, directory.relative, "Directory changed or became inaccessible during scan",
               error);
    }
}

Sha256Result fingerprintFile(const LocalEntry& parent, const fs::path& relative,
                             const LocalEntry& entry, const EntryMetadata& before,
                             const CancelCheck& cancelled, const CapturePolicy& policy,
                             CapturedBytes& captured)
{
    std::ifstream input(entry.guardedPath(), std::ios::binary);
    if (!input) {
        Sha256Result failure;
        failure.error = "Cannot open file for reading";
        return failure;
    }
    bool first = true;
    ChunkVisitor collect;
    if (policy.select) {
        collect = [&](std::string_view chunk) {
            if (first) {
                first = false;
                captured.selected = policy.select(relative, chunk);
                captured.overLimit = captured.selected && before.size > policy.maxBytes;
                if (captured.selected && !captured.overLimit) {
                    captured.data.reserve(static_cast<std::size_t>(before.size));
                }
            }
            if (captured.selected && !captured.overLimit) {
                if (chunk.size() > static_cast<std::size_t>(before.size) - captured.data.size()) {
                    captured.data.clear();
                    captured.overLimit = true;
                } else {
                    const auto* bytes = reinterpret_cast<const unsigned char*>(chunk.data());
                    captured.data.insert(captured.data.end(), bytes, bytes + chunk.size());
                }
            }
        };
    }
    auto result = Sha256::hash(input, cancelled, collect);
    if (!result.fingerprint) {
        return result;
    }

    std::error_code error;
    const auto after = entry.metadata(error);
    if (!error && before.sameObservation(after) && result.bytesRead == before.size) {
        auto current = parent.openChild(relative.filename(), error);
        if (!error) {
            const auto named = current.metadata(error);
            if (!error && before.sameObservation(named)) {
                if (first && policy.select) {
                    captured.selected = policy.select(relative, {});
                }
                return result;
            }
        }
    }
    result.fingerprint.reset();
    result.error = "File changed or became inaccessible while being fingerprinted";
    if (error) {
        result.error += ": " + error.message();
    }
    return result;
}

}  // namespace

bool ScanResult::complete() const noexcept
{
    return issues.empty() && !interrupted;
}

const dsa::GeneralTree& ScanResult::hierarchy() const noexcept
{
    return *hierarchy_;
}

const dsa::HashTable& ScanResult::fingerprintIndex() const noexcept
{
    return *index_;
}

const std::vector<std::string>& ScanResult::distinctFingerprints() const noexcept
{
    return distinctFingerprints_;
}

ScanResult FileScanner::scan(const fs::path& authorizedRoot, const CancelCheck& cancelled,
                             const CapturePolicy& capture, const FileVisitor& visit) const
{
    const auto start = std::chrono::steady_clock::now();
    ScanResult result;
    result.root = authorizedRoot;
    result.startedAt = std::chrono::system_clock::now();
    std::error_code error;
    if (authorizedRoot.empty()) {
        report(result, {}, "An authorized directory is required");
    } else if (std::find(authorizedRoot.begin(), authorizedRoot.end(), fs::path("..")) !=
               authorizedRoot.end()) {
        report(result, {}, "Parent traversal components are not allowed in the authorized path");
    } else {
        result.root = fs::absolute(authorizedRoot, error);
        if (error) {
            result.root = authorizedRoot;
            report(result, {}, "Cannot resolve authorized directory", error);
        } else {
            scanRoot(result, cancelled, capture, visit);
        }
    }
    result.elapsed = std::chrono::steady_clock::now() - start;
    return result;
}

std::optional<ScanResult> FileScanner::scanNext(dsa::Queue& authorizedRoots,
                                                const CancelCheck& cancelled) const
{
    const auto request = authorizedRoots.dequeue();
    if (!request) {
        return std::nullopt;
    }
    return scan(fs::u8path(*request), cancelled);
}

FileObservation FileScanner::inspect(const fs::path& authorizedFile, const CancelCheck& cancelled,
                                     const CapturePolicy& capture) const
{
    FileObservation observation;
    if (cancelled && cancelled()) {
        observation.interrupted = true;
        return observation;
    }

    if (authorizedFile.empty() || authorizedFile.filename().empty() ||
        std::find(authorizedFile.begin(), authorizedFile.end(), fs::path("..")) !=
            authorizedFile.end()) {
        observation.error = "Invalid authorized reference file path";
        return observation;
    }

    std::error_code error;
    const auto absolute = fs::absolute(authorizedFile, error);
    if (error) {
        observation.error = "Cannot resolve reference file: " + error.message();
        return observation;
    }
    auto parent = LocalEntry::openRoot(absolute.parent_path(), error);
    if (error || parent.metadata(error).type != EntryType::directory) {
        observation.error = "Cannot open the reference parent without following links";
        if (error) {
            observation.error += ": " + error.message();
        }
        return observation;
    }
    auto entry = parent.openChild(absolute.filename(), error);
    const auto before = error ? EntryMetadata{} : entry.metadata(error);
    if (error || before.type != EntryType::regular) {
        observation.error = "Reference must be an accessible regular file without following links";
        if (error) {
            observation.error += ": " + error.message();
        }
        return observation;
    }

    const auto scanned = std::chrono::system_clock::now();
    auto hashed = fingerprintFile(parent, absolute.filename(), entry, before, cancelled,
                                  capture, observation.bytes);
    if (hashed.fingerprint) {
        observation.file = FileRecord{absolute.filename(), absolute, before.size, before.modified,
                                      scanned, std::move(hashed.fingerprint)};
    } else {
        observation.bytes = {};
        observation.error = std::move(hashed.error);
        observation.interrupted = hashed.interrupted;
    }
    return observation;
}

void FileScanner::scanRoot(ScanResult& result, const CancelCheck& cancelled,
                           const CapturePolicy& capture, const FileVisitor& visit) const
{
    std::error_code error;
    auto root = LocalEntry::openRoot(result.root, error);
    const auto metadata = error ? EntryMetadata{} : root.metadata(error);
    if (error || metadata.type != EntryType::directory) {
        report(result, {}, "Cannot open authorized root as a directory without following links",
               error);
        return;
    }

    std::vector<DirectoryFrame> stack;
    result.hierarchy_->setRoot(".", ".");
    if (!openDirectory(result, {}, std::move(root), metadata, stack)) {
        return;
    }
    const fs::directory_iterator end;
    while (!stack.empty()) {
        if (cancelled && cancelled()) {
            result.interrupted = true;
            break;
        }
        auto& parent = stack.back();
        if (parent.next == end) {
            finishDirectory(result, stack);
            stack.pop_back();
            continue;
        }

        const auto name = parent.next->path().filename();
        const auto relative = parent.relative / name;
        parent.next.increment(error);
        if (error) {
            report(result, parent.relative, "Directory enumeration stopped early", error);
            parent.next = end;
            error.clear();
        }

        auto entry = parent.entry.openChild(name, error);
        const auto before = error ? EntryMetadata{} : entry.metadata(error);
        if (error) {
            ++result.skippedEntries;
            report(result, relative, "Cannot inspect entry", error);
            error.clear();
            continue;
        }

        if (before.type != EntryType::link && before.device != metadata.device) {
            ++result.skippedEntries;
            report(result, relative, "Skipped entry on a separate filesystem");
            continue;
        }

        if (before.type == EntryType::directory) {
            const auto ancestor = std::find_if(stack.begin(), stack.end(), [&](const auto& frame) {
                return before.sameIdentity(frame.before);
            });
            if (ancestor != stack.end()) {
                ++result.skippedEntries;
                report(result, relative, "Skipped directory loop");
            } else {
                result.hierarchy_->addChild(pathId(parent.relative), pathId(relative),
                                            name.generic_u8string());
                if (!openDirectory(result, relative, std::move(entry), before, stack)) {
                    ++result.skippedEntries;
                }
            }
            continue;
        }

        if (before.type != EntryType::regular) {
            ++result.skippedEntries;
            report(result, relative, before.type == EntryType::link
                ? "Skipped symbolic link or reparse point" : "Skipped non-regular entry");
            continue;
        }

        FileRecord record{name, relative, before.size, before.modified,
                          std::chrono::system_clock::now(), std::nullopt};
        CapturedBytes captured;
        auto fingerprint = fingerprintFile(parent.entry, relative, entry, before, cancelled,
                                           capture, captured);
        if (fingerprint.fingerprint) {
            const auto& digest = *fingerprint.fingerprint;
            const bool first = !result.index_->contains(digest);
            if (result.index_->insert(digest, pathId(relative))) {
                if (first) {
                    result.distinctFingerprints_.push_back(digest);
                }
                record.fingerprint = std::move(fingerprint.fingerprint);
                ++result.fingerprinted;
                if (visit) {
                    visit(record, captured);
                }
            } else {
                ++result.skippedEntries;
                report(result, relative, "Duplicate location encountered during traversal");
            }
        } else {
            ++result.skippedEntries;
            report(result, relative, fingerprint.interrupted ? "Fingerprinting interrupted"
                                                              : std::move(fingerprint.error));
        }
        result.files.push_back(std::move(record));
        if (fingerprint.interrupted) {
            result.interrupted = true;
            break;
        }
    }
    if (result.interrupted) {
        if (!stack.empty()) {
            stack.resize(1);
            finishDirectory(result, stack);
        }
        report(result, {}, "Scan interrupted before the remaining entries could be visited");
    }
}

}  // namespace datarecall
