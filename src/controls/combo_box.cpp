#include "lg/ComboBox.h"
#include <algorithm>
#include <cwctype>
#include <unordered_set>

namespace lg {

class ComboBox::List final : public Popup {
public:
    explicit List(ComboBox& owner) : owner_(owner) {
        look_.match_width = look_.panel_only = true;
        look_.side_offset = 6;
        Quick(true);
        Configure(InputSize::Medium, 6);
    }

    void Configure(InputSize size, int rows) {
        rows_ = rows > 0 ? rows : rows_;
        look_.height = size == InputSize::Small ? 32.0f : size == InputSize::Large ? 48.0f : 40.0f;
        look_.row_height = size == InputSize::Small ? 32.0f : 40.0f;
        look_.font = size == InputSize::Small ? 13.0f : 14.0f;
        look_.radius = size == InputSize::Small ? 18.0f : 22.0f;
        look_.max_list = look_.row_height * rows_;
        ItemsChanged();
    }

    void ResetOptions() {
        choices_.clear();
        indexed_ = false;
    }

    void Filter(std::wstring_view query, bool by_key) {
        if (indexed_ && query == query_) {
            if (!items_.empty()) OpenNow(by_key);
            return;
        }
        if (!indexed_) {
            // 仅在候选或历史变化后去重，保留历史优先与大小写不同的原始项。
            std::unordered_set<std::wstring_view> seen;
            const size_t count = owner_.history_.size() + owner_.options_.size();
            seen.reserve(count);
            choices_.reserve(count);
            for (const auto* group : {&owner_.history_, &owner_.options_})
                for (const auto& s : *group)
                    if (!s.empty() && seen.insert(s).second) choices_.push_back(s);
        }
        query_ = query;
        size_t count = 0;
        if (query.empty()) items_.reserve(choices_.size());
        for (const auto s : choices_) {
            if (!query.empty() && std::search(s.begin(), s.end(), query.begin(), query.end(),
                [](wchar_t a, wchar_t b) { return std::towlower(a) == std::towlower(b); }) == s.end()) continue;
            if (count == items_.size()) items_.emplace_back();
            auto& item = items_[count++];
            item.kind = PopupItemKind::Option;
            item.label = s;
        }
        items_.resize(count);
        indexed_ = true;
        ItemsChanged();
        if (!items_.empty()) OpenNow(by_key);
    }

