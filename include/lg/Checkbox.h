// lg/Checkbox.h —— 玻璃复选框（网站 Checkbox.tsx）：一枚清透玻璃帽（盒子的 1.2 倍）盖在凹陷的
// 小盒上，蓝色填充与白色勾画在玻璃下方，被帽缘弯折；按住时帽再膨胀 1.18 倍。
// 盒子 18/22/28 DIP，圆角 30%（Circle 形为圆）。勾按填充弹簧（18, 1）描出。
// Events: OnChange(bool)
// Keys: Space 切换
#pragma once
#include "Draw.h"
#include "Glass.h"
#include <functional>
#include <string>

namespace lg {

enum class CheckboxSize : uint8_t { Small, Medium, Large };   // 18 / 22 / 28 DIP

class Checkbox : public GlassOf<Checkbox> {
public:
    Checkbox() = default;
    explicit Checkbox(std::wstring_view label, bool checked = false) : checked_(checked), label_(label) {
        fill_.Snap(checked ? 1.0f : 0.0f);
    }
    bool Checked() const noexcept { return checked_; }
    Checkbox& Checked(bool checked);
    Checkbox& Label(std::wstring_view label);
    Checkbox& Description(std::wstring_view text);
    Checkbox& AccentColor(lg::Color color);
    Checkbox& SizeClass(CheckboxSize size);
    Checkbox& Circle(bool circle);
    Checkbox& Swell(float swell);   // 默认 1.18
    Checkbox& OnChange(std::function<void(bool)> handler) {
        change_ = std::move(handler);
        return *this;
    }

protected:
    lg::Size Measure(lg::Size available, const lg::Theme& theme) override;
    void Prepare(lg::Painter& painter, const lg::Theme& theme) override;
    void Draw(lg::Painter& painter, const lg::Theme& theme) override;
    void OnMouseDown(lg::Point local, uint32_t buttons) override;
    void OnMouseUp(lg::Point local, uint32_t buttons) override;
    void OnMouseLeave() override;
    bool OnKey(uint32_t vk) override;
    bool TickMotion(float dt) override;
    bool Focusable() const noexcept override { return true; }
    lg::CursorShape CursorAt(lg::Point) const override { return lg::CursorShape::Hand; }
    lg::AutomationControlType AutomationType() const noexcept override {
        return lg::AutomationControlType::CheckBox;
    }
    uint32_t AutomationPatterns() const noexcept override { return lg::kPatternToggle; }
    int AutomationToggleState() const noexcept override { return checked_ ? 1 : 0; }
    bool AutomationToggle() override;
    std::wstring AutomationName() const override { return accessible_name_.empty() ? label_ : accessible_name_; }

private:
    void Toggle();
    float Box() const noexcept;
    lg::Rect BoxRect() const;

    bool checked_ = false;
    std::wstring label_, description_;
    LabelBlock text_;
    void PaintLabel(lg::Painter& painter, const lg::Theme& theme, bool prepare);
    lg::Color accent_{0.0f, 0.0f, 0.0f, 0.0f};
    CheckboxSize size_ = CheckboxSize::Medium;
    bool circle_ = false;
    float swell_ = 1.18f;
    kit::Spring fill_{};
    std::function<void(bool)> change_;
};

} // namespace lg
