#include "sqlite_connection.hpp"

#include <algorithm>
#include <stdexcept>
#include <utility>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace datarecall::db {
namespace {
namespace fs = std::filesystem;

#ifndef _WIN32
bool ownedFile(const fs::path& path)
{
    struct stat info {};
    return stat(path.c_str(), &info) == 0 && S_ISREG(info.st_mode) &&
           info.st_uid == geteuid() && info.st_nlink == 1 &&
           (info.st_mode & (S_IRWXG | S_IRWXO)) == 0;
}
#endif

std::optional<std::uintmax_t> checkEntry(const detail::LocalEntry& directory, const fs::path& name)
{
#ifdef _WIN32
    const auto path = directory.guardedPath() / name;
    const auto handle = CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES,
                                    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                    nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        const auto reason = GetLastError();
        if (reason == ERROR_FILE_NOT_FOUND || reason == ERROR_PATH_NOT_FOUND) {
            return std::nullopt;
        }
        throw std::runtime_error("Cannot inspect the database or its sidecars");
    }
    BY_HANDLE_FILE_INFORMATION info{};
    const bool regular = GetFileInformationByHandle(handle, &info) &&
        GetFileType(handle) == FILE_TYPE_DISK && info.nNumberOfLinks == 1 &&
        (info.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)) == 0;
    CloseHandle(handle);
    if (!regular) {
        throw std::runtime_error("Database and its sidecars must be local regular files without links");
    }
    return (static_cast<std::uintmax_t>(info.nFileSizeHigh) << 32U) | info.nFileSizeLow;
#else
    std::error_code error;
    auto entry = directory.openChild(name, error);
    if (error == std::errc::no_such_file_or_directory) {
        return std::nullopt;
    }
    const auto metadata = error ? detail::EntryMetadata{} : entry.metadata(error);
    if (error || metadata.type != detail::EntryType::regular) {
        throw std::runtime_error("Database and its sidecars must be local regular files without links");
    }
    if (!ownedFile(entry.guardedPath())) {
        throw std::runtime_error("Database and its sidecars must be private owner-only files");
    }
    return metadata.size;
#endif
}

void createExclusive(const fs::path& path)
{
#ifdef _WIN32
    const auto handle = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        throw std::runtime_error("Cannot exclusively create a new database file");
    }
    CloseHandle(handle);
#else
    const auto handle = open(path.c_str(), O_CREAT | O_EXCL | O_NOFOLLOW | O_WRONLY | O_CLOEXEC, 0600);
    if (handle < 0) {
        throw std::runtime_error("Cannot exclusively create a new database file");
    }
    close(handle);
#endif
}

[[noreturn]] void badValue()
{
    throw std::runtime_error("SQLite row contains an invalid or unexpected value");
}

}  // namespace

void Limits::validate() const
{
    if (busyMs < 0 || busyMs > 5000 || (maxPages != 64 && maxPages != 256 && maxPages != 4096 && maxPages != 16384 && maxPages != 65536) ||
        maxPageRows == 0 || maxPageRows > 2000 || maxLoadRows == 0 || maxLoadRows > 100000 ||
        maxTimelineRows == 0 || maxTimelineRows > 100000 || maxBatch == 0 || maxBatch > 20000) {
        throw std::invalid_argument("SQLite resource limits are out of range");
    }
}

