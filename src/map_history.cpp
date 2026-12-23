#include "stardraft/map_history.h"

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstring>
#include <set>
#include <string_view>
#include <unordered_map>

#include <zstd.h>

namespace stardraft {

namespace {

constexpr uint32_t kMagic = 0x49484453;  // "SDHI"
constexpr uint16_t kVersion = 2;  // (1, never in a public build: each entry packed alone, with zlib)
constexpr uint32_t kSeedChunk = 0x44454553, kTipChunk = 0x20504954, kEntryChunk = 0x52544E45, kStartChunk = 0x54525453;  // "SEED", "TIP ", "ENTR", "STRT"
constexpr size_t kMaxPart = 64u << 20, kMaxState = 256u << 20;  // (a damaged file does not take the memory)

struct Writer {
    Bytes b;
    void u8(uint8_t v) { b.push_back(v); }
    void u16(uint16_t v) { u8(uint8_t(v)), u8(uint8_t(v >> 8)); }
    void u32(uint32_t v) { u16(uint16_t(v)), u16(uint16_t(v >> 16)); }
    void u64(uint64_t v) { u32(uint32_t(v)), u32(uint32_t(v >> 32)); }
    void num(uint64_t v) {  // 7 bits a byte
        while (v >= 0x80) u8(uint8_t(v) | 0x80), v >>= 7;
        u8(uint8_t(v));
    }
    void bytes(const uint8_t* p, size_t n) { b.insert(b.end(), p, p + n); }
    void text(std::string_view s) { num(s.size()), bytes(reinterpret_cast<const uint8_t*>(s.data()), s.size()); }
    void data(const Bytes& d) { num(d.size()), bytes(d.data(), d.size()); }
};

struct Reader {
    const uint8_t* p = nullptr;
    size_t n = 0, i = 0;
    bool ok = true;
    explicit Reader(const Bytes& b) : p(b.data()), n(b.size()) {}
    bool need(size_t k) { return ok = ok && k <= n - i; }
    bool done() const { return !ok || i >= n; }
    uint8_t u8() { return need(1) ? p[i++] : uint8_t(0); }
    uint16_t u16() {
        const uint16_t a = u8();
        return uint16_t(a | u8() << 8);
    }
    uint32_t u32() {
        const uint32_t a = u16();
        return a | uint32_t(u16()) << 16;
    }
    uint64_t u64() {
        const uint64_t a = u32();
        return a | uint64_t(u32()) << 32;
    }
    uint64_t num() {
        uint64_t v = 0;
        for (int s = 0; s < 64; s += 7) {
            const uint8_t c = u8();
            v |= uint64_t(c & 0x7F) << s;
            if (!(c & 0x80)) return v;
        }
        return ok = false, 0;
    }
    bool take(size_t k, Bytes& out) {
        if (!need(k)) return false;
        out.assign(p + i, p + i + k);
        i += k;
        return true;
    }
    std::string text() {
        const uint64_t k = num();
        if (!ok || k > n - i) return ok = false, std::string();
        std::string s(reinterpret_cast<const char*>(p + i), size_t(k));
        i += size_t(k);
        return s;
    }
    Bytes data() {
        const uint64_t k = num();
        Bytes d;
        if (!ok || k > n - i) return ok = false, d;
        take(size_t(k), d);
        return d;
    }
};

// In memory, an entry's change and a kept state, each alone: u8 1 and a zstd frame when that is smaller, else u8 0 and the
// bytes. Fast (level 1): in the file the entries are packed together again (FrameWriter).
Bytes pack(const Bytes& raw) {
    Writer w;
    if (raw.size() > 64) {
        Bytes z(ZSTD_compressBound(raw.size()));
        const size_t n = ZSTD_compress(z.data(), z.size(), raw.data(), raw.size(), 1);
        if (!ZSTD_isError(n) && n < raw.size()) {
            w.u8(1), w.bytes(z.data(), n);
            return std::move(w.b);
        }
    }
    w.u8(0), w.bytes(raw.data(), raw.size());
    return std::move(w.b);
}
bool unpack(const Bytes& packed, Bytes& raw) {
    Reader r(packed);
    const uint8_t how = r.u8();
    if (!r.ok || how > 1) return false;
    if (!how) return r.take(r.n - r.i, raw);
    const unsigned long long size = ZSTD_getFrameContentSize(r.p + r.i, r.n - r.i);
    if (size == ZSTD_CONTENTSIZE_UNKNOWN || size == ZSTD_CONTENTSIZE_ERROR || size > kMaxState) return false;
    raw.assign(size_t(size), 0);
    return ZSTD_decompress(raw.data(), raw.size(), r.p + r.i, r.n - r.i) == raw.size();
}

// The file's one zstd frame, with a checksum: the chunks go in one after the other, so an entry is packed with what the
// entries before it (and the newest state) already said.
class FrameWriter {
public:
    explicit FrameWriter(Bytes& out) : out_(out), room_(ZSTD_CStreamOutSize()), c_(ZSTD_createCCtx()) {
        ZSTD_CCtx_setParameter(c_, ZSTD_c_compressionLevel, kFileLevel);
        ZSTD_CCtx_setParameter(c_, ZSTD_c_checksumFlag, 1);
    }
    ~FrameWriter() { ZSTD_freeCCtx(c_); }
    FrameWriter(const FrameWriter&) = delete;
    FrameWriter& operator=(const FrameWriter&) = delete;
    void put(const Bytes& b) { step(b, ZSTD_e_continue); }
    void end() { step({}, ZSTD_e_end); }

private:
    void step(const Bytes& b, ZSTD_EndDirective how) {
        ZSTD_inBuffer in{b.data(), b.size(), 0};
        for (;;) {
            ZSTD_outBuffer o{room_.data(), room_.size(), 0};
            const size_t left = ZSTD_compressStream2(c_, &o, &in, how);
            if (ZSTD_isError(left)) return;  // (no memory: the frame is not whole, so it is not read back)
            out_.insert(out_.end(), room_.begin(), room_.begin() + std::ptrdiff_t(o.pos));
            if (how == ZSTD_e_end ? !left : in.pos == in.size) return;
        }
    }
    static constexpr int kFileLevel = 9;  // (3: a tenth to a fifth larger; 19: a tenth smaller, but a save takes several times as long)
    Bytes& out_;
    Bytes room_;
    ZSTD_CCtx* c_;
};
class FrameReader {
public:
    FrameReader(const uint8_t* p, size_t n) : in_{p, n, 0}, room_(ZSTD_DStreamOutSize()), d_(ZSTD_createDCtx()) {}
    ~FrameReader() { ZSTD_freeDCtx(d_); }
    FrameReader(const FrameReader&) = delete;
    FrameReader& operator=(const FrameReader&) = delete;
    // The next `n` bytes. The memory grows with what comes, not with what a damaged size says.
    bool take(size_t n, Bytes& out) {
        out.clear();
        while (out.size() < n) {
            if (at_ == have_ && !more()) return false;
            const size_t k = std::min(n - out.size(), have_ - at_);
            out.insert(out.end(), room_.begin() + std::ptrdiff_t(at_), room_.begin() + std::ptrdiff_t(at_ + k));
            at_ += k;
        }
        return true;
    }
    // The frame ended, whole and with the right checksum, and nothing is after it.
    bool done() { return at_ == have_ && !more() && ended_ && in_.pos == in_.size; }

private:
    bool more() {
        at_ = have_ = 0;
        while (!have_ && !ended_ && !bad_) {
            ZSTD_outBuffer o{room_.data(), room_.size(), 0};
            const size_t was = in_.pos, left = ZSTD_decompressStream(d_, &o, &in_);
            have_ = o.pos, total_ += o.pos;
            ended_ = !left;
            bad_ = ZSTD_isError(left) || total_ > kMaxFile || (!ended_ && !have_ && in_.pos == was);
        }
        return have_ && !bad_;
    }
    static constexpr uint64_t kMaxFile = uint64_t(4) << 30;
    ZSTD_inBuffer in_;
    Bytes room_;
    ZSTD_DCtx* d_;
    size_t at_ = 0, have_ = 0;
    uint64_t total_ = 0;
    bool ended_ = false, bad_ = false;
};

// How a part's bytes compare: the size of its cells or records, and whether it is a list (records come and go, and
// change places) or a grid (each cell has its place).
struct Shape {
    size_t record = 1;
    bool list = false;
};
Shape shapeOf(const std::string& key) {
    const std::string_view k = std::string_view(key).substr(0, 8);
    if (k == "chk:UNIT") return {36, true};
    if (k == "chk:DD2 ") return {8, true};
    if (k == "chk:THG2") return {10, true};
    if (k == "chk:MRGN") return {20, false};
    if (k == "chk:ISOM" || k == "chk:MTXM" || k == "chk:TILE") return {2, false};
    return {};
}

// The bytes `to` made from `from`: runs, each num(length * 2) and the place in `from` (from where the last copy ended
// and the new bytes since, zigzag), or num(length * 2 + 1) and new bytes.
struct DeltaWriter {
    Writer w;
    const Bytes& to;
    size_t at = 0;      // the next byte of `to` to say
    size_t expect = 0;  // where in `from` a copy goes on when nothing moved
    explicit DeltaWriter(const Bytes& t) : to(t) {}
    void fresh(size_t until) {
        if (until <= at) return;
        w.num((until - at) * 2 + 1), w.bytes(to.data() + at, until - at);
        expect += until - at, at = until;
    }
    void copy(size_t toAt, size_t fromAt, size_t n) {
        if (!n) return;
        fresh(toAt);
        const int64_t d = int64_t(fromAt) - int64_t(expect);
        w.num(n * 2), w.num(uint64_t(d) << 1 ^ uint64_t(d >> 63));
        at = toAt + n, expect = fromAt + n;
    }
};
Bytes deltaOf(const Bytes& from, const Bytes& to, Shape shape) {
    DeltaWriter d(to);
    size_t rec = shape.record;
    if (from.size() % rec || to.size() % rec) rec = 1, shape.list = false;
    const size_t nf = from.size() / rec, nt = to.size() / rec;
    const auto same = [&](size_t f, size_t t) { return std::memcmp(from.data() + f * rec, to.data() + t * rec, rec) == 0; };
    size_t pre = 0, suf = 0;
    while (pre < nf && pre < nt && same(pre, pre)) ++pre;
    while (suf < nf - pre && suf < nt - pre && same(nf - 1 - suf, nt - 1 - suf)) ++suf;
    d.copy(0, 0, pre * rec);
    if (shape.list) {
        const auto view = [&](const Bytes& b, size_t k) { return std::string_view(reinterpret_cast<const char*>(b.data()) + k * rec, rec); };
        std::unordered_map<std::string_view, std::vector<size_t>> places;  // (each record's places in `from`, the last first)
        for (size_t k = nf - suf; k-- > pre;) places[view(from, k)].push_back(k);
        for (size_t k = pre; k < nt - suf;) {
            const auto it = places.find(view(to, k));
            if (it == places.end() || it->second.empty()) {
                ++k;
                continue;
            }
            const size_t f = it->second.back();
            it->second.pop_back();
            size_t n = 1;
            while (k + n < nt - suf && f + n < nf - suf && same(f + n, k + n)) ++n;
            d.copy(k * rec, f * rec, n * rec);
            k += n;
        }
    } else if (nf == nt) {
        for (size_t k = pre; k < nt - suf;) {
            size_t n = 0;
            while (k + n < nt - suf && same(k + n, k + n)) ++n;
            if (n * rec >= 8) d.copy(k * rec, k * rec, n * rec);  // (a shorter run costs less as new bytes)
            k += n ? n : 1;
        }
    }
    d.copy((nt - suf) * rec, (nf - suf) * rec, suf * rec);
    d.fresh(to.size());
    return std::move(d.w.b);
}
bool applyDelta(const Bytes& from, const Bytes& delta, Bytes& out, size_t most) {
    out.clear();
    Reader r(delta);
    size_t expect = 0;
    while (!r.done()) {
        const uint64_t v = r.num(), n = v >> 1;
        if (!r.ok || !n || n > most - out.size()) return false;
        if (v & 1) {
            if (!r.need(size_t(n))) return false;
            out.insert(out.end(), r.p + r.i, r.p + r.i + n);
            r.i += size_t(n), expect += size_t(n);
        } else {
            const uint64_t z = r.num();
            const uint64_t at = uint64_t(expect) + ((z >> 1) ^ (~(z & 1) + 1));  // (wraps as the sum does: checked below)
            if (!r.ok || at > from.size() || n > from.size() - at) return false;
            out.insert(out.end(), from.begin() + std::ptrdiff_t(at), from.begin() + std::ptrdiff_t(at + n));
            expect = size_t(at + n);
        }
    }
    return r.ok;
}

enum class Op : uint8_t { Gone = 0, Changed = 1, New = 2 };

HistoryPart* partOf(HistoryState& s, const std::string& key) {
    for (HistoryPart& p : s.parts)
        if (p.key == key) return &p;
    return nullptr;
}

void writeState(Writer& w, const HistoryState& s) {
    w.num(s.parts.size());
    for (const HistoryPart& p : s.parts) w.text(p.key), w.num(p.gap), w.data(p.data);
}
bool readState(Reader& r, HistoryState& s) {
    s.parts.clear();
    const uint64_t n = r.num();
    if (n > HistoryState::kMaxParts) return false;
    for (uint64_t k = 0; r.ok && k < n; ++k) {
        HistoryPart p;
        p.key = r.text(), p.gap = uint32_t(r.num()), p.data = r.data();
        if (p.data.size() > kMaxPart || partOf(s, p.key)) return false;
        s.parts.push_back(std::move(p));
    }
    return r.ok;
}

// An entry's fields: a tag, its size, its bytes. A field that this version does not know is left out.
enum class Field : uint8_t { Kind = 1, Time = 2, Name = 3, Count = 4, Seeds = 5, Restored = 6, Before = 7, Back = 8, Label = 9, Laid = 10 };
// (the change and the steps go in as they are, not packed: the file's frame packs them)
Bytes writeEntry(const HistoryEntry& e) {
    Writer out;
    const auto field = [&](Field f, const Writer& v) { out.u8(uint8_t(f)), out.data(v.b); };
    Writer kind, time, name, count, seeds, restored, before, back, label, laid;
    kind.u8(uint8_t(e.kind)), field(Field::Kind, kind);
    time.u64(uint64_t(e.time)), field(Field::Time, time);
    name.bytes(reinterpret_cast<const uint8_t*>(e.name.data()), e.name.size()), field(Field::Name, name);
    if (e.count >= 0) count.num(uint64_t(e.count)), field(Field::Count, count);
    if (e.seedTo > e.seedFrom) seeds.num(e.seedFrom), seeds.num(e.seedTo), field(Field::Seeds, seeds);
    if (e.kind == HistoryEntry::Kind::Restore) restored.num(e.restored), field(Field::Restored, restored);
    before.u32(e.before), field(Field::Before, before);
    Bytes raw;
    if (!unpack(e.back, raw)) raw.clear();
    back.bytes(raw.data(), raw.size()), field(Field::Back, back);
    if (!e.label.empty()) label.bytes(reinterpret_cast<const uint8_t*>(e.label.data()), e.label.size()), field(Field::Label, label);
    if (!e.laid.empty() && unpack(e.laid, raw)) laid.bytes(raw.data(), raw.size()), field(Field::Laid, laid);
    return std::move(out.b);
}
bool readEntry(const Bytes& data, HistoryEntry& e) {
    Reader r(data);
    bool hasBack = false, hasBefore = false;
    while (!r.done()) {
        const Field f = Field(r.u8());
        const Bytes v = r.data();
        if (!r.ok) return false;
        Reader x(v);
        switch (f) {
        case Field::Kind: e.kind = HistoryEntry::Kind(std::min<uint8_t>(x.u8(), 2)); break;
        case Field::Time: e.time = int64_t(x.u64()); break;
        case Field::Name: e.name.assign(v.begin(), v.end()); break;
        case Field::Count: e.count = int(std::min<uint64_t>(x.num(), 0x7FFFFFFF)); break;
        case Field::Seeds: e.seedFrom = uint32_t(x.num()), e.seedTo = uint32_t(x.num()); break;
        case Field::Restored: e.restored = uint32_t(x.num()); break;
        case Field::Before: e.before = x.u32(), hasBefore = true; break;
        case Field::Back: e.back = pack(v), hasBack = true; break;
        case Field::Label: e.label.assign(v.begin(), v.end()); break;
        case Field::Laid: e.laid = pack(v); break;
        default: break;
        }
        if (!x.ok) return false;
    }
    return r.ok && hasBack && hasBefore;
}

}  // namespace

const Bytes* HistoryState::find(const std::string& key) const {
    for (const HistoryPart& p : parts)
        if (p.key == key) return &p.data;
    return nullptr;
}

uint32_t HistoryState::hash() const {
    const uint64_t h = hash64();
    return uint32_t(h ^ h >> 32);
}

uint64_t HistoryState::hash64() const {
    uint64_t h = 14695981039346656037ull;
    const auto mix = [&h](uint64_t v) { h = (h ^ v) * 1099511628211ull, h ^= h >> 29; };
    for (const HistoryPart& p : parts) {
        for (char c : p.key) mix(uint8_t(c));
        mix(p.data.size() + 256);
        size_t i = 0;
        for (; i + 8 <= p.data.size(); i += 8) {
            uint64_t v = 0;
            for (size_t k = 0; k < 8; ++k) v |= uint64_t(p.data[i + k]) << (8 * k);
            mix(v);
        }
        for (; i < p.data.size(); ++i) mix(p.data[i]);
    }
    return h;
}

bool HistoryState::sameContent(const HistoryState& o) const {
    return std::equal(parts.begin(), parts.end(), o.parts.begin(), o.parts.end(),
                      [](const HistoryPart& a, const HistoryPart& b) { return a.key == b.key && a.data == b.data; });
}

// The parts that changed (a name, an Op, its bytes), then the parts' order when it changed.
Bytes historyChange(const HistoryState& from, const HistoryState& to) {
    Writer w, changes;
    uint64_t n = 0;
    for (const HistoryPart& p : from.parts)
        if (!to.find(p.key)) changes.text(p.key), changes.u8(uint8_t(Op::Gone)), ++n;
    for (const HistoryPart& p : to.parts) {
        const Bytes* was = from.find(p.key);
        if (was && *was == p.data) continue;
        changes.text(p.key), changes.u8(uint8_t(was ? Op::Changed : Op::New)), ++n;
        changes.data(was ? deltaOf(*was, p.data, shapeOf(p.key)) : p.data);
    }
    w.num(n), w.bytes(changes.b.data(), changes.b.size());
    const bool order = !std::equal(from.parts.begin(), from.parts.end(), to.parts.begin(), to.parts.end(),
                                   [](const HistoryPart& a, const HistoryPart& b) { return a.key == b.key && a.gap == b.gap; });
    w.u8(order);
    if (order) {
        w.num(to.parts.size());
        for (const HistoryPart& p : to.parts) w.text(p.key), w.num(p.gap);
    }
    return pack(w.b);
}

bool applyHistoryChange(HistoryState& state, const Bytes& change) {
    Bytes raw;
    if (!unpack(change, raw)) return false;
    Reader r(raw);
    const uint64_t n = r.num();
    size_t total = 0;  // (the state's bytes)
    for (const HistoryPart& p : state.parts) total += p.data.size();
    std::set<std::string> done;  // (a part changes once: a damaged change does not make the same one again and again)
    if (n > 2 * HistoryState::kMaxParts || total > kMaxState) return false;
    for (uint64_t k = 0; r.ok && k < n; ++k) {
        const std::string key = r.text();
        const Op op = Op(r.u8());
        if (!r.ok || !done.insert(key).second) return false;
        HistoryPart* p = partOf(state, key);
        if (op == Op::Gone) {
            if (!p) return false;
            total -= p->data.size();
            state.parts.erase(state.parts.begin() + (p - state.parts.data()));
            continue;
        }
        Bytes d = r.data();
        if (!r.ok) return false;
        if (op == Op::New && !p && state.parts.size() < HistoryState::kMaxParts && d.size() <= std::min(kMaxPart, kMaxState - total)) {
            total += d.size();
            state.parts.push_back({key, std::move(d), 0});
        } else if (op == Op::Changed && p) {
            Bytes made;
            total -= p->data.size();
            if (!applyDelta(p->data, d, made, std::min(kMaxPart, kMaxState - total))) return false;
            total += made.size();
            p->data = std::move(made);
        } else {
            return false;
        }
    }
    if (r.u8()) {
        HistoryState ordered;
        const uint64_t m = r.num();
        if (!r.ok || m != state.parts.size()) return false;
        for (uint64_t k = 0; k < m; ++k) {
            const std::string key = r.text();
            const uint32_t gap = uint32_t(r.num());
            HistoryPart* p = partOf(state, key);
            if (!r.ok || !p || partOf(ordered, key)) return false;
            ordered.parts.push_back({key, std::move(p->data), gap});
        }
        state = std::move(ordered);
    }
    return r.ok;
}

// Each step as its difference from the one before it (zigzag): tiles next to each other come at about the same time.
Bytes packHistorySteps(const std::vector<uint32_t>& steps) {
    Writer w;
    int64_t last = 0;
    for (uint32_t s : steps) {
        const int64_t d = int64_t(s) - last;
        w.num(uint64_t(d) << 1 ^ uint64_t(d >> 63));
        last = s;
    }
    return pack(w.b);
}

bool unpackHistorySteps(const Bytes& packed, std::vector<uint32_t>& steps) {
    steps.clear();
    Bytes raw;
    if (!unpack(packed, raw)) return false;
    Reader r(raw);
    uint64_t at = 0;
    while (!r.done()) {
        const uint64_t z = r.num();
        at += (z >> 1) ^ (~(z & 1) + 1);  // (wraps as the sum does: checked below)
        if (!r.ok || at > UINT32_MAX) return false;
        steps.push_back(uint32_t(at));
    }
    return r.ok;
}

Bytes packHistoryState(const HistoryState& state) {
    Writer w;
    writeState(w, state);
    return pack(w.b);
}

bool unpackHistoryState(const Bytes& packed, HistoryState& state) {
    Bytes raw;
    if (!unpack(packed, raw)) return false;
    Reader r(raw);
    return readState(r, state);
}

void MapHistory::changed() {
    static std::atomic<uint64_t> last{0};
    revision_ = ++last;
}

void MapHistory::start(HistoryState now) {
    entries_.clear(), count_ = 0, startLabel_.clear();
    tip_ = std::move(now), tailHash_ = tip_.hash();
    changed();
}

bool MapHistory::setLabel(size_t n, const std::string& text) {
    if (n > count_ || label(n) == text) return false;
    (n ? entries_[n - 1].label : startLabel_) = text;
    return true;
}

bool MapHistory::add(HistoryEntry e, HistoryState now) {
    if (now.sameContent(tip_)) return false;
    e.before = hashAt(count_);
    e.back = historyChange(now, tip_);
    entries_.resize(count_);
    entries_.push_back(std::move(e));
    count_ = entries_.size();
    tip_ = std::move(now), tailHash_ = tip_.hash();
    changed();
    return true;
}

void MapHistory::amend(HistoryState now) {
    if (now.sameContent(tip_)) return;
    entries_.resize(count_);
    if (count_) {
        HistoryState before = tip_;
        Bytes& back = entries_.back().back;
        if (applyHistoryChange(before, back)) back = historyChange(now, before);
    }
    tip_ = std::move(now), tailHash_ = tip_.hash();
    changed();
}

bool MapHistory::moveTo(size_t n, HistoryState now) {
    if (n > entries_.size() || now.hash() != hashAt(n)) return false;
    count_ = n, tip_ = std::move(now);
    changed();
    return true;
}

bool MapHistory::stateAt(size_t n, HistoryState& out, std::string& error, const HistoryState* from, size_t fromN) const {
    if (n > count_) return error = "The history has no such entry", false;
    size_t at = count_;
    if (from && fromN >= n && fromN <= count_) {
        if (from != &out) out = *from;
        at = fromN;
    } else {
        out = tip_;
    }
    for (; at > n; --at)
        if (!applyHistoryChange(out, entries_[at - 1].back)) return error = "The history is damaged at entry " + std::to_string(at), false;
    if (out.hash() != hashAt(n)) return error = "The history is damaged before entry " + std::to_string(n + 1), false;
    return true;
}

Bytes MapHistory::serialize() const {
    Writer head, seed, tip;
    head.u32(kMagic), head.u16(kVersion);
    Bytes out = std::move(head.b);
    FrameWriter frame(out);
    const auto chunk = [&](uint32_t tag, const Bytes& data) {
        Writer w;
        w.u32(tag), w.u32(uint32_t(data.size()));
        frame.put(w.b), frame.put(data);
    };
    seed.u64(mapSeed), seed.u32(seedDraws);
    chunk(kSeedChunk, seed.b);
    writeState(tip, tip_);
    chunk(kTipChunk, tip.b);
    if (!startLabel_.empty()) chunk(kStartChunk, Bytes(startLabel_.begin(), startLabel_.end()));
    for (size_t k = 0; k < count_; ++k) chunk(kEntryChunk, writeEntry(entries_[k]));
    frame.end();
    return out;
}

bool MapHistory::parse(const Bytes& data, MapHistory& out, std::string& error, bool* newer) {
    if (newer) *newer = false;
    out = {};
    Reader r(data);
    const uint32_t magic = r.u32();
    const uint16_t version = r.u16();
    if (!r.ok || magic != kMagic) return error = "The history is damaged", false;
    if (version > kVersion) {
        if (newer) *newer = true;
        return error = "The history is from a newer version of StarDraft", false;
    }
    if (version < kVersion) return error = "The history is damaged", false;
    FrameReader frame(r.p + r.i, r.n - r.i);
    bool hasTip = false;
    while (!frame.done()) {
        Bytes head, chunk;
        if (!frame.take(8, head)) return error = "The history is damaged", false;
        Reader h(head);
        const uint32_t tag = h.u32(), size = h.u32();
        if (size > kMaxState + (1u << 20) || !frame.take(size, chunk)) return error = "The history is damaged", false;
        bool ok = true;
        if (tag == kSeedChunk) {
            Reader x(chunk);
            out.mapSeed = x.u64(), out.seedDraws = x.u32(), ok = x.ok;
        } else if (tag == kTipChunk) {
            Reader x(chunk);
            ok = !hasTip && readState(x, out.tip_), hasTip = true;
        } else if (tag == kStartChunk) {
            out.startLabel_.assign(chunk.begin(), chunk.end());
        } else if (tag == kEntryChunk) {
            HistoryEntry e;
            ok = readEntry(chunk, e);
            out.entries_.push_back(std::move(e));
        }
        if (!ok) return error = "The history is damaged", false;
    }
    if (!hasTip) return error = "The history is damaged", false;
    out.count_ = out.entries_.size(), out.tailHash_ = out.tip_.hash();
    out.changed();
    return true;
}

}  // namespace stardraft
