#pragma once
// The game's list of sounds, rez\sfx.json (docs/spec/game-mods.md SCR-170): StarCraft: Remastered reads it in place of sfxdata.dat.
// A sound's number, which units.dat and iscript.bin use, is its place among all entries of "original", in the order of the file. The
// entries of "scr" (announcers) have names only. A mod's file is a whole list and takes the place of the game's.

#include <filesystem>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "stardraft/chk.h"

namespace stardraft {

class GameData;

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
    const std::set<std::string>& ids() const { return ids_; }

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

// The lists of a mod as the players of a language get them (stardraft/mod_languages.h; SCR-352, SCR-353): each language can have a whole
// list of its own. A save makes all files from the ones that the mod had when it opened, so with no change left they are as they were.
class ModSfxLists {
public:
    // False: `error`; the list that shows, or one that a change goes into, cannot be read.
    bool load(const GameData& game, const std::filesystem::path& folder, const std::string& language, std::string& error);
    const std::vector<SfxEntry>& sounds() const { return shown_.sounds(); }  // as opened
    const std::vector<SfxEntry>& forAll() const { return one_ ? all_.sounds() : shown_.sounds(); }  // those for all languages
    std::string newId(const std::string& file, std::set<std::string> more) const;
    // For one language, its own list gets the change, and new sounds go into all lists, because a sound's number is its place. For all languages, the
    // lists of the languages change where they had the same value. All files, or none and `error`.
    bool save(const GameData& game, const std::vector<SfxEntry>& want, std::string& error);

private:
    struct File {
        std::string place;
        std::optional<Bytes> opened, now;
        SfxList list;  // of `opened`
    };
    std::filesystem::path folder_;
    std::vector<File> files_;  // where a change goes, then the others
    SfxList shown_, all_;
    Bytes shownFile_, plainFile_;  // plainFile_: what a new list for all languages is made from
    bool one_ = false;
};

}  // namespace stardraft
