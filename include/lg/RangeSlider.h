// lg/RangeSlider.h —— 液态玻璃区间滑块（网站没有，按 Slider 的透镜语法 + COHESION 融合设计）：
//   轨道 / 尺寸 / 标题行与 Slider 相同（轨道 8/12/18/26 DIP，上方标签 + “低 – 高”数值）。
//   两颗拇指都是 Slider 的白色药丸，按住的那颗膨胀成清透透镜，弯折下面的轨道与两拇指之间的强调色填充。
//   两颗拇指是同一种液体：靠近时按 smooth-min 融合（融合半径 = 静止药丸高 × 0.62），
//   值相等时两滴合成一颗更长的药丸；从合成的那颗拖出时，按第一下的方向决定拖哪一颗，颈部被拉细再断开。
//   拖动时按速度挤压拉伸（同 Slider），低值不能越过高值（被另一颗挡住）。
// Events: OnChange(float low, float high)
// Keys: ← → 当前拇指一步，PageUp/PageDown 十分之一，Home/End 到两端，↑ ↓ 换当前拇指
#pragma once
#include "Draw.h"
#include "Glass.h"
#include "Slider.h"
#include <functional>
#include <string>

namespace lg {

class RangeSlider : public GlassOf<RangeSlider> {
public:
    RangeSlider() = default;
    RangeSlider(float minimum, float maximum, float low, float high);
    float Low() const noexcept { return lo_; }
    float High() const noexcept { return hi_; }
    RangeSlider& Values(float low, float high);
    RangeSlider& Range(float minimum, float maximum);
    RangeSlider& Step(float step);
    RangeSlider& MinGap(float gap);              // 两值最小间距（默认 0：可以重合）
    RangeSlider& Label(std::wstring_view label);
    RangeSlider& ShowValue(bool show);
    RangeSlider& Unit(std::wstring_view suffix); // 数值后缀，如 L" °C"、L" px"
    RangeSlider& AccentColor(lg::Color color);
    RangeSlider& SizeClass(SliderSize size);
    RangeSlider& OnChange(std::function<void(float, float)> handler) {
        change_ = std::move(handler);
        return *this;
    }
    int ActiveThumb() const noexcept { return active_; }   // 0 = 低，1 = 高（键盘作用的那颗）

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
    std::wstring AutomationName() const override;
    uint32_t AutomationPatterns() const noexcept override { return lg::kPatternRange; }
    double AutomationRangeValue() const override { return active_ == 0 ? lo_ : hi_; }
    double AutomationRangeMin() const noexcept override { return min_; }
    double AutomationRangeMax() const noexcept override { return max_; }
    bool AutomationIsReadOnly() const noexcept override { return false; }
    bool AutomationSetRange(double value) override;

private:
    float UnitScale() const noexcept;
    float FractionOf(float v) const noexcept;
    float Snap(float raw) const noexcept;
    void Commit(int thumb, float value);
    float HeaderHeight() const noexcept;
    void PaintHeader(lg::Painter& painter, const lg::Theme& theme, bool prepare);
    lg::Rect AreaRect() const;                         // 轨道区域（绝对坐标）
    kit::Lens LensOf(float press) const;
    float CenterX(int thumb, const kit::Lens& lens, float frac = -1.0f) const;   // 设计单位，相对轨道左端；frac < 0 = 弹簧位置
    int Pick(lg::Point local) const;                   // 点中的拇指（-1 = 都没点中；2 = 重合待定）

    float min_ = 0.0f, max_ = 100.0f, lo_ = 25.0f, hi_ = 75.0f, step_ = 1.0f, gap_ = 0.0f;
    std::wstring label_, suffix_;
    TextRun label_run_, value_run_;
    std::wstring value_text_;
    bool show_value_ = true;
    lg::Color accent_{0.0f, 0.0f, 0.0f, 0.0f};
    SliderSize size_ = SliderSize::Medium;
    kit::Spring pos_[2]{};      // 两颗拇指的比例位置
    kit::Spring squeeze_[2]{};  // 每颗拇指自己的膨胀（按住 = 1）
    float stretch_[2] = {0.0f, 0.0f};
    bool placed_ = false;
    int active_ = 0, drag_ = -1;   // drag_：-1 无，0/1 拇指，2 = 重合待定（等第一下方向）
    float start_x_ = 0.0f, start_value_ = 0.0f;
    std::function<void(float, float)> change_;
};

}  // namespace lg
