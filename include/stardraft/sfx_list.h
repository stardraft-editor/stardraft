#pragma once
// The game's list of sounds, rez\sfx.json (docs/spec/game-mods.md SCR-170): StarCraft: Remastered reads it in place of sfxdata.dat.
// A sound's number, which units.dat and iscript.bin use, is its place among all entries of "original", in the order of the file. The
// entries of "scr" (announcers) have names only. A mod's file is a whole list and takes the place of the game's.

#include <set>
#include <string>
#include <vector>

#include "stardraft/chk.h"

namespace stardraft {

struct SfxEntry {
    std::string file;  // under sound\, with / between the folders; "(null)": none
    std::string id;    // "SND_NONE": no other sound of the file has it
    int priority = 0, lengthAdjust = 0, minVolume = 0;
    bool preload = false, unitSpeech = false, oneAtATime = false, neverPreempt = false;
    // The Flags of sfxdata.dat.
    static constexpr uint32_t kFlags = 0x33;
    uint32_t flags() const { return uint32_t(preload) | uint32_t(unitSpeech) << 1 | uint32_t(oneAtATime) << 4 | uint32_t(neverPreempt) << 5; }
    void setFlags(uint32_t f) { preload = f & 1, unitSpeech = f & 2, oneAtATime = f & 0x10, neverPreempt = f & 0x20; }
    bool operator==(const SfxEntry&) const = default;
};

class SfxList {
public:
    // False: `error`, and the list is empty.
    bool read(const Bytes& file, std::string& error);
    const std::vector<SfxEntry>& sounds() const { return sounds_; }  // by number
    // The file with `want` in place of its sounds: a changed value changes its own characters only, and the sounds after the last one are
    // new entries behind it. False: fewer sounds than the file has, or no sound at all.
    bool write(const std::vector<SfxEntry>& want, Bytes& out, std::string& error) const;
    // An ID for a new sound that no entry has, also not in `more`.
    std::string newId(const std::string& file, const std::set<std::string>& more = {}) const;

private:
    struct Span {
        size_t at = 0, end = 0;  // (end 0: the entry does not have the key)
        bool quoted = false;
    };
    static constexpr int kKeys = 9;
    struct Place {
        size_t at = 0, end = 0;  // the entry's { and after its }
        Span value[kKeys];
    };
    std::string text_;
    std::vector<SfxEntry> sounds_;
    std::vector<Place> places_;
    std::set<std::string> ids_;  // of the whole file
};

}  // namespace stardraft
