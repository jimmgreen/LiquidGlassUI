// lg/RadioButton.h —— 同组选项可分布在不同的行，中间可放任意编辑器。
#pragma once
#include "RadioGroup.h"
#include <memory>

namespace lg {

class RadioButton;

class RadioSelection {
    friend class RadioButton;
    struct State;
    std::shared_ptr<State> state_;
public:
    RadioSelection();
    int Selected() const noexcept;
};

class RadioButton final : public RadioGroup {
public:
    RadioButton(const RadioSelection& group, std::wstring_view label, std::wstring_view description = {});
    ~RadioButton() override;
    RadioButton(const RadioButton&) = delete;
    RadioButton& operator=(const RadioButton&) = delete;
    RadioButton& Checked(bool checked = true);
    bool IsChecked() const noexcept { return checked_; }
    RadioButton& OnChecked(std::function<void()> fn) { on_checked_ = std::move(fn); return *this; }
protected:
    bool OnKey(uint32_t vk) override;
    AutomationControlType AutomationType() const noexcept override { return AutomationControlType::RadioButton; }
    uint32_t AutomationPatterns() const noexcept override { return kPatternInvoke | kPatternToggle; }
    int AutomationToggleState() const noexcept override { return checked_ ? 1 : 0; }
    bool AutomationToggle() override;
    bool AutomationInvoke() override { return AutomationToggle(); }
private:
    friend class RadioSelection;
    using RadioGroup::Selected;
    using RadioGroup::OnChange;
    using RadioGroup::Item;
    std::shared_ptr<RadioSelection::State> group_;
    bool checked_ = false;
    std::function<void()> on_checked_;
};

} // namespace lg
