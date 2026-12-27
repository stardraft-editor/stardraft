#pragma once
// A story text of the game's campaigns (rez\est*.txt, rez\epilog*.txt; docs/spec/game-mods.md SCR-200): the pages that the player sees
// before a mission or at the end of a campaign. A page has commands, one on a line in </...>, then its text, and ends with </PAGE>.
// The commands are the ones that the game's program has: BACKGROUND, FONTCOLOR, FADESPEED, DISPLAYTIME, VIDEO, VIDEOAUTOPROCEED, SOUND,
// PAGE, and for the place of the text SCREENLEFT, SCREENRIGHT, SCREENTOP, SCREENBOTTOM, SCREENCENTER, SCREENLOWERLEFT, TEXTBOX.
// All others (COMMENT is one of the game's own files) stay as they are. A change writes only its own lines.

#include <array>
#include <string>
#include <vector>

#include "stardraft/chk.h"

namespace stardraft {

enum class StoryPart { Picture, Font, Time, Fade, Place, Sound };  // (Picture: BACKGROUND, VIDEO or VIDEOAUTOPROCEED)
constexpr int kStoryParts = 6;

struct StorySetting {
    std::string name, value;  // the command, and what it has: "BACKGROUND", "glue\palta\terrana.pcx" (empty name: none)
    bool own = false;         // the page has the command; else it is the one of a page before
    bool operator==(const StorySetting& o) const { return name == o.name && value == o.value; }
};

class MissionStory {
public:
    static constexpr const char* kBlack = "glue\\palpa\\Blank.pcx";  // the picture and the font colors that the game's program has of its own
    static constexpr const char* kFont = "glue\\palpa\\tfont.pcx";

    MissionStory() = default;
    explicit MissionStory(Bytes file) : b_(std::move(file)) { parse(); }
    const Bytes& bytes() const { return b_; }
    size_t pages() const { return pages_.size(); }
    std::string text(size_t page) const;                    // lines by \n, as UTF-8 (a page of the file can be in an old code page)
    StorySetting setting(size_t page, StoryPart part) const;
    std::vector<std::string> others(size_t page) const;     // the commands that are not known, but for COMMENT, as they are in the file

    // Each change: false with `error`, and nothing changed. The other pages keep what they show.
    bool setText(size_t page, const std::string& text, std::string& error);
    bool set(size_t page, StoryPart part, const std::string& name, const std::string& value, std::string& error);
    bool clearSound(size_t page, std::string& error);
    bool add(size_t after, std::string& error);             // an empty page with the look of the one before it
    bool duplicate(size_t page, std::string& error);
    // A page as a text of its own, with all that it has from the pages before it, and the pages of such a text after `after`. (Copy and paste.)
    std::string copy(size_t page) const;
    bool paste(size_t after, const std::string& pages, std::string& error);
    bool remove(size_t page, std::string& error);           // (not the only one)
    bool move(size_t page, size_t to, std::string& error);

    // The page of this text that is `page` of `was`, after another program changed the file: the one that shows the same. npos: none, or not sure.
    static constexpr size_t npos = size_t(-1);
    size_t find(const MissionStory& was, size_t page) const;

    static bool textFits(const std::string& text, std::string& error);  // UTF-8, and no line that is a command

private:
    struct Command {
        std::string name;             // in upper case; empty: not a whole command
        std::string value;
        size_t from = 0, to = 0;      // the line, with its end
        size_t valueFrom = 0, valueTo = 0;
        size_t open = 0, close = 0;   // the "<", and the place after the ">"
    };
    struct Page {
        size_t from = 0, to = 0;      // (the comment at the top of the file is not in the first one)
        size_t textFrom = 0, textTo = 0;
        std::vector<Command> commands;
    };
    using Look = std::array<StorySetting, 5>;  // (a sound is of its page only)
    void parse();
    std::string eol() const;
    const Command* own(size_t page, StoryPart part) const;
    Look look(size_t page) const;
    void put(size_t page, StoryPart part, const StorySetting& s);
    void insertAt(size_t at, const std::string& text);
    void keep(const std::vector<Look>& looks);
    Bytes b_;
    std::vector<Page> pages_;
};

}  // namespace stardraft