Connection::Connection(const fs::path& path, OpenMode mode, const Limits& limits)
{
    limits.validate();
    if (sqlite3_libversion_number() < 3037000) {
        throw std::runtime_error("DataRecall requires SQLite 3.37 or later");
    }
    if (path.empty() || path.extension() != ".sqlite3" ||
        path.native().find(fs::path::value_type{}) != fs::path::string_type::npos ||
        std::find(path.begin(), path.end(), fs::path("..")) != path.end()) {
        throw std::invalid_argument("Select a local .sqlite3 database in a private application directory");
    }
#ifdef _WIN32
    if (path.filename().native().find(L':') != fs::path::string_type::npos) {
        throw std::invalid_argument("Database paths cannot contain Windows alternate data streams");
    }
#endif
    const auto absolute = fs::absolute(path);
    std::error_code error;
    directory_.emplace(detail::LocalEntry::openRoot(absolute.parent_path(), error));
    if (error || directory_->metadata(error).type != detail::EntryType::directory || error) {
        throw std::runtime_error("Cannot open the private database directory without following links");
    }
    const auto guarded = directory_->guardedPath();
#ifndef _WIN32
    struct stat directoryInfo {};
    if (stat(guarded.c_str(), &directoryInfo) != 0 || !S_ISDIR(directoryInfo.st_mode) ||
        directoryInfo.st_uid != geteuid() || (directoryInfo.st_mode & (S_IRWXG | S_IRWXO)) != 0) {
        throw std::runtime_error("Use an owner-only database directory, such as one created with mode 0700");
    }
#endif
    const auto name = absolute.filename();
    const auto bytes = checkEntry(*directory_, name);
    const auto physicalLimit = static_cast<std::uintmax_t>(limits.maxPages) * 65536U;
    if (bytes && *bytes > physicalLimit) {
        throw std::runtime_error("Database byte limit exceeded");
    }
    for (const auto* suffix : {"-wal", "-shm", "-journal"}) {
        auto sidecar = name;
        sidecar += suffix;
        const auto sidecarBytes = checkEntry(*directory_, sidecar);
        if (sidecarBytes) {
            if (std::string_view(suffix) != "-journal") {
                throw std::runtime_error("This database uses rollback journals. WAL sidecars require recovery elsewhere");
            }
            if (!bytes || mode == OpenMode::fresh || *sidecarBytes > physicalLimit + 65536U) {
                throw std::runtime_error("Unexpected or oversized database rollback journal");
            }
        }
    }
    if (!bytes && mode == OpenMode::existing) {
        throw std::runtime_error("Database does not exist. Run db init first");
    }
    if (!bytes || mode == OpenMode::fresh) {
        createExclusive(guarded / name);
        created_ = true;
    }
#ifdef _WIN32
    const auto filename = (guarded / name).u8string();
#else
    // SQLite checks the absolute path itself with NOFOLLOW. The private parent prevents
    // other users from substituting a rollback journal between checks and SQLite I/O.
    const auto filename = absolute.u8string();
#endif
    sqlite3* raw = nullptr;
    const int result = sqlite3_open_v2(filename.c_str(), &raw,
        SQLITE_OPEN_READWRITE | SQLITE_OPEN_NOFOLLOW | SQLITE_OPEN_PRIVATECACHE, nullptr);
    db_.reset(raw);
    check(result);
    sqlite3_progress_handler(handle(), 1000, [](void* context) -> int {
        auto& remaining = *static_cast<int*>(context);
        return --remaining <= 0 ? 1 : 0;
    }, &operationsLeft_);
    check(sqlite3_busy_timeout(handle(), limits.busyMs));
    check(sqlite3_db_config(handle(), SQLITE_DBCONFIG_DEFENSIVE, 1, nullptr));
    check(sqlite3_db_config(handle(), SQLITE_DBCONFIG_TRUSTED_SCHEMA, 0, nullptr));
    check(sqlite3_db_config(handle(), SQLITE_DBCONFIG_ENABLE_TRIGGER, 0, nullptr));
    check(sqlite3_db_config(handle(), SQLITE_DBCONFIG_ENABLE_VIEW, 0, nullptr));
    sqlite3_limit(handle(), SQLITE_LIMIT_LENGTH, 262144);
    sqlite3_limit(handle(), SQLITE_LIMIT_SQL_LENGTH, 32768);
    sqlite3_limit(handle(), SQLITE_LIMIT_COLUMN, 64);
    sqlite3_limit(handle(), SQLITE_LIMIT_ATTACHED, 0);
    sqlite3_limit(handle(), SQLITE_LIMIT_VARIABLE_NUMBER, 64);
    exec("PRAGMA foreign_keys=ON");
    {
        Statement foreignKeys(*this, "PRAGMA foreign_keys");
        if (!foreignKeys.row() || foreignKeys.integer(0, 0, 1) != 1) {
            throw std::runtime_error("SQLite foreign key enforcement is unavailable");
        }
    }
    exec("PRAGMA temp_store=MEMORY");
    exec("PRAGMA cache_size=-2048");
    exec("PRAGMA mmap_size=0");
    Statement journal(*this, "PRAGMA journal_mode");
    if (!journal.row() || journal.text(0, 16) != "delete") {
        throw std::runtime_error("Unsupported journal mode for the private evidence database");
    }
    Statement size(*this, "PRAGMA page_count");
    if (!size.row() || size.integer(0, 0, limits.maxPages) > limits.maxPages) {
        throw std::runtime_error("Database page limit exceeded");
    }
    switch (limits.maxPages) {
    case 64: exec("PRAGMA max_page_count=64"); break;
    case 256: exec("PRAGMA max_page_count=256"); break;
    case 4096: exec("PRAGMA max_page_count=4096"); break;
    case 16384: exec("PRAGMA max_page_count=16384"); break;
    case 65536: exec("PRAGMA max_page_count=65536"); break;
    }
}

