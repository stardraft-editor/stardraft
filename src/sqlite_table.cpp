#include "sqlite_table.h"

#include <algorithm>
#include <cctype>
#include <cstring>

namespace stardraft {

namespace {

constexpr size_t kMaxRows = 1000000;  // (a damaged file does not fill the memory)

uint32_t big(std::span<const uint8_t> b, size_t at, int bytes) {
    uint32_t v = 0;
    for (int i = 0; i < bytes; ++i) v = v << 8 | b[at + size_t(i)];
    return v;
}

// A variable length integer (1 to 9 bytes) at `at`, which moves past it. False at the end of the bytes.
bool varint(std::span<const uint8_t> b, size_t& at, uint64_t& out) {
    out = 0;
    for (int i = 0; i < 9; ++i) {
        if (at >= b.size()) return false;
        const uint8_t c = b[at++];
        if (i == 8) return out = out << 8 | c, true;
        out = out << 7 | (c & 0x7F);
        if (!(c & 0x80)) return true;
    }
    return true;
}

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return s;
}

struct Column {
    std::string name;
    bool rowId = false;  // (INTEGER PRIMARY KEY: its value is the row's ID, and the record has NULL)
};

// The columns of a CREATE TABLE statement: the first word of each part between the outer brackets that is not a
// constraint of the table. False when the statement has another form (CREATE TABLE ... AS, WITHOUT ROWID, a virtual table).
bool columnsOf(const std::string& sql, std::vector<Column>& out) {
    std::vector<std::vector<std::string>> parts(1);
    int depth = 0;
    std::string tail;
    bool closed = false;
    for (size_t i = 0; i < sql.size();) {
        const char c = sql[i];
        if (c == '-' && i + 1 < sql.size() && sql[i + 1] == '-') {
            while (i < sql.size() && sql[i] != '\n') ++i;
        } else if (c == '/' && i + 1 < sql.size() && sql[i + 1] == '*') {
            const size_t end = sql.find("*/", i + 2);
            if (end == std::string::npos) return false;
            i = end + 2;
        } else if (c == '\'' || c == '"' || c == '`' || c == '[') {
            const char close = c == '[' ? ']' : c;
            std::string word;
            for (++i;; ++i) {
                if (i >= sql.size()) return false;
                if (sql[i] != close) word += sql[i];
                else if (close != ']' && i + 1 < sql.size() && sql[i + 1] == close) word += close, ++i;
                else break;
            }
            ++i;
            if (depth == 1) parts.back().push_back(word);
        } else if (c == '(') {
            if (closed) return false;
            ++depth, ++i;
        } else if (c == ')') {
            if (--depth < 0) return false;
            closed = closed || depth == 0;
            ++i;
        } else if (c == ',' && depth == 1) {
            parts.emplace_back(), ++i;
        } else if (std::isalnum(static_cast<unsigned char>(c)) || c == '_' || (c & 0x80)) {
            std::string word;
            for (; i < sql.size() && (std::isalnum(static_cast<unsigned char>(sql[i])) || sql[i] == '_' || (sql[i] & 0x80)); ++i) word += sql[i];
            if (depth == 1) parts.back().push_back(word);
            else if (closed) tail += lower(word) + " ";
        } else {
            ++i;
        }
    }
    if (!closed || depth || tail.find("without ") != std::string::npos) return false;
    for (const auto& words : parts) {
        if (words.empty()) return false;
        const std::string first = lower(words[0]);
        if (first == "constraint" || first == "primary" || first == "unique" || first == "check" || first == "foreign") {
            // (PRIMARY KEY (id) as a line of its own can name the row's ID too: not read)
            if (std::any_of(words.begin(), words.end(), [](const std::string& w) { return lower(w) == "primary"; })) return false;
            continue;
        }
        Column col{first};
        if (words.size() >= 4 && lower(words[1]) == "integer")
            for (size_t k = 2; k + 1 < words.size(); ++k)
                if (lower(words[k]) == "primary" && lower(words[k + 1]) == "key") col.rowId = k + 2 >= words.size() || lower(words[k + 2]) != "desc";
        out.push_back(col);
    }
    return true;
}

}  // namespace

std::span<const uint8_t> SqliteFile::page(uint32_t number) const {
    if (!number || uint64_t(number) * pageSize_ > bytes_.size()) return {};
    return bytes_.subspan(size_t(number - 1) * pageSize_, usable_);
}

bool SqliteFile::open(std::span<const uint8_t> bytes, std::string& error) {
    tables_.clear();
    bytes_ = bytes;
    if (bytes.size() < 100 || std::memcmp(bytes.data(), "SQLite format 3", 16) != 0) return error = "not an SQLite database", false;
    pageSize_ = big(bytes, 16, 2);
    if (pageSize_ == 1) pageSize_ = 65536;
    if (pageSize_ < 512 || (pageSize_ & (pageSize_ - 1)) || pageSize_ - bytes[20] < 480) return error = "the database is damaged (its page size)", false;
    usable_ = pageSize_ - bytes[20];
    if (big(bytes, 56, 4) > 1) return error = "the database's text is not UTF-8", false;  // (0: an empty database)
    std::vector<Record> rows;
    if (!walk(1, rows, error)) return false;
    for (const Record& r : rows) {  // (sqlite_schema: type, name, tbl_name, rootpage, sql)
        if (r.values.size() < 5) continue;
        const std::string *type = std::get_if<std::string>(&r.values[0]), *name = std::get_if<std::string>(&r.values[1]),
                          *sql = std::get_if<std::string>(&r.values[4]);
        const int64_t* root = std::get_if<int64_t>(&r.values[3]);
        if (type && name && sql && root && *type == "table" && *root > 0 && *root <= int64_t(UINT32_MAX)) tables_[*name] = {uint32_t(*root), *sql};
    }
    return true;
}

