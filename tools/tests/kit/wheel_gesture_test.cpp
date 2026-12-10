// The wheel's gesture (docs/spec/shell.md SHL-142, draw::wheelMayStep): a page scroll that brings a dropdown under the
// still pointer does not change the dropdown; a new gesture, a step before, or a move onto it lets the wheel step it.
#include <chrono>
#include <string>
#include <thread>
#include <vector>

#include "dropdown.h"
#include "scroll_view.h"
#include "kit_check.h"

using namespace stardraft;
using namespace stardraft::kit::test;
using draw::MouseEvent;
using draw::MouseKind;

namespace {

std::vector<kit::DropdownItem> values() {
    std::vector<kit::DropdownItem> v(3);
    v[0].label = L"Alpha", v[1].label = L"Beta", v[2].label = L"Gamma";
    return v;
}
void pause(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
// One wheel notch toward the user at (x, y), with no move before it (the pointer stays: the page moves under it).
bool wheelAt(FakeHost& host, int x, int y) {
    MouseEvent e;
    e.kind = MouseKind::Wheel, e.pt = {x, y}, e.wheel = -1;
    return host.router.mouse(e);
}

// A page (a scroll view), with a dropdown in it: the pointer at (50, 120) is on the dropdown, (50, 250) is not.
struct Page {
    draw::View root;
    FakeHost host{root};
    kit::ScrollView page;
    draw::View content;
    kit::Dropdown dd{values(), 0};
    Page() {
        root.add(page, {0, 0, 300, 300});
        content.setFrame({0, 0, 300, 300});  // (no room to scroll: the dropdown stays under the pointer)
        page.setContent(&content);
        content.add(dd, {10, 108, 210, 132});
    }
};

}  // namespace

// The wheel events of a page scroll, 100 ms apart: the page scrolls past the dropdown and its value stays; after a
// pause (a new gesture) a wheel steps it, and the next notches of that gesture step it too.
KIT_TEST(wheel_scroll_past_a_dropdown_leaves_it) {
    Page p;
    pause(700);
    wheelAt(p.host, 50, 250);  // the scroll starts on the page
    for (int k = 0; k < 3; ++k) {
        pause(100);
        wheelAt(p.host, 50, 120);  // (as if the scroll brought the dropdown under the still pointer)
        CHECK(p.dd.value() == 0);
    }
    pause(700);
    wheelAt(p.host, 50, 120);  // a new gesture on the dropdown
    CHECK(p.dd.value() == 1);
    pause(100);
    wheelAt(p.host, 50, 120);  // the same gesture: it steps on
    CHECK(p.dd.value() == 2);
    p.host.runTimers();
}

// A move onto the dropdown during a scroll: the next wheel steps it (the user moved to it). A move of a few pixels (the
// wheel's roll pushes the mouse) is not a move.
KIT_TEST(wheel_steps_a_dropdown_after_a_move_onto_it) {
    Page p;
    pause(700);
    wheelAt(p.host, 50, 250);
    pause(100);
    p.host.move(52, 249);  // (a few pixels)
    wheelAt(p.host, 50, 120);
    CHECK(p.dd.value() == 0);
    pause(100);
    p.host.move(60, 120);  // onto the dropdown
    wheelAt(p.host, 60, 120);
    CHECK(p.dd.value() == 1);
    p.host.runTimers();
}

// A sideways scroll never steps it.
KIT_TEST(wheel_sideways_does_not_step_a_dropdown) {
    Page p;
    pause(700);
    MouseEvent e;
    e.kind = MouseKind::Wheel, e.pt = {50, 120}, e.wheel = -1, e.horizontal = true;
    p.host.router.mouse(e);
    CHECK(p.dd.value() == 0);
    p.host.runTimers();
}
