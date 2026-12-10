#pragma once

#include "local_entry.hpp"

#include <sqlite3.h>

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace datarecall::db {

class Limits {
public:
    int busyMs = 300;
    int maxPages = 16384;
    std::size_t maxPageRows = 500;
    std::size_t maxLoadRows = 20000;
    std::size_t maxTimelineRows = 20000;
    std::size_t maxBatch = 4096;

    void validate() const;
};

enum class OpenMode { existing, initialize, fresh };

class Connection {
public:
    Connection(const std::filesystem::path& path, OpenMode mode, const Limits& limits);
    Connection(const Connection&) = delete;
    Connection& operator=(const Connection&) = delete;
    sqlite3* handle() const noexcept { return db_.get(); }
    bool created() const noexcept { return created_; }
    void exec(const char* fixedSql) const;
    void check(int result) const;

private:
    std::optional<detail::LocalEntry> directory_;
    int operationsLeft_ = 200000;
    std::unique_ptr<sqlite3, decltype(&sqlite3_close_v2)> db_{nullptr, sqlite3_close_v2};
    bool created_ = false;
};

class Statement {
public:
    Statement(const Connection& connection, const char* fixedSql);
    void bind(int index, std::string_view value);
    void bind(int index, std::int64_t value);
    void bindNull(int index);
    bool row();
    void done();
    void reset();
    bool isNull(int column) const;
    std::string text(int column, std::size_t max) const;
    std::int64_t integer(int column, std::int64_t min, std::int64_t max) const;

private:
    const Connection& connection_;
    std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> statement_{nullptr, sqlite3_finalize};
};

class Transaction {
public:
    explicit Transaction(const Connection& connection, bool write = true);
    ~Transaction();
    Transaction(const Transaction&) = delete;
    Transaction& operator=(const Transaction&) = delete;
    void commit();

private:
    const Connection& connection_;
    bool active_ = true;
};

}  // namespace datarecall::db
