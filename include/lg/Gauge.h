// lg/Gauge.h —— 液态仪表：一道 270° 的环形凹槽，强调色液体从起点流到当前值，前头是一颗实色玻璃珠。
//   液体与 Steps 同一套：前头（ω19 ζ0.62，带回弹）领先、主体（ω8.5 ζ0.92）跟着；起点 → 较慢一端是满的，
//   再到前头是一道随距离变细的细流——值往回走时前头先退，细流随后收回。读数跟着主体滚动。
//   Zones：按值分段着色（如 绿 → 琥珀 → 红），越过分界时整段液体在 4% 内渐变成新颜色。
//   中心：读数（44px semibold）+ 单位，下方标签；两端标最小 / 最大值。
//   Interactive(true)：按住环拖动设值（珠子鼓起），← → ↑ ↓ 一步、PageUp/PageDown 十步、Home/End 两端，滚轮一步。
// Events: OnChange(value)（Value() 设置不触发）
#pragma once
#include "Draw.h"
#include "Glass.h"
#include <functional>
#include <string>
#include <vector>

namespace lg {

struct GaugeZone {
    double from = 0.0;         // 从这个值起用这种颜色
    lg::Color color{};
};

class Gauge : public GlassOf<Gauge> {
public:
    Gauge() = default;

    Gauge& Value(double value);                 // 不触发 OnChange；带动画
    Gauge& Range(double min, double max);
    Gauge& Step(double step);                   // 默认 1
    Gauge& Decimals(int decimals);              // 读数小数位，默认 0
    Gauge& Unit(std::wstring_view unit);
    Gauge& Label(std::wstring_view label);
    Gauge& Diameter(float d);                   // 默认 200
    Gauge& Thickness(float t);                  // 凹槽宽，默认 14
    Gauge& AccentColor(lg::Color color);
    Gauge& Zones(std::vector<GaugeZone> zones);
    Gauge& Interactive(bool on);
    Gauge& OnChange(std::function<void(double)> fn) { change_ = std::move(fn); return *this; }
    double Value() const noexcept { return value_; }
    std::wstring Text() const;                  // 当前值按小数位格式化（不含单位）

protected:
    lg::Size Measure(lg::Size available, const lg::Theme& theme) override;
    void Prepare(lg::Painter& painter, const lg::Theme& theme) override;
    void Draw(lg::Painter& painter, const lg::Theme& theme) override;
    void OnMouseDown(lg::Point local, uint32_t buttons) override;
    void OnMouseMove(lg::Point local, uint32_t buttons) override;
    void OnMouseUp(lg::Point local, uint32_t buttons) override;
    bool OnKey(uint32_t vk) override;
    bool OnWheel(float delta) override;
    bool TickMotion(float dt) override;
    bool Focusable() const noexcept override { return interactive_; }
    lg::CursorShape CursorAt(lg::Point local) const override;
    lg::AutomationControlType AutomationType() const noexcept override {
        return interactive_ ? lg::AutomationControlType::Slider : lg::AutomationControlType::ProgressBar;
    }
    std::wstring AutomationName() const override { return label_; }
    uint32_t AutomationPatterns() const noexcept override { return lg::kPatternRange; }
    double AutomationRangeValue() const override { return value_; }
    double AutomationRangeMin() const noexcept override { return min_; }
    double AutomationRangeMax() const noexcept override { return max_; }
    double AutomationRangeSmall() const noexcept override { return step_; }
    double AutomationRangeLarge() const noexcept override { return step_ * 10.0; }
    bool AutomationIsReadOnly() const noexcept override { return !interactive_; }
    bool AutomationSetRange(double value) override;

private:
    float Frac(double v) const noexcept;
    lg::Point Center() const noexcept;          // 绝对
    float Radius() const noexcept;
    float Grab() const noexcept;               // 可交互时四周多留的抓取边
    bool OnRing(lg::Point local) const noexcept;
    double ValueAt(lg::Point local) const noexcept;
    void Set(double v, bool notify);
    lg::Color ColorAt(float frac) const noexcept;
    std::wstring Format(double v) const;
    void PaintText(lg::Painter& painter, const lg::Theme& theme, bool prepare);

    double value_ = 0.0, min_ = 0.0, max_ = 100.0, step_ = 1.0;
    int decimals_ = 0;
    std::wstring unit_, label_;
    float diameter_ = 200.0f, thickness_ = 14.0f;
    lg::Color accent_{0.0f, 0.0f, 0.0f, 0.0f};
    std::vector<GaugeZone> zones_;
    bool interactive_ = false, dragging_ = false, placed_ = false;
    kit::Spring head_{}, body_{};               // 液体前头 / 主体（单位：0..1 的比例）
    TextRun value_run_, unit_run_, label_run_, min_run_, max_run_;
    std::function<void(double)> change_;
};

}  // namespace lg
