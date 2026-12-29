#pragma once

// Reads the tables of an SQLite 3 database file, read only and from memory (https://www.sqlite.org/fileformat.html). For
// data files that a mod keeps in this format (Cosmonarchy's arr\game.db). What such a file has: UTF-8 text, plain tables
// (not WITHOUT ROWID) and no write-ahead log. Anything else is an error, not a guess.

#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <variant>
#include <vector>

namespace stardraft {

class SqliteFile {
public:
    // NULL, an integer or a text. (A real number or a blob is an error of the row's table.)
    using Value = std::variant<std::monostate, int64_t, std::string>;
    using Row = std::vector<Value>;

    // `bytes` must stay while the file is used. False with `error` when it is not a database that this can read.
    bool open(std::span<const uint8_t> bytes, std::string& error);
    bool hasTable(const std::string& name) const { return tables_.count(name) != 0; }
    // The values of `columns` of each row, in the order of the row IDs. False when the table or a column is not there, or
    // the file is damaged.
    bool read(const std::string& table, const std::vector<std::string>& columns, std::vector<Row>& out, std::string& error) const;

private:
    struct Table {
        uint32_t root = 0;
        std::string sql;
    };
    struct Record {
        int64_t rowId = 0;
        std::vector<Value> values;
    };
    std::span<const uint8_t> page(uint32_t number) const;
    bool walk(uint32_t root, std::vector<Record>& out, std::string& error) const;

    std::span<const uint8_t> bytes_;
    uint32_t pageSize_ = 0, usable_ = 0;
    std::map<std::string, Table> tables_;
};

}  // namespace stardraft
