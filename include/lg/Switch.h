// lg/Switch.h —— 玻璃开关（网站 Switch.tsx）：轨道 137×60 设计单位（高 22/28/36 DIP），
// 白色药丸滑钮 81×51；按住或穿越时滑钮膨胀 1.55 倍成清透透镜，弯折下面的轨道与填充，
// 落位后变回白色药丸。可拖动，轻扫（≥0.11 px/ms）按方向切换。
// Events: OnToggle(bool)
// Keys: Space / Enter 切换
#pragma once
#include "Draw.h"
#include "Glass.h"
#include <chrono>
#include <functional>
#include <string>

namespace lg {

enum class SwitchSize : uint8_t { Small, Medium, Large };   // 22 / 28 / 36 DIP

class Switch : public GlassOf<Switch> {
public:
    Switch() = default;
    explicit Switch(bool on, std::wstring_view label = {}) : on_(on), label_(label) { pos_.Snap(on ? 1.0f : 0.0f); }
    bool IsOn() const noexcept { return on_; }
    Switch& On(bool on);
    Switch& Label(std::wstring_view label);
    Switch& Description(std::wstring_view text);
    Switch& AccentColor(lg::Color color);
    Switch& SizeClass(SwitchSize size);
    Switch& LabelLeft(bool left);
    Switch& LensScale(float scale);        // 默认 1.55
    Switch& Refraction(float refraction);  // 默认 26（设计单位）
    Switch& KnobBounce(float bounce);      // 默认 0.3
    Switch& OnToggle(std::function<void(bool)> handler) {
        toggle_ = std::move(handler);
        return *this;
    }

protected:
    lg::Size Measure(lg::Size available, const lg::Theme& theme) override;
    void Prepare(lg::Painter& painter, const lg::Theme& theme) override;
    void Draw(lg::Painter& painter, const lg::Theme& theme) override;
    void OnMouseDown(lg::Point local, uint32_t buttons) override;
    void OnMouseMove(lg::Point local, uint32_t buttons) override;
    void OnMouseUp(lg::Point local, uint32_t buttons) override;
    bool OnKey(uint32_t vk) override;
    bool TickMotion(float dt) override;
    float PressTarget() const override;
    bool Focusable() const noexcept override { return true; }
    lg::CursorShape CursorAt(lg::Point) const override { return lg::CursorShape::Hand; }
    lg::AutomationControlType AutomationType() const noexcept override {
        return lg::AutomationControlType::CheckBox;
    }
    uint32_t AutomationPatterns() const noexcept override { return lg::kPatternToggle; }
    int AutomationToggleState() const noexcept override { return on_ ? 1 : 0; }
    bool AutomationToggle() override;
    std::wstring AutomationName() const override { return accessible_name_.empty() ? label_ : accessible_name_; }

private:
    using Clock = std::chrono::steady_clock;
    struct Sample {
        float x;
        Clock::time_point t;
    };
    void Toggle();
    float Unit() const noexcept;
    lg::Rect TrackRect() const;   // 绝对坐标
    lg::Rect KnobRect(const kit::Lens& lens) const;

    bool on_ = false;
    std::wstring label_, description_;
    LabelBlock text_;
    void PaintLabel(lg::Painter& painter, const lg::Theme& theme, bool prepare);
    lg::Color accent_{0.0f, 0.0f, 0.0f, 0.0f};   // a = 0 → tokens accent #3291FF
    SwitchSize size_ = SwitchSize::Medium;
    bool label_left_ = false;
    float lens_scale_ = 1.55f, refraction_ = 26.0f, bounce_ = 0.3f;
    kit::Spring pos_{};
    // 拖动
    bool dragging_ = false, moved_ = false, have_drag_pos_ = false;
    float start_x_ = 0.0f, start_pos_ = 0.0f, drag_pos_ = 0.0f;
    Sample trail_[16]{};
    int trail_n_ = 0;
    std::function<void(bool)> toggle_;
};

} // namespace lg
