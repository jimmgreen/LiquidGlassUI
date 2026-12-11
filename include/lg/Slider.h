// lg/Slider.h —— 玻璃滑块（网站 RangeSlider.tsx）：轨道高 8/12/18/26 DIP（设计单位 32），
// 静止时是白色药丸 132×68，按住后膨胀成 245×120 的清透透镜，弯折下面的轨道与蓝色填充；
// 透镜按住时向左领先 22 单位；移动速度带来挤压拉伸（x 1+|s|，y 1-0.45|s|）。
// 上方一行：标签（13px medium）与数值（neutral-500）；两端可放 Kit 图标（网站 startIcon / endIcon，
// 大小 max(14, 轨道高 + 4)，neutral-500，与轨道间距 gap-4）。
// Events: OnChange(float)
// Keys: ← → 一步，PageUp/PageDown 十分之一，Home/End
#pragma once
#include "Draw.h"
#include "Glass.h"
#include <functional>
#include <string>

namespace lg {

enum class SliderSize : uint8_t { Small, Medium, Large, XLarge };   // 轨道 8 / 12 / 18 / 26 DIP

class Slider : public GlassOf<Slider> {
public:
    Slider() = default;
    Slider(float minimum, float maximum, float value) : min_(minimum), max_(maximum), value_(value) {
        value_spring_.Snap(Fraction());
    }
    float Value() const noexcept { return value_; }
    Slider& Value(float value);
    Slider& Range(float minimum, float maximum);
    Slider& Step(float step);
    Slider& Label(std::wstring_view label);
    Slider& ShowValue(bool show);
    Slider& AccentColor(lg::Color color);
    Slider& SizeClass(SliderSize size);
    // 两端图标（Icon::None = 不显示），如 Icons(Icon::KitMoon, Icon::KitSun)。
    Slider& Icons(lg::Icon start, lg::Icon end);
    Slider& RestFrost(float frost);          // 1 = 静止为白药丸（默认），0 = 清透玻璃
    Slider& Refraction(float refraction);    // 默认 37
    Slider& Dispersion(float dispersion);    // 默认 0.12
    Slider& RimIntensity(float rim);         // 默认 0.55
    Slider& Magnification(float mag);        // 默认 0
    Slider& MotionStretch(float stretch);    // 默认 3
    Slider& OnChange(std::function<void(float)> handler) {
        change_ = std::move(handler);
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
    bool Focusable() const noexcept override { return true; }
    bool PrefersDragOverPan() const noexcept override { return true; }
    lg::CursorShape CursorAt(lg::Point) const override { return lg::CursorShape::Hand; }
    lg::AutomationControlType AutomationType() const noexcept override {
        return lg::AutomationControlType::Slider;
    }
    std::wstring AutomationName() const override { return accessible_name_.empty() ? label_ : accessible_name_; }
    uint32_t AutomationPatterns() const noexcept override { return lg::kPatternRange; }
    double AutomationRangeValue() const override { return value_; }
    double AutomationRangeMin() const noexcept override { return min_; }
    double AutomationRangeMax() const noexcept override { return max_; }
    bool AutomationIsReadOnly() const noexcept override { return false; }
    bool AutomationSetRange(double value) override;

private:
    float Unit() const noexcept;
    float Fraction() const noexcept;
    void SetFraction(float f);
    void Commit(float value);
    float HeaderHeight() const noexcept;
    float IconSize() const noexcept;
    void PaintHeader(lg::Painter& painter, const lg::Theme& theme, bool prepare);
    lg::Rect AreaRect() const;   // 轨道区域（绝对坐标）
    kit::Lens CurrentLens() const;
    float GlassCenterX(const kit::Lens& lens) const;   // 设计单位，相对轨道左端

    float min_ = 0.0f, max_ = 100.0f, value_ = 50.0f, step_ = 1.0f;
    std::wstring label_ = L"";
    lg::Icon start_icon_ = lg::Icon::None, end_icon_ = lg::Icon::None;
    TextRun label_run_, value_run_;
    bool show_value_ = true;
    lg::Color accent_{0.0f, 0.0f, 0.0f, 0.0f};
    SliderSize size_ = SliderSize::Medium;
    float rest_frost_ = 1.0f, refraction_ = 37.0f, dispersion_ = 0.12f, rim_ = 0.55f, mag_ = 0.0f;
    float motion_stretch_ = 3.0f;
    kit::Spring value_spring_{};
    float stretch_ = 0.0f;
    bool dragging_ = false, moved_ = false;
    float start_x_ = 0.0f, start_fraction_ = 0.0f, before_ = 0.0f;
    std::wstring value_text_;
    std::function<void(float)> change_;
};

} // namespace lg
