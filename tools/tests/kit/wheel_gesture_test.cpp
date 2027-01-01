// The wheel's gesture (docs/spec/shell.md SHL-142, draw::wheelMayStep): a page scroll that brings a dropdown under the
// still pointer does not change the dropdown; a new gesture, a step before, or a move onto it lets the wheel step it.
#include <chrono>
#include <functional>
#include <memory>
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

// A page (a scroll view with a content taller than it: `tall`, or one that fits), with a dropdown in it. The content's top
// 300 px have the dropdown at (50, 120); (50, 250) is not on it.
struct Page {
    draw::View root;
    FakeHost host{root};
    kit::ScrollView page;
    draw::View content;
    kit::Dropdown dd{values(), 0};
    explicit Page(bool tall = true) {
        root.attach(&host);
        root.setFrame({0, 0, 300, 300});
        root.add(page, {0, 0, 300, 300});
        content.setFrame({0, 0, 300, tall ? 3000 : 300});
        page.setContent(&content);
        content.add(dd, {10, 108, 210, 132});
    }
    bool armed() const { return draw::wheelGesture().armed && draw::wheelGesture().view == &dd; }
    void put(int y) { dd.setFrame({10, y, 210, y + 24}); }  // (as if the page had scrolled the dropdown there)
};

}  // namespace

// A scroll of the page past the dropdown leaves it, also after a pause with the pointer still (the user reads, then scrolls
// on: #226). A move onto it and a rest: it has the ring, and the wheel steps it, and goes on to.
KIT_TEST(wheel_scroll_past_a_dropdown_leaves_it) {
    Page p;
    p.host.move(50, 250);
    pause(300);
    CHECK(wheelAt(p.host, 50, 250));  // the scroll starts on the page
    const int from = p.page.offsetY();
    CHECK(from > 0);
    for (int k = 0; k < 3; ++k) {
        pause(100);
        p.put(p.page.offsetY() + 238);  // the scroll brought the dropdown under the still pointer
        wheelAt(p.host, 50, 250);
        CHECK(p.dd.value() == 0);
    }
    CHECK(p.page.offsetY() > from);
    pause(700);
    p.put(p.page.offsetY() + 238);
    CHECK(!p.armed());
    wheelAt(p.host, 50, 250);  // a pause, then the scroll goes on: the pointer did not move onto it
    CHECK(p.dd.value() == 0);
    p.put(p.page.offsetY() + 238);
    p.host.move(70, 250);  // onto the dropdown, and a rest
    CHECK(!p.armed());
    pause(280);
    p.host.runTimers();  // (the ring shows with no event)
    CHECK(p.armed());
    wheelAt(p.host, 70, 250);
    CHECK(p.dd.value() == 1);
    p.host.move(110, 252);  // a move on it: it stays armed
    CHECK(p.armed());
    wheelAt(p.host, 110, 252);
    CHECK(p.dd.value() == 2);
    p.host.move(110, 200);  // off it: the wheel is the page's
    CHECK(!p.armed());
    const int before = p.page.offsetY();
    wheelAt(p.host, 110, 200);
    CHECK(p.dd.value() == 2 && p.page.offsetY() > before);
    p.host.runTimers();
}

// On a page that scrolls, a move onto the dropdown without a rest is not enough; a move of a few pixels (the wheel's roll
// pushes the mouse) is no move.
KIT_TEST(wheel_needs_a_rest_on_a_page_that_scrolls) {
    Page p;
    p.host.move(50, 250);
    pause(300);
    wheelAt(p.host, 50, 250);
    p.put(p.page.offsetY() + 238);
    p.host.move(52, 249);  // (a few pixels)
    pause(300);
    wheelAt(p.host, 52, 249);
    CHECK(p.dd.value() == 0);
    p.put(p.page.offsetY() + 238);
    p.host.move(90, 250);  // onto it, no rest
    wheelAt(p.host, 90, 250);
    CHECK(p.dd.value() == 0);
    p.host.runTimers();
}

