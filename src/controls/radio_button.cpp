#include "lg/RadioButton.h"
#include <algorithm>

namespace lg {

struct RadioSelection::State {
    // 同一 UI 线程，按钮在构造末尾加入，析构开头移除。分组的外部句柄可先销毁。
    std::vector<RadioButton*> members;
};

RadioSelection::RadioSelection() : state_(std::make_shared<State>()) {}

int RadioSelection::Selected() const noexcept {
    for (size_t i = 0; i < state_->members.size(); ++i)
        if (state_->members[i]->IsChecked()) return static_cast<int>(i);
    return -1;
}

RadioButton::RadioButton(const RadioSelection& group, std::wstring_view label, std::wstring_view description)
    : group_(group.state_) {
    Item(label, description);
    SingleChecked(false);
    OnChange([this](int) { AutomationToggle(); });
    group_->members.push_back(this);
}

RadioButton::~RadioButton() {
    std::erase(group_->members, this);
}

RadioButton& RadioButton::Checked(bool checked) {
    if (checked_ == checked) return *this;
    if (checked) for (auto* option : group_->members) if (option->IsChecked()) option->Checked(false);
    checked_ = checked;
    SingleChecked(checked);
    return *this;
}

bool RadioButton::AutomationToggle() {
    if (!Enabled()) return false;
    if (checked_) return true;
    Checked();
    if (auto fire = on_checked_) fire();
    return true;
}

bool RadioButton::OnKey(uint32_t vk) {
    if (vk == 0x20 || vk == 0x0d) return AutomationToggle();
    if (vk < 0x23 || vk > 0x28 || !Enabled()) return false;
    auto& options = group_->members;
    int i = static_cast<int>(std::find(options.begin(), options.end(), this) - options.begin());
    const int n = static_cast<int>(options.size());
    if (vk == 0x23) i = 0;
    if (vk == 0x24) i = n - 1;
    const int step = vk == 0x23 || vk == 0x25 || vk == 0x26 ? -1 : 1;
    for (int j = 0; j < n; ++j) {
        i = (i + n + step) % n;
        RadioButton* next = options[static_cast<size_t>(i)];
        Control* c = next;
        while (c && c->Visible() && c->Enabled()) c = c->Parent();
        if (c) continue;
        WeakRef<RadioButton> target(next);
        next->Focus();
        return target && target->AutomationToggle();
    }
    return false;
}

} // namespace lg
