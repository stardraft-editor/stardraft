// Select on the map (core/map_pick.inc): the card over the map while a trigger's value is selected there (VIEW-77). Its
// title names the value and its block; Cancel, its close button and Esc stop the pick with no change.
namespace {
class MapPickPanel final : public draw::View {
public:
    MapPickPanel() {
        cancel.setText(tr(L"Cancel"));
        cancel.onClick = [] { mapPickCancel(true); };
        add(cancel, {});
    }
    void resized() override {
        const int pad = scale(12), bw = scale(96);
        cancel.setFrame({width() - pad - bw, pad, width() - pad, pad + scale(stardraft::kit::kButtonH)});
    }
    void paint(draw::Canvas& c) override { c.fill({0, 0, width(), height()}, kPanel); }
    kit::Button cancel;
};
MapPickPanel gMapPickPanel;
FloatingCard gMapPickFloat{L"", gMapPickPanel, [] { mapPickCancel(true); }};
struct MapPickUiHooks {
    MapPickUiHooks() {
        ::gMapPickCard = [](const std::wstring& title) {
            if (title.empty()) return gMapPickFloat.hide();
            gMapPickFloat.setTitle(title);
            // (at the top of the map, in its middle)
            const int w = scale(420), at = std::max(0, (gFloatingArea.width() - w - 2) / 2);
            gMapPickFloat.show({w, scale(stardraft::kit::kButtonH) + scale(24)}, {at, scale(16)});
        };
    }
} gMapPickUiHooks;
}  // namespace