    bool Key(uint32_t vk) { return OnKey(vk); }
    bool HasHighlight() const { return IsOpen() && Highlighted() >= 0; }

private:
    bool MayHaveSelection() const override { return !owner_.Value().empty() && owner_.Text() == owner_.Value(); }
    bool Selected(int i) const override { return items_[i].label == owner_.Value() && owner_.Text() == owner_.Value(); }
    void Picked(int i, bool by_key) override {
        const std::wstring value = items_[i].label;
        Popup::Picked(i, by_key);
        owner_.Focus();
        owner_.Text(value);
        owner_.Commit();
    }
    bool Focusable() const noexcept override { return false; }
    void FocusPanelOwner() override { owner_.Focus(); }
    bool HitTransparent() const noexcept override { return true; }
    lg::Size Measure(lg::Size, const Theme&) override { return {}; }
    ComboBox& owner_;
    std::vector<std::wstring_view> choices_;   // 来源只在 Options / History 中替换，替换前断开引用
    std::wstring query_;
    bool indexed_ = false;
    int rows_ = 6;
};

class ComboBox::Field final : public Input {
public:
    explicit Field(ComboBox& owner) : owner_(owner) {
        Clearable(false).EndIcon(Icon::KitChevronDown);
        OnTextChanged([this](std::wstring_view s) {
            if (!Composing()) owner_.Filter(s, false);
        });
        OnComposingChanged([this](bool composing) {
            if (composing) owner_.Close();
            else if (HasFocus()) owner_.Filter(Text(), false);
        });
    }
private:
    AutomationControlType AutomationType() const noexcept override { return AutomationControlType::ComboBox; }
    bool ShowContextMenu(Point p) override {
        owner_.Close();
        return Input::ShowContextMenu(p);
    }
    bool HandlesEscape() const noexcept override { return owner_.IsOpen() || Text() != owner_.Value(); }
    bool OnKey(uint32_t vk) override {
        if (Composing()) return false;
        if (vk == 27 && (owner_.IsOpen() || Text() != owner_.Value())) { owner_.Cancel(); return true; }
        if (vk == 9) { owner_.Close(); return false; }
        if (vk == 13 || (ReadOnly() && vk == 32)) {
            if (owner_.list_->HasHighlight()) return owner_.list_->Key(13);
            if (ReadOnly()) owner_.Filter({}, true);
            else owner_.Commit();
            return true;
        }
        if (vk == 38 || vk == 40 || vk == 115) {
            if (!owner_.IsOpen()) owner_.Filter({}, true);
            else if (vk == 115) owner_.Close();
            else owner_.list_->Key(vk);
            return true;
        }
        if (owner_.IsOpen() && (vk == 33 || vk == 34 || vk == 35 || vk == 36)) return owner_.list_->Key(vk);
        return Input::OnKey(vk);
    }
    bool ToggleAt(Point p) const { return ReadOnly() || p.x >= absolute_.w - absolute_.h; }
    CursorShape CursorAt(Point p) const override { return ToggleAt(p) ? CursorShape::Hand : Input::CursorAt(p); }
    void OnMouseDown(Point p, uint32_t buttons) override {
        if (buttons & rt::kMouseRight) {
            Input::OnMouseDown(p, buttons);
            return;
        }
        if (ToggleAt(p) && !Composing()) {
            if (owner_.IsOpen()) owner_.Close();
            else owner_.Open();
            return;
        }
        Input::OnMouseDown(p, buttons);
    }
    ComboBox& owner_;
};

ComboBox::ComboBox(std::wstring_view placeholder) {
    list_ = &Add<List>(*this);
    field_ = &Add<Field>(*this);
    list_->FillCross();
    field_->FillCross();
    Placeholder(placeholder);
}
ComboBox& ComboBox::Editable(bool editable) { field_->ReadOnly(!editable); Cancel(); return *this; }
bool ComboBox::Editable() const { return !field_->ReadOnly(); }
ComboBox& ComboBox::Options(std::vector<std::wstring> options) {
    list_->ResetOptions();
    options_ = std::move(options);
    if (IsOpen()) Filter(Text(), false);
    return *this;
}
ComboBox& ComboBox::History(std::vector<std::wstring> history) {
    list_->ResetOptions();
    history_ = std::move(history);
    if (IsOpen()) Filter(Text(), false);
    return *this;
}
ComboBox& ComboBox::MaxVisibleRows(int rows) { list_->Configure(field_->SizeClass(), std::max(1, rows)); return *this; }
ComboBox& ComboBox::Width(float w) { field_->Width(w); return *this; }
ComboBox& ComboBox::SizeClass(InputSize size) { field_->SizeClass(size); list_->Configure(size, 0); return *this; }
ComboBox& ComboBox::Placeholder(std::wstring_view text) { field_->Placeholder(text); return *this; }
ComboBox& ComboBox::Value(std::wstring_view value) { value_ = value; return Text(value_); }
ComboBox& ComboBox::Text(std::wstring_view text) { Close(); field_->Text(text); return *this; }
const std::wstring& ComboBox::Text() const { return field_->Text(); }
Input& ComboBox::Editor() { return *field_; }
ComboBox& ComboBox::Focus() { field_->Focus(); return *this; }
bool ComboBox::IsOpen() const { return list_->IsOpen(); }
void ComboBox::Open() { Focus(); Filter({}, false); }
void ComboBox::Close() { list_->Close(); }
void ComboBox::Cancel() { if (!field_->Composing()) Text(value_); }
void ComboBox::Filter(std::wstring_view query, bool by_key) {
    if (Enabled() && !field_->Composing()) list_->Filter(query, by_key);
}
bool ComboBox::Commit() {
    if (field_->Composing()) return false;
    if (!Editable() && std::find(options_.begin(), options_.end(), Text()) == options_.end() &&
        std::find(history_.begin(), history_.end(), Text()) == history_.end()) return false;
    Close();
    if (Text() != value_) {
        value_ = Text();
        if (changed_) changed_(value_);
    }
    return true;
}

}  // namespace lg
