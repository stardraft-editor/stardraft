// The reader of SQLite files (src/sqlite_table.h) on a small database, whole and damaged. No game data.
//
// usage: sqlite_table_test

#include "sqlite_table.h"

#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

using stardraft::SqliteFile;

namespace {

int failures = 0;
#define CHECK(ok, what) \
    do { \
        if (!(ok)) std::printf("FAILED line %d: %s\n", __LINE__, what), ++failures; \
    } while (0)

// Made by SQLite, with pages of 512 bytes (inner pages and a row in overflow pages):
//   CREATE TABLE sounds (id INTEGER PRIMARY KEY CHECK (id BETWEEN 0 AND 19999), -- the sound, its ID
//                        "label" TEXT NOT NULL CHECK (label <> 'a, (b'), sound_file TEXT REFERENCES files (path),
//                        n INTEGER DEFAULT 0, UNIQUE (label, n))
//   (0, 'No sound', NULL, 0), (1, 'One', 'a\one.wav', -2), (7, 700 times 'x', 'b\seven.wav', 70000),
//   and (i, 's<i>', 'c\<i>.wav', 1) for i 10 to 39
constexpr std::string_view kDatabase =
    "U1FMaXRlIGZvcm1hdCAzAAIAAQEAQCAgAAAABAAAAAgAAAAAAAAAAAAAAAMAAAAEAAAAAAAAAAAAAAABAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA"
    "AAAAAAAAAAAEAC6dmA0B+AACAMkAAMkBywAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA"
    "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAgX8BBxcZGQGDWXRhYmxlc291bmRzc291bmRzAkNSRUFURSBUQUJMRSBzb3VuZHMgKAogaWQgSU5URUdF"
    "UiBQUklNQVJZIEtFWSBDSEVDSyAoaWQgQkVUV0VFTiAwIEFORCAxOTk5OSksIC0tIHRoZSBzb3VuZCwgaXRzIElECiAibGFiZWwiIFRFWFQgTk9UIE5V"
    "TEwgQ0hFQ0sgKGxhYmVsIDw+ICdhLCAoYicpLAogc291bmRfZmlsZSBURVhUIFJFRkVSRU5DRVMgZmlsZXMgKHBhdGgpLCBuIElOVEVHRVIgREVGQVVM"
    "VCAwLAogVU5JUVVFIChsYWJlbCwgbikpKwIGFz8ZAQBpbmRleHNxbGl0ZV9hdXRvaW5kZXhfc291bmRzXzFzb3VuZHMDAAAACAAAAAAFAAAAAQH7AAAA"
    "AAYB+wDwAN4AzAC6AKgAlgCEAHIAYABOADwAKgAAAAAQFQUAEx0JczIxY1wyMS53YXYQFAUAEx0JczIwY1wyMC53YXYQEwUAEx0JczE5Y1wxOS53YXYQ"
    "EgUAEx0JczE4Y1wxOC53YXYQEQUAEx0JczE3Y1wxNy53YXYQEAUAEx0JczE2Y1wxNi53YXYQDwUAEx0JczE1Y1wxNS53YXYQDgUAEx0JczE0Y1wxNC53"
    "YXYQDQUAEx0JczEzY1wxMy53YXYQDAUAEx0JczEyY1wxMi53YXYQCwUAEx0JczExY1wxMS53YXYQCgUAEx0JczEwY1wxMC53YXaFUAcGAIsFIwN4eHh4"
    "eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4"
    "eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4"
    "eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eAAAAAQSAQUAEx8BT25lYVxvbmUud2F2/g0ABQAdAAhObyAAAAAFFQoAAAAhAK8AAfMB6gHhAdgBzwHG"
    "Ab0BtAGrAaIBmQGQAYcBfgF1AWwBYwFaAVEBSAE/ATYBLQEkARsBEgEJAQAA9wDuAOUA3ACvAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA"
    "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAACFRQWLBQMBeHh4eHh4eHh4eHh4"
    "eHh4eHh4eHh4eHh4eHh4eHh4eHh4eAAAAAcIBBMJAXMzOScIBBMJAXMzOCYIBBMJAXMzNyUIBBMJAXMzNiQIBBMJAXMzNSMIBBMJAXMzNCIIBBMJAXMz"
    "MyEIBBMJAXMzMiAIBBMJAXMzMR8IBBMJAXMzMB4IBBMJAXMyOR0IBBMJAXMyOBwIBBMJAXMyNxsIBBMJAXMyNhoIBBMJAXMyNRkIBBMJAXMyNBgIBBMJ"
    "AXMyMxcIBBMJAXMyMhYIBBMJAXMyMRUIBBMJAXMyMBQIBBMJAXMxORMIBBMJAXMxOBIIBBMJAXMxNxEIBBMJAXMxNhAIBBMJAXMxNQ8IBBMJAXMxNA4I"
    "BBMJAXMxMw0IBBMJAXMxMgwIBBMJAXMxMQsIBBMJAXMxMAoIBBMBCU9uZf4MBB0ICE5vIHNvdW5kAAAAAHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4"
    "eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4"
    "eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4"
    "eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4"
    "eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4"
    "eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4"
    "eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4YlxzZXZlbi53YXYBEXANAAAADwAqAAHxAd0BAgDwAN4AzAC6AKgAlgCEAHIAYABOADwAKgAA"
    "AAAQFQUAEx0JczIxY1wyMS53YXYQFAUAEx0JczIwY1wyMC53YXYQEwUAEx0JczE5Y1wxOS53YXYQEgUAEx0JczE4Y1wxOC53YXYQEQUAEx0JczE3Y1wx"
    "Ny53YXYQEAUAEx0JczE2Y1wxNi53YXYQDwUAEx0JczE1Y1wxNS53YXYQDgUAEx0JczE0Y1wxNC53YXYQDQUAEx0JczEzY1wxMy53YXYQDAUAEx0JczEy"
    "Y1wxMi53YXYQCwUAEx0JczExY1wxMS53YXYQCgUAEx0JczEwY1wxMC53YXaFUAcGAIsFIwN4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4"
    "eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4"
    "eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eAAA"
    "AAQSAQUAEx8BT25lYVxvbmUud2F2/g0ABQAdAAhObyBzb3VuZA0AAAASALwAAe4B3AHKAbgBpgGUAYIBcAFeAUwBOgEoARYBBADyAOAAzgC8AAAAAAAA"
    "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA"
    "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAECcFABMdCXMzOWNcMzkud2F2ECYFABMdCXMzOGNcMzgud2F2"
    "ECUFABMdCXMzN2NcMzcud2F2ECQFABMdCXMzNmNcMzYud2F2ECMFABMdCXMzNWNcMzUud2F2ECIFABMdCXMzNGNcMzQud2F2ECEFABMdCXMzM2NcMzMu"
    "d2F2ECAFABMdCXMzMmNcMzIud2F2EB8FABMdCXMzMWNcMzEud2F2EB4FABMdCXMzMGNcMzAud2F2EB0FABMdCXMyOWNcMjkud2F2EBwFABMdCXMyOGNc"
    "Mjgud2F2EBsFABMdCXMyN2NcMjcud2F2EBoFABMdCXMyNmNcMjYud2F2EBkFABMdCXMyNWNcMjUud2F2EBgFABMdCXMyNGNcMjQud2F2EBcFABMdCXMy"
    "M2NcMjMud2F2EBYFABMdCXMyMmNcMjIud2F2AAAACHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4"
    "eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4"
    "eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4"
    "eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4"
    "eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4"
    "eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4"
    "eHh4eHh4eHh4eHh4eHh4eHgAAAAAeHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4"
    "eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4eHh4"
    "eHh4eHgBEXAHAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA"
    "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA"
    "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA"
    "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA"
    "AAAAAAAAAA==";

std::vector<uint8_t> bytesOf(std::string_view text) {
    std::vector<uint8_t> out;
    uint32_t bits = 0;
    int n = 0;
    for (const char c : text) {
        const int v = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' ? 62 : c == '/' ? 63 : -1;
        if (v < 0) break;  // ("=": the end)
        bits = bits << 6 | uint32_t(v), n += 6;
        if (n >= 8) n -= 8, out.push_back(uint8_t(bits >> n));
    }
    return out;
}

const std::string* text(const SqliteFile::Value& v) { return std::get_if<std::string>(&v); }
int64_t number(const SqliteFile::Value& v) { return std::get_if<int64_t>(&v) ? *std::get_if<int64_t>(&v) : -999; }

}  // namespace