void Connection::check(int result) const
{
    if (result != SQLITE_OK) {
        const char* reason = sqlite3_errstr(result);
        throw std::runtime_error(std::string("SQLite operation failed: ") + reason);
    }
}

void Connection::exec(const char* fixedSql) const
{
    check(sqlite3_exec(handle(), fixedSql, nullptr, nullptr, nullptr));
}

Statement::Statement(const Connection& connection, const char* fixedSql) : connection_(connection)
{
    sqlite3_stmt* raw = nullptr;
    const auto result = sqlite3_prepare_v2(connection.handle(), fixedSql, -1, &raw, nullptr);
    statement_.reset(raw);
    connection.check(result);
}

void Statement::bind(int index, std::string_view value)
{
    connection_.check(sqlite3_bind_text64(statement_.get(), index, value.empty() ? "" : value.data(),
                                          value.size(), SQLITE_TRANSIENT, SQLITE_UTF8));
}

void Statement::bind(int index, std::int64_t value)
{
    connection_.check(sqlite3_bind_int64(statement_.get(), index, value));
}

void Statement::bindNull(int index)
{
    connection_.check(sqlite3_bind_null(statement_.get(), index));
}

bool Statement::row()
{
    const auto result = sqlite3_step(statement_.get());
    if (result == SQLITE_ROW) {
        return true;
    }
    if (result != SQLITE_DONE) {
        connection_.check(result);
    }
    return false;
}

void Statement::done()
{
    if (row()) {
        badValue();
    }
}

void Statement::reset()
{
    connection_.check(sqlite3_reset(statement_.get()));
    connection_.check(sqlite3_clear_bindings(statement_.get()));
}

bool Statement::isNull(int column) const
{
    return sqlite3_column_type(statement_.get(), column) == SQLITE_NULL;
}

std::string Statement::text(int column, std::size_t max) const
{
    if (sqlite3_column_type(statement_.get(), column) != SQLITE_TEXT) {
        badValue();
    }
    const auto* value = sqlite3_column_text(statement_.get(), column);
    const auto size = static_cast<std::size_t>(sqlite3_column_bytes(statement_.get(), column));
    if (!value || size > max) {
        badValue();
    }
    return std::string(reinterpret_cast<const char*>(value), size);
}

std::int64_t Statement::integer(int column, std::int64_t min, std::int64_t max) const
{
    const auto value = sqlite3_column_int64(statement_.get(), column);
    if (sqlite3_column_type(statement_.get(), column) != SQLITE_INTEGER || value < min || value > max) {
        badValue();
    }
    return value;
}

Transaction::Transaction(const Connection& connection, bool write) : connection_(connection)
{
    connection.exec(write ? "BEGIN IMMEDIATE" : "BEGIN");
}

Transaction::~Transaction()
{
    if (active_) {
        sqlite3_exec(connection_.handle(), "ROLLBACK", nullptr, nullptr, nullptr);
    }
}

void Transaction::commit()
{
    connection_.exec("COMMIT");
    active_ = false;
}

}  // namespace datarecall::db
