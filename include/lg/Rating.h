// lg/Rating.h —— 液态玻璃评分（网站没有，按 Pagination / Calendar 的实色液珠语法设计）：
//   ○ ○ ○ ○ ○   每一格是一颗珠位：空位是淡淡的凹坑（黑 5% / 白 8%）+ 细线星；
//   ● ● ● ○ ○   评上的格子凝成一颗琥珀色（#F5A524）实色玻璃珠，里面一颗白色实心星。
//   液面：一根弹簧（ω13 ζ0.66）推着“水位”沿珠位走，水位经过一格时那颗珠从 0.35 倍凝出、到满再回弹；
//   相邻两颗满珠按 smooth-min 融出一道细颈（融合半径 = 间距 × 1.3），一排评分读起来像一串连着的水珠；
//   小数值（只读展示 3.6）：最后一颗珠只凝到对应大小。悬停预览：水位跟着指针涨落，离开回到当前值。
//   满分波：亲手评到满分（点、键盘、无障碍）的那一刻，一道四色波（Sweep 的小号：pale 领头、light、琥珀、
//   deep 拖尾）从左到右流过这串珠子，每颗珠被波前经过时再鼓一下（约 1 s，只放一次；CompleteWave(false) 关；
//   减少动态时不放；Value(...) 由代码设值不放）。
//   珠 28（Small 22 / Large 36），间距 6；ReadOnly 时不响应指针与键盘；AllowClear：再点当前值清零。
// Events: OnChange(float)
// Keys: ← → 减 / 加一格（AllowHalf 时半格），Home / End 清零 / 满分
#pragma once
#include "Draw.h"
#include "Glass.h"
#include <functional>
#include <string>
#include <vector>

namespace lg {

class Rating : public GlassOf<Rating> {
public:
    explicit Rating(float value = 0.0f, int count = 5);
    float Value() const noexcept { return value_; }
    Rating& Value(float value);
    Rating& Count(int count);
    int Count() const noexcept { return count_; }
    Rating& SizeClass(GlassSize size);
    Rating& AccentColor(lg::Color color);
    Rating& ReadOnly(bool read_only);
    Rating& AllowHalf(bool half);
    Rating& AllowClear(bool clear);
    Rating& CompleteWave(bool on);   // 评到满分时放一遍满分波（默认开）
    Rating& OnChange(std::function<void(float)> fn) {
        change_ = std::move(fn);
        return *this;
    }

protected:
    lg::Size Measure(lg::Size available, const lg::Theme& theme) override;
    void Draw(lg::Painter& painter, const lg::Theme& theme) override;
    void OnMouseDown(lg::Point local, uint32_t buttons) override;
    void OnMouseUp(lg::Point local, uint32_t buttons) override;
    void OnMouseMove(lg::Point local, uint32_t buttons) override;
    void OnMouseLeave() override;
    bool OnKey(uint32_t vk) override;
    bool TickMotion(float dt) override;
    bool Focusable() const noexcept override { return !read_only_; }
    lg::CursorShape CursorAt(lg::Point) const override {
        return read_only_ ? lg::CursorShape::Arrow : lg::CursorShape::Hand;
    }
    lg::AutomationControlType AutomationType() const noexcept override {
        return lg::AutomationControlType::Slider;
    }
    std::wstring AutomationName() const override;
    uint32_t AutomationPatterns() const noexcept override { return lg::kPatternRange; }
    double AutomationRangeValue() const override { return value_; }
    double AutomationRangeMin() const noexcept override { return 0.0; }
    double AutomationRangeMax() const noexcept override { return count_; }
    bool AutomationIsReadOnly() const noexcept override { return read_only_; }
    bool AutomationSetRange(double value) override;

private:
    float Bead() const noexcept;
    float Gap() const noexcept { return 6.0f; }
    float Margin() const noexcept { return std::ceil(Bead() * 0.15f); }   // 凝出回弹的余量
    float ValueAt(lg::Point local) const;          // 指针处的值（整格 / 半格）
    float Shown() const noexcept { return preview_ >= 0.0f ? preview_ : value_; }
    void Commit(float value);
    float CrestFront() const noexcept;   // 满分波前沿（单位：珠，0 = 第一颗中心）

    float value_ = 0.0f, preview_ = -1.0f;
    int count_ = 5;
    GlassSize size_ = GlassSize::Medium;
    lg::Color accent_{0.0f, 0.0f, 0.0f, 0.0f};
    bool read_only_ = false, half_ = false, clear_ = true;
    kit::Spring level_{};          // 水位（0..count）
    std::vector<kit::Spring> beads_;   // 每颗珠的凝出量（追水位，欠阻尼：到满回弹）
    bool placed_ = false;
    float down_value_ = -1.0f, hold_ = -1.0f;
    bool wave_on_ = true;
    float crest_ = -1.0f;          // 满分波 0..1（< 0 = 没在放）
    int popped_ = 0;               // 已被波前经过（鼓过）的珠数
    std::function<void(float)> change_;
};

}  // namespace lg