bool SqliteFile::walk(uint32_t root, std::vector<Record>& out, std::string& error) const {
    auto damaged = [&](const char* what) { return error = std::string("the database is damaged (") + what + ")", false; };
    const size_t pages = bytes_.size() / pageSize_;
    std::vector<uint32_t> todo{root};
    std::vector<bool> seen(pages + 1);
    std::vector<uint8_t> payload;
    while (!todo.empty()) {
        const uint32_t number = todo.back();
        todo.pop_back();
        const std::span<const uint8_t> p = page(number);
        if (p.empty() || seen[number]) return damaged("a page number");
        seen[number] = true;
        const size_t head = number == 1 ? 100 : 0;
        const uint8_t kind = p[head];
        if (kind != 5 && kind != 13) return damaged("a table's page");
        const size_t cells = big(p, head + 3, 2), list = head + (kind == 5 ? 12 : 8);
        if (list + cells * 2 > p.size()) return damaged("a page's cells");
        if (kind == 5) {  // (an inner page: the pages below it, the last one first on the stack)
            todo.push_back(big(p, head + 8, 4));
            for (size_t i = cells; i-- > 0;) {
                const size_t at = big(p, list + 2 * i, 2);
                if (at + 4 > p.size()) return damaged("a cell");
                todo.push_back(big(p, at, 4));
            }
            continue;
        }
        for (size_t i = 0; i < cells; ++i) {
            size_t at = big(p, list + 2 * i, 2);
            uint64_t size = 0, rowId = 0;
            if (!varint(p, at, size) || !varint(p, at, rowId) || size > bytes_.size()) return damaged("a row");
            // A long row goes on in overflow pages.
            const uint64_t most = usable_ - 35, least = (usable_ - 12) * 32 / 255 - 23;
            uint64_t here = size;
            if (size > most) {
                here = least + (size - least) % (usable_ - 4);
                if (here > most) here = least;
            }
            if (at + here + (here < size ? 4 : 0) > p.size()) return damaged("a row");
            payload.assign(p.begin() + std::ptrdiff_t(at), p.begin() + std::ptrdiff_t(at + here));
            for (uint32_t next = here < size ? big(p, at + size_t(here), 4) : 0; payload.size() < size;) {
                const std::span<const uint8_t> more = page(next);
                if (more.empty()) return damaged("a long row");
                const size_t take = size_t(std::min<uint64_t>(size - payload.size(), usable_ - 4));
                payload.insert(payload.end(), more.begin() + 4, more.begin() + 4 + std::ptrdiff_t(take));
                next = big(more, 0, 4);
            }
            // The record: the size of its header, the type of each value, the values.
            Record r;
            r.rowId = int64_t(rowId);
            size_t type = 0;
            uint64_t header = 0;
            if (!varint(payload, type, header) || header > payload.size()) return damaged("a row's header");
            size_t value = size_t(header);
            while (type < header) {
                uint64_t t = 0;
                if (!varint(payload, type, t) || type > header) return damaged("a row's header");
                static constexpr int kIntegerBytes[] = {0, 1, 2, 3, 4, 6, 8};
                if (t == 0) {
                    r.values.emplace_back();
                } else if (t <= 6) {
                    const size_t n = size_t(kIntegerBytes[t]);
                    if (n > payload.size() - value) return damaged("a value");
                    uint64_t v = payload[value] & 0x80 ? ~uint64_t(0) : 0;
                    for (size_t k = 0; k < n; ++k) v = v << 8 | payload[value + k];
                    r.values.emplace_back(int64_t(v)), value += n;
                } else if (t == 8 || t == 9) {
                    r.values.emplace_back(int64_t(t - 8));
                } else if (t >= 13 && t % 2) {
                    const uint64_t n = (t - 13) / 2;
                    if (n > payload.size() - value) return damaged("a value");
                    r.values.emplace_back(std::string(payload.begin() + std::ptrdiff_t(value), payload.begin() + std::ptrdiff_t(value + n)));
                    value += size_t(n);
                } else {
                    return error = "the database has a value of a kind that is not read (a real number or a blob)", false;
                }
            }
            out.push_back(std::move(r));
            if (out.size() > kMaxRows) return damaged("too many rows");
        }
    }
    return true;
}

bool SqliteFile::read(const std::string& table, const std::vector<std::string>& columns, std::vector<Row>& out, std::string& error) const {
    out.clear();
    const auto it = tables_.find(table);
    if (it == tables_.end()) return error = "the database has no table " + table, false;
    std::vector<Column> all;
    if (!columnsOf(it->second.sql, all)) return error = "the database's table " + table + " has a form that is not read", false;
    std::vector<size_t> at;
    for (const std::string& c : columns) {
        const auto col = std::find_if(all.begin(), all.end(), [&](const Column& x) { return x.name == lower(c); });
        if (col == all.end()) return error = "the database's table " + table + " has no column " + c, false;
        at.push_back(size_t(col - all.begin()));
    }
    std::vector<Record> rows;
    if (!walk(it->second.root, rows, error)) return false;
    for (Record& r : rows) {
        Row row;
        for (const size_t c : at) {
            if (all[c].rowId) row.emplace_back(r.rowId);
            else row.push_back(c < r.values.size() ? r.values[c] : Value());  // (a column added later: NULL in the older rows)
        }
        out.push_back(std::move(row));
    }
    return true;
}

}  // namespace stardraft
