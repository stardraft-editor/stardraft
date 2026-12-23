// Sprite properties (Sprites mode: right-click a sprite > Properties; portable, core.inc): the THG2 entry's fields that
// can change: the owner (its player color), the place (X and Y in pixels) and Disabled. With several sprites selected,
// the owner and Disabled go to all of them and the place only to the clicked one when it is the only one. One undo
// step (Editor::updateSprites). The sprite's type stays: right-click > Replace with changes it.

// What Disabled (THG2 flag 0x8000) does in the game (checked in the game, 2026-12-23): nothing to a plain sprite (DrawAsSprite); a
// unit's sprite is made disabled. The game plays animation 15 (almost built) of the unit then, without a look whether its
// script has it: more than 100 of the 228 unit types stop the game when the map starts (the game test tool; not checked in Remastered).
inline bool disabledCanStopGame(Editor& ed, int unitType) {
    return unitType >= 0 && !(unitType >= 203 && unitType <= 213) && !ed.unitSprites().animOffset(ed.unitSprites().imageFor(uint16_t(unitType)), 15);
}
// The map's sprites that can do that (Tools > Check map).
inline std::vector<int> spritesThatStopGame(Editor& ed) {
    std::vector<int> out;
    for (size_t i = 0; i < ed.sprites().size(); ++i)
        if (const MapSprite& s = ed.sprites()[i]; (s.flags & SpriteFlag::Disabled) && !(s.flags & SpriteFlag::DrawAsSprite) && disabledCanStopGame(ed, s.id)) out.push_back(int(i));
    return out;
}
// `unitType` -1: a plain sprite.
inline std::wstring spriteDisabledTip(int unitType) {
    if (unitType < 0) return tr(L"The game ignores this on a plain sprite (THG2 flag 0x8000)");
    if (unitType >= 205 && unitType <= 208) return tr(L"A disabled door is open. Triggers change it with Set doodad state.");
    if (unitType >= 203 && unitType <= 213) return tr(L"A disabled trap stays hidden and never attacks. An enabled one comes out when an enemy is near. Triggers change it with Set doodad state.");
    if (Editor* ed = appState().ed.get(); ed && disabledCanStopGame(*ed, unitType)) return tr(L"The game can stop when the map starts: this unit has no animation for Disabled");
    return tr(L"A disabled unit cannot move or attack, and units walk through it");
}

constexpr int kSpritePropsOk = 1, kSpritePropsCancel = 2;

class SpritePropsView final : public stardraft::kit::Form {
public:
    SpritePropsView(const Editor& ed, const MapSprite& s, int count) : was_(s), count_(count) {
        const bool unitSprite = !(s.flags & SpriteFlag::DrawAsSprite);
        name_.setText((unitSprite ? unitDisplayName(s.id) : entryName("sprites", s.id)) + L"  #" + std::to_wstring(s.id) +
                      (count > 1 ? L"  (" + std::to_wstring(count) + tr(L" selected") + L")" : std::wstring()));
        std::vector<stardraft::kit::DropdownItem> owners;
        for (int p = 0; p < 12; ++p) owners.push_back({tr(L"Player ") + std::to_wstring(p + 1)});
        (void)ed;
        owner_.setItems(std::move(owners));
        owner_.setValue(std::min<int>(s.owner, 11));
        for (auto* f : {&x_, &y_}) f->setFilter([](wchar_t c) { return c >= L'0' && c <= L'9'; }), f->setMaxLength(5), f->setAlignRight(true);
        x_.setText(std::to_wstring(s.x)), y_.setText(std::to_wstring(s.y));
        const bool place = count == 1;
        x_.setReadOnly(!place), y_.setReadOnly(!place);
        disabled_.setLabel(tr(L"Disabled"));
        disabled_.setTip(spriteDisabledTip(unitSprite ? int(s.id) : -1));
        disabled_.setOn((s.flags & SpriteFlag::Disabled) != 0);
        addRow(tr(L"Sprite"), name_);
        addRow(tr(L"Owner"), owner_);
        addRow(tr(L"X (pixels)"), x_, place ? stardraft::kit::RowMark::Normal : stardraft::kit::RowMark::Disabled);
        addRow(tr(L"Y (pixels)"), y_, place ? stardraft::kit::RowMark::Normal : stardraft::kit::RowMark::Disabled);
        if (unitSprite || disabled_.on()) addRow(L"", disabled_);  // (a plain sprite: only to take it away)
    }
    // The values to put in: the owner and Disabled for all, the place for the only one (unchanged fields stay).
    MapSprite apply(MapSprite s, bool place) const {
        if (owner_.value() >= 0 && owner_.value() != std::min<int>(was_.owner, 11)) s.owner = uint8_t(owner_.value());
        if (disabled_.on() != ((was_.flags & SpriteFlag::Disabled) != 0))
            s.flags = uint16_t(disabled_.on() ? s.flags | SpriteFlag::Disabled : s.flags & ~SpriteFlag::Disabled);
        if (place) {  // (an empty field: the place stays)
            if (!x_.text().empty()) s.x = uint16_t(std::clamp(std::wcstol(x_.text().c_str(), nullptr, 10), 0L, 65535L));
            if (!y_.text().empty()) s.y = uint16_t(std::clamp(std::wcstol(y_.text().c_str(), nullptr, 10), 0L, 65535L));
        }
        return s;
    }

private:
    MapSprite was_;
    int count_ = 1;
    stardraft::kit::Label name_;
    stardraft::kit::Dropdown owner_;
    stardraft::kit::TextField x_, y_;
    stardraft::kit::CheckBox disabled_;
};

// The dialog for the sprites `indices` (the clicked one first): their new values, one undo step. False: canceled or
// nothing changed.
inline bool spritePropsRun(draw::View& from, Editor& ed, const std::vector<int>& indices) {
    if (indices.empty() || indices.front() < 0 || indices.front() >= int(ed.sprites().size())) return false;
    SpritePropsView view(ed, ed.sprites()[size_t(indices.front())], int(indices.size()));
    stardraft::kit::Dialog dlg;
    dlg.setContent(view);
    dlg.setButtons({{tr(L"OK"), kSpritePropsOk, true}, {tr(L"Cancel"), kSpritePropsCancel, false, true}});
    view.setSize(scale(420), scale(10));
    if (dlg.run(from, tr(L"Sprite properties"), {scale(460), scale(300)}) != kSpritePropsOk) return false;
    std::vector<std::pair<int, MapSprite>> changes;
    for (int i : indices)
        if (i >= 0 && i < int(ed.sprites().size()))
            changes.push_back({i, view.apply(ed.sprites()[size_t(i)], indices.size() == 1)});
    return ed.updateSprites(changes) > 0;
}
