// Reads a BinaryFormatter (MS-NRBF) file with src/nrbf and prints every leaf value of the object graph, one per line:
// "path<TAB>kind<TAB>value". tools/tests/ee3_corpus.py writes files and compares this output with the values it wrote,
// so the writer (tools/nrbf_write.py) and the reader are checked against each other.
// Usage: nrbf_roundtrip_test <file.e3s>
#include "stardraft/nrbf.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

using namespace stardraft::nrbf;

namespace {

std::string escaped(const std::string& s) {
    std::string out;
    for (char c : s) {
        if (c == '\\') out += "\\\\";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else if (c == '\t') out += "\\t";
        else out += c;
    }
    return out;
}

void leaf(const Graph& g, const Value& v, const std::string& path, int depth);

void walk(const Graph& g, const Object* o, const std::string& path, int depth) {
    if (!o || depth > 64) return;
    if (o->shortName() == "List`1") {  // a List: its items up to _size, as the importer reads them
        const std::vector<Value> items = g.items(o);
        std::printf("%s.count\tint\t%zu\n", path.c_str(), items.size());
        for (size_t i = 0; i < items.size(); ++i) leaf(g, items[i], path + "[" + std::to_string(i) + "]", depth + 1);
        return;
    }
    if (o->array) {
        std::printf("%s.count\tint\t%zu\n", path.c_str(), o->values.size());
        for (size_t i = 0; i < o->values.size(); ++i) leaf(g, o->values[i], path + "[" + std::to_string(i) + "]", depth + 1);
        return;
    }
    for (size_t i = 0; i < o->names.size() && i < o->values.size(); ++i)
        leaf(g, o->values[i], path + "." + o->names[i], depth + 1);
}

void leaf(const Graph& g, const Value& v, const std::string& path, int depth) {
    switch (v.kind) {
    case Value::Kind::Null: std::printf("%s\tnull\t\n", path.c_str()); return;
    case Value::Kind::Bool: std::printf("%s\tbool\t%d\n", path.c_str(), v.i ? 1 : 0); return;
    case Value::Kind::Int: std::printf("%s\tint\t%lld\n", path.c_str(), static_cast<long long>(v.i)); return;
    case Value::Kind::UInt: std::printf("%s\tuint\t%llu\n", path.c_str(), static_cast<unsigned long long>(v.u)); return;
    case Value::Kind::Real: std::printf("%s\treal\t%.17g\n", path.c_str(), v.d); return;
    case Value::Kind::String: std::printf("%s\tstr\t%s\n", path.c_str(), escaped(v.s).c_str()); return;
    case Value::Kind::Bytes: std::printf("%s\tbytes\t%zu\n", path.c_str(), v.s.size()); return;
    case Value::Kind::Object: {
        const Object* o = g.get(v);
        if (!o) std::printf("%s\tmissing\t\n", path.c_str());
        else walk(g, o, path, depth);
        return;
    }
    }
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: nrbf_roundtrip_test <file>\n");
        return 2;
    }
    std::ifstream in(argv[1], std::ios::binary);
    std::vector<uint8_t> data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    Graph g;
    std::string error;
    if (!g.read(data.data(), data.size(), error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    walk(g, g.root(), "root", 0);
    return 0;
}