int main() {
    const std::vector<uint8_t> file = bytesOf(kDatabase);
    std::string error;
    std::vector<SqliteFile::Row> rows;
    SqliteFile db;
    CHECK(db.open(file, error) && db.hasTable("sounds") && !db.hasTable("images"), "the file opens and has its table");
    CHECK(db.read("sounds", {"sound_file", "id", "n", "LABEL"}, rows, error) && rows.size() == 33, "each row, with the columns asked for");
    if (rows.size() == 33) {
        CHECK(number(rows[0][1]) == 0 && std::holds_alternative<std::monostate>(rows[0][0]) && number(rows[0][2]) == 0, "row 0: NULL and 0");
        CHECK(text(rows[1][0]) && *text(rows[1][0]) == "a\\one.wav" && number(rows[1][2]) == -2, "a text and a negative number");
        CHECK(number(rows[2][1]) == 7 && number(rows[2][2]) == 70000 && text(rows[2][3]) && *text(rows[2][3]) == std::string(700, 'x'), "a row in overflow pages");
        bool order = true;
        for (size_t i = 3; i < rows.size(); ++i) order = order && number(rows[i][1]) == int64_t(i + 7) && text(rows[i][3]) && *text(rows[i][3]) == "s" + std::to_string(i + 7);
        CHECK(order, "the rows of all pages, in the order of their IDs");
    }
    CHECK(!db.read("images", {"id"}, rows, error) && !db.read("sounds", {"priority"}, rows, error) && !error.empty(), "no such table or column");
    CHECK(!db.open(std::vector<uint8_t>(200, uint8_t(1)), error) && !db.open({}, error), "not a database");
    // A damaged file is refused or gives other values; it never reads past the bytes and always ends.
    for (size_t cut = 0; cut < file.size(); cut += 37) {
        const std::vector<uint8_t> part(file.begin(), file.begin() + std::ptrdiff_t(cut));
        SqliteFile d;
        CHECK(!(d.open(part, error) && d.read("sounds", {"id"}, rows, error)) || rows.size() < 34, "a file cut short");
    }
    uint32_t random = 1;
    for (int i = 0; i < 3000; ++i) {
        std::vector<uint8_t> bad = file;
        for (int k = 0; k <= i % 8; ++k) {
            random = random * 1103515245u + 12345u;
            bad[(random >> 8) % bad.size()] = uint8_t(random >> 24);
        }
        SqliteFile d;
        if (d.open(bad, error)) d.read("sounds", {"id", "label"}, rows, error);
    }
    std::printf("%d failures\n", failures);
    return failures ? 1 : 0;
}
