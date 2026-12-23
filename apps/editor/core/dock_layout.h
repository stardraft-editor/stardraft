#pragma once
// Where the Map workspace's panels are (SHL-4): two columns beside the map, each a stack of groups, each group a row of
// tabs. Only data and the moves that a drag makes, so the rules are tested without a window (tools/tests/
// dock_layout_test.cpp). A panel that is hidden or floats keeps its place here: it comes back there.

#include <algorithm>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

struct DockGroup {
    std::vector<int> panels;  // the tabs, in order
    int selected = -1;        // the panel that shows
    int height = 0;           // 96-dpi pixels; 0: the panel's own
};
// Where a dragged panel lands. Tab: in the group, at `index` of its tabs (the dragged one not counted; -1: the end).
// Above, Below: a group of its own beside the group. Column: a group of its own at the bottom of the side.
struct DockTarget {
    enum Kind { None, Tab, Above, Below, Column, Float } kind = None;
    int side = 0, group = 0, index = -1;
    bool operator==(const DockTarget& o) const { return kind == o.kind && side == o.side && group == o.group && index == o.index; }
};

class DockLayout {
public:
    std::vector<DockGroup> sides[2];  // left, right

    bool find(int panel, int& side, int& group, int& tab) const {
        for (side = 0; side < 2; ++side)
            for (group = 0; group < int(sides[side].size()); ++group) {
                const auto& p = sides[side][size_t(group)].panels;
                const auto it = std::find(p.begin(), p.end(), panel);
                if (it != p.end()) return tab = int(it - p.begin()), true;
            }
        return side = group = tab = 0, false;
    }
    int sideOf(int panel) const {
        int s, g, t;
        return find(panel, s, g, t) ? s : 0;
    }
    DockGroup* groupOf(int panel) {
        int s, g, t;
        return find(panel, s, g, t) ? &sides[s][size_t(g)] : nullptr;
    }
    // The panel's tab shows in its group.
    void select(int panel) {
        if (DockGroup* g = groupOf(panel)) g->selected = panel;
    }
    // The panel moves to `t`. The groups of `t` are the ones before the move. A group with no panel left goes.
    void move(int panel, DockTarget t) {
        int s, g, at;
        if (t.kind == DockTarget::None || t.kind == DockTarget::Float || t.side < 0 || t.side > 1) return;
        const bool here = find(panel, s, g, at);  // (else a new panel)
        auto& to = sides[t.side];
        const bool newGroup = t.kind != DockTarget::Tab;
        if (!newGroup && (t.group < 0 || t.group >= int(to.size()))) return;
        // Its own group with no other panel: Tab, Above and Below change nothing.
        if (here && sides[s][size_t(g)].panels.size() == 1 && t.side == s && t.group == g && t.kind != DockTarget::Column) return;
        const int height = here && sides[s][size_t(g)].panels.size() == 1 ? sides[s][size_t(g)].height : 0;
        if (here) takeOut(sides[s][size_t(g)], at);
        if (newGroup) {
            const int n = int(to.size());
            const int place = t.kind == DockTarget::Column ? n : std::clamp(t.group + (t.kind == DockTarget::Below), 0, n);
            to.insert(to.begin() + place, DockGroup{{panel}, panel, height});
        } else {
            DockGroup& into = to[size_t(t.group)];
            const int n = int(into.panels.size());
            into.panels.insert(into.panels.begin() + (t.index < 0 ? n : std::min(t.index, n)), panel);
            into.selected = panel;
        }
        dropEmpty();
    }
    // The panel gets a group of its own at the top (0), in the middle (1) or at the bottom (2) of side `s`.
    void place(int panel, int s, int where) {
        int was, g, at, height = 0;
        if (find(panel, was, g, at)) {
            DockGroup& from = sides[was][size_t(g)];
            if (from.panels.size() == 1) height = from.height;
            takeOut(from, at);
            dropEmpty();
        }
        auto& to = sides[s];
        const int n = int(to.size());
        to.insert(to.begin() + (where == 0 ? 0 : where == 2 ? n : (n + 1) / 2), DockGroup{{panel}, panel, height});
    }
    // Every panel 0 to needed - 1 is somewhere, and no panel 0 to count - 1 twice (one that is missing goes with the tabs of `like[panel]`, else
    // at the bottom of the left side), and each group shows one of its panels.
    void normalize(int count, const std::vector<int>& like = {}, int needed = -1) {
        std::vector<char> seen(size_t(count), 0);
        for (auto& side : sides)
            for (DockGroup& g : side)
                std::erase_if(g.panels, [&](int p) { return p < 0 || p >= count || std::exchange(seen[size_t(p)], char(1)); });
        dropEmpty();
        for (int p = 0; p < (needed < 0 ? count : needed); ++p) {
            if (seen[size_t(p)]) continue;
            DockGroup* g = size_t(p) < like.size() && like[size_t(p)] >= 0 ? groupOf(like[size_t(p)]) : nullptr;
            if (g) g->panels.push_back(p);
            else sides[0].push_back({{p}, p, 0});
        }
        for (auto& side : sides)
            for (DockGroup& g : side) {
                if (std::find(g.panels.begin(), g.panels.end(), g.selected) == g.panels.end()) g.selected = g.panels.front();
                g.height = std::clamp(g.height, 0, 4000);
            }
    }

