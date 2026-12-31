#include "stardraft/locations.h"

#include "byteio.h"

namespace stardraft {

std::vector<Location> readLocations(const Chk& chk) {
    std::vector<Location> out;
    const Section* s = chk.find("MRGN");
    if (!s) return out;
    for (size_t o = 0; o + Location::kSize <= s->data.size(); o += Location::kSize) {
        Location l;
        l.left = readU32(s->data, o);
        l.top = readU32(s->data, o + 4);
        l.right = readU32(s->data, o + 8);
        l.bottom = readU32(s->data, o + 12);
        l.nameString = readU16(s->data, o + 16);
        l.elevation = readU16(s->data, o + 18);
        out.push_back(l);
    }
    return out;
}

void writeLocations(Chk& chk, const std::vector<Location>& locations) {
    Bytes d;
    d.reserve(locations.size() * Location::kSize);
    for (const auto& l : locations) {
        appendU32(d, l.left);
        appendU32(d, l.top);
        appendU32(d, l.right);
        appendU32(d, l.bottom);
        appendU16(d, l.nameString);
        appendU16(d, l.elevation);
    }
    chk.set("MRGN", std::move(d));
}

std::string pastedLocationName(const std::string& name, const std::set<std::string>& used) {
    if (!name.empty() && !used.count(name)) return name;
    std::string base = name;
    if (const size_t at = base.rfind(" copy"); at != std::string::npos && base.find_first_not_of("0123456789", at + 5) == std::string::npos) base.resize(at);
    for (int n = 1;; ++n)
        if (std::string s = base + " copy" + std::to_string(n); !used.count(s)) return s;
}

}  // namespace stardraft
