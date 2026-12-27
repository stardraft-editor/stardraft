#pragma once
// The game's own screens: the main menu, the briefing rooms, the menus and panels of a match (docs/dev/ui-screens.md).
// UiScreen is what a screen has, and the ui... functions change it. It knows no file format. UiScreenFile is the file of
// StarCraft: Remastered, `rez\*.ui.json`: write() puts the differences between the file and a UiScreen into the file's
// text, and the rest of it stays byte for byte. (1.16.1's .bin dialogs have the same controls and flags: a reader and a
// writer for them can use the same UiScreen.)

#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "stardraft/chk.h"

namespace stardraft {

struct UiRect {
    int x = 0, y = 0, w = 0, h = 0;
    bool operator==(const UiRect&) const = default;
};

enum class UiKind {
    Button, DefaultButton, Radio, Checkbox, TextLeft, TextCenter, TextRight, List, DropDown, ScrollBar, Edit,
    Picture,
    ArtButton,                       // a button made of its parts, which are the next three; with no parts, a plain one
    TextArea, ClickArea, Animation,  // parts of an ArtButton: their places are from its top left corner
    Web, Other,
};
const char* uiKindTitle(UiKind kind);
bool uiKindIsPart(UiKind kind);

struct UiProperty {  // one that StarDraft does not know, as the file has it
    std::string name, value;
    bool operator==(const UiProperty&) const = default;
};
struct UiControl {
    int key = 0;                     // its number in the UiScreen, which no change gives to another control (not the game's: `id`)
    std::string type;                // the format's word ("PUSHBUTTON")
    std::string content;             // the key of its text, or its picture, video or web page (uiContentIsFile)
    int id = 0;                      // the game's code finds it by this; -1: nothing does
    UiRect rect;                     // 640 x 480 to a screen, in the dialog's; a video has the size of its file, and 0 here
    std::vector<std::string> flags;  // "WS_VISIBLE", ...
    std::vector<UiProperty> other;
    std::vector<UiControl> parts;
    int source = -1;                 // the control of the file that it was, or is a copy of (UiScreenFile's own)
    UiKind kind() const;
    bool has(const std::string& flag) const;
    bool operator==(const UiControl&) const = default;
};
// What the mod's own control with an ID of the game's (uiSetRole) stands for. The file of the screen does not say it: uiStandInsRead.
struct UiStandIn {
    std::optional<int> own;                          // the ID that the control had before. nullopt: not known
    std::optional<UiControl> game;                   // the game's control as the mod had it. nullopt: it was not in the screen
    std::vector<std::pair<int, std::string>> under;  // the controls under that one, the nearest first: their IDs (a stand-in: its own) and contents. Those that other ones replaced too
    bool operator==(const UiStandIn&) const = default;
};
struct UiScreen {
    std::string name;
    UiRect rect;
    std::vector<std::string> style;
    std::vector<UiProperty> other;
    std::vector<UiControl> controls;  // the last one is on top
    int lastKey = 0;
    std::map<int, UiStandIn> standIns;  // by the ID of the control
    bool operator==(const UiScreen&) const = default;
};

UiControl* uiFind(UiScreen& screen, int key);
const UiControl* uiFind(const UiScreen& screen, int key);

// The changes. False: `error`, and the screen is as it was.
bool uiSetRect(UiScreen& screen, int key, const UiRect& rect, std::string& error);
bool uiSetText(UiScreen& screen, int key, const std::string& content, std::string& error);  // the key of the text (UiTexts has the text)
bool uiSetFile(UiScreen& screen, int key, const std::string& file, std::string& error);     // the picture, video or web page
bool uiSetId(UiScreen& screen, int key, int id, std::string& error);  // not one that another control has (-1: any number of them)
// Below 0, and not one that `game` has: buttons on many of its screens have -2 and -3.
int uiFreeId(const UiScreen& screen, const UiScreen* game = nullptr);
bool uiSetType(UiScreen& screen, int key, const std::string& type, std::string& error);
bool uiSetFlag(UiScreen& screen, int key, const std::string& flag, bool on, std::string& error);
bool uiSetVisible(UiScreen& screen, int key, bool visible, std::string& error);
// A property that StarDraft does not know, or a new one: `value` is a value of the format (JSON: 12, "text", true).
bool uiSetOther(UiScreen& screen, int key, const std::string& name, const std::string& value, std::string& error);
// A new control on top, or a new part of the control `parent`: its key, or 0. It gets an id that no other control has.
int uiAdd(UiScreen& screen, UiKind kind, const UiRect& rect, std::string& error, int parent = 0);
int uiCopy(UiScreen& screen, int key, std::string& error);  // after the control: its key, or 0
bool uiDelete(UiScreen& screen, int key, std::string& error);
bool uiOrder(UiScreen& screen, int key, int by, std::string& error);  // -1: one place to the back, 1: to the front; it stops at the end

// The game's own controls. The game crashes when a screen opens without one of them, so a control of the game is hidden, never deleted, and
// it leaves the file only when another control has its ID. `game`: the game's own file of the screen (no controls: nothing is known).
// The one that `control` of `screen` is: its ID, type and content. nullptr: the mod's own (UiScreen::standIns too).
const UiControl* uiGameControl(const UiScreen& screen, const UiScreen& game, const UiControl& control);
std::vector<const UiControl*> uiMissing(const UiScreen& screen, const UiScreen& game);  // those with an ID above 0 that no control of `screen` has
// A copy of the game's control `control` (as it is in `game`, or as the mod had it) at its place among the game's others: its key, or 0.
int uiPutBack(UiScreen& screen, const UiScreen& game, const UiControl& control, std::string& error);
// The mod's own control `key` gets the ID `id`. The game's control that has it leaves the screen, and the one of the ID before comes back
// at its place, as the mod had it (UiScreen::standIns, else the game's).
bool uiSetRole(UiScreen& screen, const UiScreen& game, int key, int id, std::string& error);
bool uiRemove(UiScreen& screen, const UiScreen& game, int key, std::string& error);  // the mod's own control goes, and what it stood for comes back
// UiScreen::standIns in a text (JSON) with those of a mod's other screens, and of versions before: `place` is the screen's file, `mark` says
// which version of it (uiFileMark; "": the mod has none). Read takes the version's; for a version that is not known (another program changed
// the file) the last ones that were written. It takes only what fits the controls of `screen` as they are. Write adds the versions in their
// order, the one of now last, and gives the new text, "" when no version has any. It keeps the last versions only (kUiVersions).
struct UiVersion {
    std::string mark;
    const UiScreen* screen;
};
inline constexpr size_t kUiVersions = 4;  // (Previous version and Reset screen reach the one of now and the two before it; "" is one too)
std::string uiFileMark(const Bytes& file);
void uiStandInsRead(const std::string& text, const std::string& place, const std::string& mark, const UiScreen& game, UiScreen& screen);
std::string uiStandInsWrite(const std::string& text, const std::string& place, const std::vector<UiVersion>& versions);
bool uiPartStays(const UiScreen& screen, const UiScreen& game, int key);  // without the part, a button with an ID of the game's would have fewer than the game's

// What the game's own screens never have: words that are not in its list of types and flags, an id twice, a part in the wrong place.
struct UiProblem {
    int key = 0;  // 0: the screen
    std::string text;
};
std::vector<UiProblem> uiCheck(const UiScreen& screen);
const std::vector<std::string>& uiTypeNames();
const std::vector<std::string>& uiFlagNames();

bool uiContentIsFile(UiKind kind);
// The first letter of a button's text is its key, which the button does not show (flag WS_HOTKEY; WS_HOTVKEY: a key's number). 0: none.
unsigned char uiHotkey(const UiControl& control, const std::string& text);

class UiScreenFile {
public:
    bool read(const Bytes& file, UiScreen& out, std::string& error);
    // `screen`: the one that read() gave, with changes. (Not another file's: its controls do not say what they were here.)
    bool write(const UiScreen& screen, Bytes& out, std::string& error) const;

private:
    std::string text_;
};

// The texts of the screens, by their keys: rez\RC3.json. A mod's file needs only the keys that it changes. Control characters
// are themselves here (colors 1 to 31, \n), not the escapes of the file.
class UiTexts {
public:
    bool read(const Bytes& file, std::string& error);
    const std::string* find(const std::string& key) const;  // nullptr: no such key
    void set(const std::string& key, const std::string& text);
    void erase(const std::string& key);  // (its entry leaves the file)
    bool write(Bytes& out, std::string& error) const;  // with no file read: a new one
    const std::map<std::string, std::string>& all() const { return texts_; }
    const std::vector<std::string>& keys() const { return order_; }  // as the file has them, then the new ones

private:
    std::string source_;
    std::map<std::string, std::string> texts_, loaded_;
    std::map<std::string, std::pair<size_t, size_t>> at_;  // a text's place in the file
    std::vector<std::string> order_;
};

// rez\flc.json: where HD shows each animation, by its name in small letters, from the corner of its button and in the screen's units.
bool uiAnimationPlaces(const Bytes& file, std::map<std::string, UiRect>& out, std::string& error);

// The screens that mods change most, the most used first.
struct UiScreenName {
    const char* file;   // the name for a mod, "rez\\gluMain.ui.json"; the game's is SD\ and that, and in each language's folder
    const char* title;
    const char* group;  // "Menus", "Campaign", "Match", "Dialogs"
};
const std::vector<UiScreenName>& uiKeyScreens();

}  // namespace stardraft