    // The settings' text: the sides with "|" between them, a side's groups with ";" between them, a group's panels
    // (names) with "," between them, "*" before the one that shows, ":<height>" after them.
    std::string text(const std::vector<std::string>& names) const {
        std::string out;
        for (int s = 0; s < 2; ++s) {
            if (s) out += "|";
            for (size_t g = 0; g < sides[s].size(); ++g) {
                if (g) out += ";";
                const DockGroup& grp = sides[s][g];
                for (size_t i = 0; i < grp.panels.size(); ++i)
                    out += std::string(i ? "," : "") + (grp.panels[i] == grp.selected ? "*" : "") + names[size_t(grp.panels[i])];
                if (grp.height) out += ":" + std::to_string(grp.height);
            }
        }
        return out;
    }
    // A text back (names that are not known are left out); false: the text is no layout.
    static bool read(const std::string& text, const std::vector<std::string>& names, DockLayout& out) {
        const auto split = [](const std::string& s, char c) {
            std::vector<std::string> parts(1);
            for (const char x : s) {
                if (x == c) parts.emplace_back();
                else parts.back() += x;
            }
            return parts;
        };
        const std::vector<std::string> two = split(text, '|');
        if (two.size() != 2) return false;
        DockLayout l;
        for (int s = 0; s < 2; ++s)
            for (const std::string& part : split(two[size_t(s)], ';')) {
                const std::vector<std::string> halves = split(part, ':');
                DockGroup g;
                for (std::string name : split(halves[0], ',')) {
                    const bool on = !name.empty() && name[0] == '*';
                    if (on) name.erase(0, 1);
                    const auto it = std::find(names.begin(), names.end(), name);
                    if (it == names.end()) continue;
                    g.panels.push_back(int(it - names.begin()));
                    if (on) g.selected = g.panels.back();
                }
                if (halves.size() > 1) g.height = std::clamp(std::atoi(halves[1].c_str()), 0, 4000);
                if (!g.panels.empty()) l.sides[s].push_back(std::move(g));
            }
        if (l.sides[0].empty() && l.sides[1].empty()) return false;
        out = std::move(l);
        return true;
    }

private:
    static void takeOut(DockGroup& from, int at) {
        const int panel = from.panels[size_t(at)];
        from.panels.erase(from.panels.begin() + at);
        if (from.selected == panel) from.selected = from.panels.empty() ? -1 : from.panels[size_t(std::min(at, int(from.panels.size()) - 1))];
    }
    void dropEmpty() {
        for (auto& side : sides) std::erase_if(side, [](const DockGroup& g) { return g.panels.empty(); });
    }
};
