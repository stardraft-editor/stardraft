#pragma once

// The classic triggers as text, in the syntax of SCMDraft 2's text trigger editor (and Chkdraft's TrigEdit++, which
// reads and writes the same syntax):
//
//   Trigger("Player 1","Player 2"){
//   Conditions:
//   	Bring("Player 1", "Terran Marine", "Base", At least, 10);
//
//   Actions:
//   	Display Text Message(Always Display, "Hello\x04 world");
//   ;	Preserve Trigger();
//   }
//
//   //-----------------------------------------------------------------//
//
// The values of each condition and action come in SCMDraft's order (it is not the order of the game's sentence). A ";"
// before a condition or action turns it off. "Flags:" with 32 binary digits sets the trigger's flags (written only when
// they are not 0). "Memory(address, ...)" and "Set Memory(...)" are Deaths and Set Deaths on an address (EUD);
// "Custom(...)" holds every field of a condition or action of a type that the game does not have.
// Reading is as lenient as SCMDraft: names and words in any case, spaces and line breaks anywhere outside the quotes,
// "//" comments, and a number in place of a name. docs/spec/triggers.md (Classic triggers as text) has the rules.
//
// The other syntax is TrigEditPlus's (ClassicTextSyntax::TrigEditPlus):
//
//   Trigger { -- a comment
//   	players = {P1, P2},
//   	conditions = {
//   		Bring(P1, AtLeast, 10, "Terran Marine", "Base");
//   	},
//   	actions = {
//   		DisplayText("Hello\x04 world", 4);
//   		Disabled(PreserveTrigger());
//   	},
//   }
//
// It is a Lua script there; here only the triggers with their values are read, no code. MemoryX, SetMemoryX, DeathsX and
// SetDeathsX (a mask as the last value) are ours: that syntax has no masks.

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "stardraft/classic_triggers.h"

namespace stardraft {

class StringTable;

enum class ClassicTextSyntax { TrigEdit, TrigEditPlus };

// The names that the text uses for the map's things. An empty name: the default ("Switch3", "Force 1", the location's
// number).
struct ClassicTextNames {
    std::vector<std::string> locations;  // [n]: location n (1-based; [0] is not used). Anywhere (64) is "Anywhere".
    std::vector<std::string> switches;   // [s]: switch s (0-255)
    std::vector<std::string> forces;     // [f]: force f (0-3)
    std::map<uint32_t, std::string> newUnits;  // names that data changes give to units: read after `units`, so those keep their unit
    std::vector<std::string> units;      // [u]: more names that a unit may have in the text (the map's own names; a mod's)
    std::vector<ClassicAiScript> ai;     // the AI scripts (their names are read too; the text writes the four letters)
    ClassicTextSyntax syntax = ClassicTextSyntax::TrigEdit;
    // TrigEditPlus: the map's unit properties, which the text of Create unit with properties has as { hitpoint = 50 }, and
    // the numbers of them that its triggers use. Without them the text has the number.
    UnitPropSlots props;
    std::set<uint32_t> propsInUse;
};

// The text of these triggers. The texts and sounds are the strings' bytes; a string that is not UTF-8 has its other
// bytes as \xHH, so the text is UTF-8 and reads back to the same bytes.
std::string classicTriggersToText(const std::vector<ClassicTrigger>& triggers, const StringTable& strings, const ClassicTextNames& names);

struct ClassicTextError {
    int line = 0;  // 1-based line of the text (0: none)
    std::string message;
};
// The triggers of a text (all of them: the text holds the map's whole list). The texts and sounds become strings of
// `strings` (classicStringId: a string with the same text is used again). False with the first error: nothing is set.
// `props` (optional): names.props with the sets of unit properties that the text added.
bool classicTriggersFromText(const std::string& text, StringTable& strings, const ClassicTextNames& names,
                             std::vector<ClassicTrigger>& out, ClassicTextError& error, UnitPropSlots* props = nullptr);

// The syntax of a text, by its first trigger; none: it has no trigger that says it.
std::optional<ClassicTextSyntax> classicTextSyntaxOf(const std::string& text);

// The text keeps some bytes that it does not show (a flag that the text has no word for, a field that a type does not
// use). After a read, a trigger whose text is the same as the one of `before` at the same place takes that trigger's
// bytes, and in a changed trigger each condition and action whose line is the same does: an unchanged text changes
// nothing. `strings`: the table after the read, as names.props is; `propsBefore`: the unit properties before it.
void classicKeepUnchanged(std::vector<ClassicTrigger>& read, const std::vector<ClassicTrigger>& before, const StringTable& strings,
                          const ClassicTextNames& names, const UnitPropSlots* propsBefore = nullptr);

}  // namespace stardraft
