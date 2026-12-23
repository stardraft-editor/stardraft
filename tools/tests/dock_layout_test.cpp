// The panels' places in the Map workspace (apps/editor/core/dock_layout.h, SHL-4, SHL-151): the moves of a drag, the
// settings' text and what a damaged text gives.
#include <cstdio>

#include "dock_layout.h"

static int failures = 0;
static const std::vector<std::string> kNames = {"a", "b", "c", "d", "e"};
static DockLayout made(const std::string& t) {
    DockLayout l;
    DockLayout::read(t, kNames, l);
    l.normalize(5);
    return l;
}
static void is(const char* what, const DockLayout& l, const std::string& want) {
    if (const std::string got = l.text(kNames); got != want) std::printf("%s: %s, not %s\n", what, got.c_str(), want.c_str()), ++failures;
}
static DockLayout moved(const std::string& t, int panel, DockTarget to) {
    DockLayout l = made(t);
    l.move(panel, to);
    return l;
}

int main() {
    using T = DockTarget;
    const std::string base = "*a:120;*b,c|*d;*e:300";
    is("text and back", made(base), base);
    is("a tab goes into another group, at a place", moved(base, 4, {T::Tab, 0, 1, 1}), "*a:120;b,*e,c|*d");
    is("... at the end", moved(base, 3, {T::Tab, 0, 1, -1}), "*a:120;b,c,*d|*e:300");
    is("a tab changes its place", moved(base, 1, {T::Tab, 0, 1, 1}), "*a:120;c,*b|*d;*e:300");
    is("above a group", moved(base, 2, {T::Above, 1, 0, -1}), "*a:120;*b|*c;*d;*e:300");
    is("below a group (with its height)", moved(base, 0, {T::Below, 1, 0, -1}), "*b,c|*d;*a:120;*e:300");
    is("below, when its old group is above the target on the same side", moved(base, 0, {T::Below, 0, 1, -1}), "*b,c;*a:120|*d;*e:300");
    is("out of its own group", moved(base, 1, {T::Below, 0, 1, -1}), "*a:120;*c;*b|*d;*e:300");
    is("a lone panel on its own group: nothing", moved(base, 0, {T::Below, 0, 0, -1}), base);
    is("the bottom of the other side", moved(base, 1, {T::Column, 1, 0, -1}), "*a:120;*c|*d;*e:300;*b");
    is("a side can be empty", moved("*a|*b,c,d,e", 0, {T::Tab, 1, 0, 0}), "|*a,b,c,d,e");
    is("... and get a panel again", moved("|*a,b,c,d,e", 1, {T::Column, 0, 0, -1}), "*b|*a,c,d,e");
    is("float and none do not move it here", moved(base, 1, {T::Float, 0, 0, -1}), base);
    is("a group that is not there", moved(base, 1, {T::Tab, 1, 9, -1}), base);
    {
        DockLayout l = made(base);
        l.select(2);
        is("select", l, "*a:120;b,*c|*d;*e:300");
        l.move(2, {T::Tab, 1, 0, 0});
        is("the group shows another panel after its shown one went", l, "*a:120;*b|*c,d;*e:300");
    }
    {
        DockLayout l = made(base);
        l.place(1, 1, 0), is("the top of a side", l, "*a:120;*c|*b;*d;*e:300");
        l.place(0, 1, 1), is("the middle", l, "*c|*b;*d;*a:120;*e:300");
        l.place(3, 0, 2), is("the bottom", l, "*c;*d|*b;*a:120;*e:300");
        l.place(3, 0, 0), is("the top of its own side", l, "*d;*c|*b;*a:120;*e:300");
    }
    {
        DockLayout l;
        DockLayout::read("*a|*b", kNames, l), l.normalize(5, {}, 2);
        is("a panel that need not be there", l, "*a|*b");
        l.move(4, {T::Below, 0, 0, -1}), is("... comes", l, "*a;*e|*b");
    }
    DockLayout l;
    if (DockLayout::read("nothing", kNames, l)) std::printf("a text with no sides is read\n"), ++failures;
    if (DockLayout::read("|", kNames, l)) std::printf("an empty text is read\n"), ++failures;
    is("twice and unknown", made("*a,x,a;b|c;b:99999"), "*a;*b;*d;*e|*c");
    l = {};
    DockLayout::read("*a,b|*c", kNames, l), l.normalize(5, {-1, -1, -1, 1, 2});
    is("a new panel goes with the tabs of the one it is like", l, "*a,b,d|*c,e");
    std::printf("%d failures\n", failures);
    return failures != 0;
}
