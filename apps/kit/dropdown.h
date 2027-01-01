#pragma once
// A dropdown (docs/dev/CONTROLS.md, "Dropdown"): a field with the value's icon and name, its number at the right and a
// chevron. A click, Alt+Down, Space or Enter opens the list under it (a popup window of up to 12 rows; the wheel
// scrolls it). Up and Down, and the mouse wheel over the closed field, step the value to the next or the previous item.
// A field without the focus steps by the wheel only when the pointer has rested on it and no page scroll goes on; else
// the page under it scrolls.

#include <chrono>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "view.h"

namespace stardraft::kit {

struct DropdownItem {
    std::wstring label;
    int icon = -1;    // a UI icon (apps/editor/res/ui_icons.h); -1: none
    int number = -1;  // shown at the right in dim (numberHidden: not shown, only typed); -1: none
    // A color square before the label, on the closed field (a player's color); kNone: none.
    draw::Color swatch = draw::kNone;
    // A picture before the label, in the list and on the closed field (a map tile); null: none.
    std::shared_ptr<draw::Bitmap> image;
    // A section heading in the list (dim, not an item to pick: the keys and the clicks pass it by; a search shows it
    // over its matches).
    bool heading = false;
    bool command = false;  // an item that does something (Another map...): a click or Enter in the list only, no step reaches it
    bool numberHidden = false;  // the number is not shown, only typed (an advanced pick: a byte's value)
};

class Dropdown : public draw::View {
public:
    Dropdown();  // out of line: the list it may own is incomplete here
    explicit Dropdown(std::vector<DropdownItem> items, int value = -1);
    ~Dropdown() override;

    // The value changed to index (by the list, the wheel or the keys). Not for setValue.
    std::function<void(int)> onChange;
    // The field opens a picker of its own instead of its list (a click, Alt+Down, Space or Enter calls `open`). The wheel and
    // Up and Down step every dropdown (SHL-142), so there is no way to set a picker alone: each of the three says what they do.
    // - The items are the picker's values: they step the items.
    void pickItems(std::function<void()> open) { open_ = std::move(open), by_ = nullptr, many_ = false; }
    // - The values are only in the picker, and the one item is the field's text: they call `step` (1: the next value, -1: the one before).
    void pickValues(std::function<void()> open, std::function<void(int)> step) { open_ = std::move(open), by_ = std::move(step), many_ = false; }
    // - The picker has check marks (more than one value, or what to add): there is no next value, so they do nothing.
    void pickMany(std::function<void()> open) { open_ = std::move(open), by_ = nullptr, many_ = true; }
    bool hasPicker() const { return bool(open_); }
    // Enter opens the list (the default). Off: a closed list passes Enter on, as a Windows combo box does in a dialog.
    bool enterOpens = true;
    // The open list has a search row: typing shows only the items whose name (or number) has each typed word (a long
    // list: the players' colors). Off: typing jumps to the next item that starts with it.
    bool searchable = false;
    // Set (with searchable): a value typed as its number. A search that is a whole number from 0 to numberMax, and that
    // is no item's number, gives a row of its own at the top (numberItem(n): its name and look). A pick of that row calls
    // onNumber(n), not onChange (a byte of the map that has no name in the list).
    std::function<void(int)> onNumber;
    std::function<DropdownItem(int)> numberItem;
    int numberMax = 255;
    // Set: how a typed text gives the number (a time in seconds: "2.5" is 2500); -1: it is none. By default a whole number.
    std::function<int(const std::wstring&)> numberOf;
    // The rows the open list shows at most (then it scrolls), and whether it stays in the window (the default: fewer
    // rows when the window has no room). Off: the list may go past a small window (a dialog's long list).
    int listRows = 12;
    bool listInWindow = true;

    // Replaces the items (the list closes; the value stays if it is still an item).
    void setItems(std::vector<DropdownItem> items);
    const std::vector<DropdownItem>& items() const { return items_; }
    // The index of the value (-1: none). Sets it without onChange.
    void setValue(int i);
    int value() const { return value_; }
    void setEnabled(bool e);
    bool enabled() const { return enabled_; }
    void setTip(std::wstring t) { tip_ = std::move(t); }
    // The dim text while there is no value (Mixed).
    void setPlaceholder(std::wstring t) { placeholder_ = std::move(t), invalidate(); }
    // The green Changed look (a value that differs from the saved one, as the program's pickers show it).
    void setChanged(bool on);
    bool changed() const { return changed_; }
    // A dim value: it is not the control's own (a page has it from the page before).
    void setDim(bool on) {
        if (dim_ != on) dim_ = on, invalidate();
    }
    bool listOpen() const { return listOpen_; }
    // The last onChange came from the list (a click or Enter on an item), not from Up, Down or the wheel.
    bool pickedFromList() const { return fromList_; }
    // Whether any dropdown's list is open (the page's keys go to its type-to-jump, as to a combo box's list).
    static bool anyListOpen();
    // Opens the list under the field (nothing when it is disabled or has no items).
    void openList();
    // Closes the list without a change.
    void closeList();

    void paint(draw::Canvas& c) override;
    bool mouse(const draw::MouseEvent& e) override;
    bool key(const draw::KeyEvent& e) override;
    draw::Cursor cursor(draw::Point) override { return enabled_ ? draw::Cursor::Hand : draw::Cursor::Arrow; }
    std::wstring tip(draw::Point) override { return tip_; }
    bool focusable() const override { return enabled_; }
    void focusChanged(bool) override { invalidate(); }
    // The mouse wheel over the closed field steps the value: every dropdown of the program (draw::WheelGesture).
    draw::Rect wheelTarget(draw::Point) override {
        return enabled_ && !listOpen_ && (by_ || (!items_.empty() && !many_)) ? draw::Rect{0, 0, width(), height()} : draw::Rect{};
    }

private:
    class List;
    void pick(int i);
    void pickNumber(int n);
    void step(int dir);
    void setOpen(bool on);

    std::vector<DropdownItem> items_;
    std::function<void()> open_;     // (pickItems, pickValues, pickMany)
    std::function<void(int)> by_;    // (pickValues)
    bool many_ = false;              // (pickMany)
    std::wstring tip_, placeholder_;
    int value_ = -1;
    bool enabled_ = true, listOpen_ = false, hover_ = false, justClosed_ = false, changed_ = false, fromList_ = false, dim_ = false;
    float wheelAcc_ = 0;
    // Lets go of the list (the host forgets it) and drops the host: a closed list keeps no host, so nothing touches a
    // host that is gone (a page's window goes before its views). The list is deleted by a timer on the host: its own
    // event may be the one running.
    void retireList();

    std::unique_ptr<List> list_;  // the list made for the open list (retired when it closes)
    // The host that shows the list while it is open. A host goes when its window goes; a closed list does not use it.
    draw::Host* listHost_ = nullptr;
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);  // what the list's callbacks check
};

}  // namespace stardraft::kit
