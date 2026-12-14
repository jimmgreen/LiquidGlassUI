// lg/Progress.h —— 玻璃进度条与转圈（网站没有，按 Slider / Checkbox 的玻璃设计）。
//
// Progress：一条凹陷的轨道（h6，black 5.5% / white 6%），强调色像液体一样从左边涨上来（弹簧 ω12 ζ1），
//   液柱上亮下饱和、液面贴边月牙高光（槽壁上暗下亮）。静止时是实色、没有把手（进度条不能拖）；值在涨的时候，前沿才凝出一颗清透玻璃珠
//   （最大 22×14，Checkbox 帽的光学）把蓝色边沿弯折，按速度拉长，弹簧停下时缩小淡掉。
//   Indeterminate(true)：没有珠子；一段液体从左端涌出、中段被拉长、到右端收拢消失（头尾同一条
//   ease-in-out、尾巴晚 22% 出发，1.6 s 一遍），只在这种状态下、且真正画出来时持续动画。
//   达成波：值到 100%、液柱涨满的那一刻，一道四色波（Sweep 的小号：pale 领头、light、强调色、deep 拖尾）
//   从左到右扫过液柱，一颗清透玻璃珠骑在波前把色带弯折，扫完后整条液柱泛一圈柔光（约 1.5 s，只放一次；
//   CompleteWave(false) 关；减少动态时不放）。
//   Label(文字)：上方一行 13px medium，右端显示百分比（neutral-500），与 Slider 的标题行一致。
//   宽默认 240（配合 Grow() 为最小宽度）。
// Spinner：8 滴清透玻璃水珠排成一圈，每滴下面压着一颗墨点；领头那滴最饱满、墨最浓，后面的一颗颗
//   缩小变淡地转（0.9 s 一圈），像一串被甩开的液滴（没有整片的大圆盘）；
//   尺寸 16 / 24 / 32（Small / Medium / Large）。只在真正画出来时动画（滚出视口即停钟）。
// Events: 无
// Keys: 无（不取焦点）
#pragma once
#include "Draw.h"
#include "Glass.h"
#include <string>

namespace lg {

class Progress : public GlassOf<Progress> {
public:
    explicit Progress(float value = 0.0f);
    Progress& Value(float value);   // 0..1
    float Value() const noexcept { return value_; }
    Progress& Indeterminate(bool on);
    bool Indeterminate() const noexcept { return indeterminate_; }
    Progress& Label(std::wstring_view text);
    Progress& ShowValue(bool show);
    Progress& Width(float w);
    Progress& AccentColor(lg::Color color);
    Progress& CompleteWave(bool on);   // 到 100% 时放一遍达成波（默认开）

protected:
    lg::Size Measure(lg::Size available, const lg::Theme& theme) override;
    void Prepare(lg::Painter& painter, const lg::Theme& theme) override;
    void Draw(lg::Painter& painter, const lg::Theme& theme) override;
    bool TickMotion(float dt) override;
    lg::AutomationControlType AutomationType() const noexcept override {
        return lg::AutomationControlType::ProgressBar;
    }
    std::wstring AutomationName() const override { return accessible_name_.empty() ? label_ : accessible_name_; }

private:
    lg::Rect Track() const;   // 绝对
    void PaintText(lg::Painter& painter, const lg::Theme& theme, bool prepare);

    float value_ = 0.0f, width_ = 240.0f;
    bool indeterminate_ = false, show_value_ = true;
    std::wstring label_;
    TextRun label_run_, value_run_;
    lg::Color accent_{0.0f, 0.0f, 0.0f, 0.0f};
    kit::Spring shown_{};          // 显示的值（0..1）
    float phase_ = 0.0f;           // 不确定：0..1 一遍
    bool drawn_ = false;           // 上一拍之后画过（滚出视口就停钟）
    bool wave_on_ = true, armed_ = false;   // armed_：值离开过 100%，下次涨满时放达成波
    float crest_ = -1.0f;          // 达成波 0..1（< 0 = 没在放）
    float glow_ = 0.0f;            // 波过后的柔光 1 → 0
};

enum class SpinnerSize : uint8_t { Small, Medium, Large };   // 16 / 24 / 32

class Spinner : public GlassOf<Spinner> {
public:
    explicit Spinner(SpinnerSize size = SpinnerSize::Medium) : size_(size) {}
    Spinner& SizeClass(SpinnerSize size);
    Spinner& Color(lg::Color color);   // a = 0：随页面的文字色

protected:
    lg::Size Measure(lg::Size available, const lg::Theme& theme) override;
    void Draw(lg::Painter& painter, const lg::Theme& theme) override;
    bool TickMotion(float dt) override;
    lg::AutomationControlType AutomationType() const noexcept override {
        return lg::AutomationControlType::ProgressBar;
    }

private:
    float Side() const noexcept;
    SpinnerSize size_ = SpinnerSize::Medium;
    lg::Color color_{0.0f, 0.0f, 0.0f, 0.0f};
    float turn_ = 0.0f;
    bool drawn_ = false;
};

}  // namespace lg