// Where nothing scrolls, the dropdown is armed as soon as the pointer is on it; but not for a wheel that turned already
// over another place.
KIT_TEST(wheel_steps_at_once_where_nothing_scrolls) {
    Page p(false);
    pause(300);
    p.host.move(60, 120);
    CHECK(p.armed());
    wheelAt(p.host, 60, 120);
    CHECK(p.dd.value() == 1);
    p.host.move(60, 250);
    CHECK(!p.armed());
    p.dd.setValue(0);
    pause(300);
    wheelAt(p.host, 60, 250);  // (it turns over another place)
    p.host.move(60, 120);
    CHECK(!p.armed());
    wheelAt(p.host, 60, 120);
    CHECK(p.dd.value() == 0);
    pause(280);
    p.host.runTimers();
    CHECK(p.armed());
    wheelAt(p.host, 60, 120);
    CHECK(p.dd.value() == 1);
}

// A disabled dropdown takes no wheel and gets no ring. One with a picker of its own (pickItems) steps its items as every
// other one, but not when the picker has check marks (pickMany).
KIT_TEST(wheel_only_on_a_dropdown_that_steps) {
    Page p(false);
    pause(300);
    p.dd.setEnabled(false);
    p.host.move(60, 120);
    CHECK(!p.armed() && !wheelAt(p.host, 60, 120));
    pause(300);  // (the wheel stopped)
    p.dd.setEnabled(true);
    p.dd.pickItems([] {});
    p.host.move(61, 121);
    CHECK(p.armed() && wheelAt(p.host, 61, 121));
    CHECK(p.dd.value() == 1);
    p.dd.setValue(0), p.dd.pickMany([] {});
    pause(300);
    p.host.move(62, 120);
    CHECK(!p.armed() && !wheelAt(p.host, 62, 120));
    CHECK(p.dd.value() == 0);
}

// An item that does something (Another map...) is not a step: the wheel and the keys stop before it.
KIT_TEST(wheel_stops_before_a_command_item) {
    Page p(false);
    pause(300);
    std::vector<kit::DropdownItem> v = values();
    v[2].command = true;
    p.dd.setItems(v), p.dd.setValue(0);
    p.host.move(60, 120);
    for (int k = 0; k < 4; ++k) wheelAt(p.host, 60, 120);
    CHECK(p.dd.value() == 1);
}

// A field whose values are only in its own picker, with one item for its text: the wheel and the keys ask for the next value.
KIT_TEST(wheel_steps_a_field_with_its_own_picker) {
    Page p(false);
    pause(300);
    int steps = 0;
    p.dd.setItems({values()[0]}), p.dd.setValue(0);
    p.dd.pickValues([] {}, [&](int by) { steps += by; });
    p.host.move(61, 120);
    for (int k = 0; k < 2; ++k) wheelAt(p.host, 61, 120);
    CHECK(steps == 2 && p.dd.value() == 0);
}

// Another dropdown is not armed by the steps of the first one: on a page that scrolls it needs its own rest.
KIT_TEST(wheel_steps_do_not_go_on_in_another_dropdown) {
    Page p;
    kit::Dropdown other{values(), 0};
    p.content.add(other, {10, 208, 210, 232});
    p.host.move(60, 120);
    pause(280);
    p.host.runTimers();
    wheelAt(p.host, 60, 120);
    CHECK(p.dd.value() == 1);
    p.host.move(60, 220);
    wheelAt(p.host, 60, 220);
    CHECK(other.value() == 0);
    p.host.runTimers();
}

// The event closes the window (a menu's item that opens a dialog): the router that goes is not used again.
KIT_TEST(wheel_look_after_the_window_closed) {
    struct Closes final : draw::View {
        std::function<void()> close;
        bool mouse(const MouseEvent& e) override { return e.kind == MouseKind::Up && (close(), true); }
    };
    auto root = std::make_unique<Closes>();
    root->setFrame({0, 0, 100, 100});
    auto router = std::make_unique<draw::Router>(*root);
    root->close = [&] { router.reset(); };
    MouseEvent e;
    e.kind = MouseKind::Up, e.pt = {10, 10};
    CHECK(router->mouse(e));
    CHECK(!router);
}

// A sideways scroll never steps it.
KIT_TEST(wheel_sideways_does_not_step_a_dropdown) {
    Page p(false);
    pause(300);
    p.host.move(50, 120);
    MouseEvent e;
    e.kind = MouseKind::Wheel, e.pt = {50, 120}, e.wheel = -1, e.horizontal = true;
    p.host.router.mouse(e);
    CHECK(p.dd.value() == 0);
    p.host.runTimers();
}
