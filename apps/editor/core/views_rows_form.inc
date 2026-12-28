// A form for a dialog (shellRunRowsForm): rows of a label and a control, a text field with or without its Browse button, or
// a dropdown. Portable, core.inc. The form of a mod's new unit uses it (views_mod_unit.inc).

std::wstring shellPickFolder(const std::wstring& title);

class RowsFormView final : public draw::View {
public:
    static constexpr int kLabelW = 120, kBoxW = 400, kBrowseW = 88, kGap = 8;  // (px at 100 %)
    stardraft::kit::TextField& text(const std::wstring& label, const std::wstring& value, const std::wstring& placeholder = {}, const std::wstring& browse = {},
                                      std::function<std::wstring()> file = {}) {  // (file: what Browse asks for in place of a folder)
        Row& row = addRow(label);
        row.field = std::make_unique<stardraft::kit::TextField>();
        row.field->setText(value), row.field->setPlaceholder(placeholder);
        add(*row.field, {0, 0, 0, 0});
        if (!browse.empty()) {
            row.browse = std::make_unique<stardraft::kit::Button>(tr(L"Browse\x2026"), stardraft::kit::Tone::Normal, [f = row.field.get(), browse, file = std::move(file)] {
                const std::wstring dir = file ? file() : shellPickFolder(browse);
                if (!dir.empty()) f->setText(dir);
            });
            add(*row.browse, {0, 0, 0, 0});
        }
        return *row.field;
    }
    stardraft::kit::Dropdown& pick(const std::wstring& label, std::vector<stardraft::kit::DropdownItem> items, int value) {
        Row& row = addRow(label);
        row.list = std::make_unique<stardraft::kit::Dropdown>(std::move(items), value);
        row.list->enterOpens = false;  // (Enter is OK)
        add(*row.list, {0, 0, 0, 0});
        return *row.list;
    }
    void focusFirst() { focused_ = false; }  // (at the next picture: the dialog shows again after an error)
    // The content's size.
    draw::Point size() const {
        return {scale(kLabelW + kBoxW), scale(int(rows_.size()) * stardraft::kit::kFormRowH)};
    }
    void paint(draw::Canvas& c) override {
        c.fill({0, 0, width(), height()}, kBg);
        if (!focused_ && host())
            for (Row& row : rows_)
                if (row.field) {  // (the first text field has the keyboard when the dialog opens)
                    row.field->focus(), focused_ = true;
                    break;
                }
    }
    void resized() override {
        const int h = scale(stardraft::kit::kFieldH), x = scale(kLabelW);
        int y = 0;
        for (Row& row : rows_) {
            row.label->setFrame({0, y, x - scale(kGap), y + h});
            const int right = x + scale(kBoxW) - (row.browse ? scale(kBrowseW + kGap) : 0);
            if (row.field) row.field->setFrame({x, y, right, y + h});
            if (row.list) row.list->setFrame({x, y, right, y + h});
            if (row.browse) row.browse->setFrame({right + scale(kGap), y, right + scale(kGap + kBrowseW), y + h});
            y += scale(stardraft::kit::kFormRowH);
        }
    }

private:
    struct Row {
        std::unique_ptr<stardraft::kit::Label> label;
        std::unique_ptr<stardraft::kit::TextField> field;
        std::unique_ptr<stardraft::kit::Dropdown> list;
        std::unique_ptr<stardraft::kit::Button> browse;
    };
    Row& addRow(const std::wstring& label) {
        rows_.emplace_back();
        rows_.back().label = std::make_unique<stardraft::kit::Label>(label, stardraft::kit::LabelTone::Dim);
        add(*rows_.back().label, {0, 0, 0, 0});
        return rows_.back();
    }
    std::vector<Row> rows_;
    bool focused_ = false;
};
