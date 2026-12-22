// The list of a created unit's properties (core.inc): the EUD block Create units with properties (triggers_values.inc) and the
// classic action (views_classic_page.inc) open it. A click on a state turns it on or off, on a value asks for it.
struct NumberAsk;
bool shellAskNumbers(const std::wstring& title, std::vector<NumberAsk>& asks);
bool unitPropsAsk(const std::wstring& title, bool percent, long long& n, int max);  // (triggers_values.inc)

inline std::vector<ListPickItem> unitPropsItems(const std::map<std::string, std::string>& fields) {
    std::vector<ListPickItem> items;
    for (const UnitPropField& f : unitPropFields()) {
        const auto it = fields.find(f.key);
        std::wstring shown;
        if (f.state) shown = it != fields.end() ? tr(L"Yes") : tr(L"No");
        else shown = widen(it != fields.end() ? it->second : std::to_string(f.def)) + (f.percent ? L"%" : L"");
        items.push_back({tr(widen(f.title)) + L": " + shown, f.state ? tr(L"States") : tr(L"Values"), f.key});
    }
    if (!fields.empty()) items.push_back({tr(L"Default values"), L"", "\x01reset"});
    return items;
}
// The item `pick` of the list was picked: the fields after it.
inline void unitPropsPicked(std::map<std::string, std::string>& fields, const std::string& pick) {
    if (pick == "\x01reset") fields.clear();
    for (const UnitPropField& f : unitPropFields()) {
        if (pick != f.key) continue;
        const auto it = fields.find(f.key);
        if (f.state) {
            if (it != fields.end()) fields.erase(it);
            else fields[f.key] = "true";
            return;
        }
        long long n = it != fields.end() ? std::atoll(it->second.c_str()) : f.def;
        if (!unitPropsAsk(tr(widen(f.title)), f.percent, n, f.max)) return;
        if (n == f.def) fields.erase(f.key);
        else fields[f.key] = std::to_string(n);
        return;
    }
}
