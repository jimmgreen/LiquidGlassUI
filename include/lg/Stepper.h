// lg/Stepper.h —— 玻璃数字步进器（网站没有，按 Button 的玻璃 + 液体手感设计）：
//   一颗清透玻璃胶囊（h 36；Small 28 / Large 44），左 −、中间数值（15px semibold，等宽数字）、右 +。
//   按 − / +：那一半玻璃从按点亮起、整颗胶囊微微膨胀；数值像里程表一样滚动 —— 旧数朝外滑走并淡出，新数从
//   另一侧滑进来、稍稍冲过头再回位（+ 从下往上，− 从上往下）。按住 0.4 s 后连续步进并逐渐加快。
//   到了边界那一侧的符号变淡；仍然去按，胶囊会朝那一侧被拉长一下又弹回（“到头了”的手感），数值不变。
//   Label(文字)：胶囊左边一行 13px medium 标签 + 可选描述（与 Switch / Checkbox 一致）。
// Events: OnChange(int)
// Keys: ↑ → +1 步，↓ ← −1 步，PageUp / PageDown ±10 步，Home / End 最小 / 最大
#pragma once
#include "Draw.h"
#include "Glass.h"
#include <functional>
#include <string>

namespace lg {

class Stepper : public GlassOf<Stepper> {
public:
    explicit Stepper(int value = 0, int minimum = 0, int maximum = 99);
    Stepper& Value(int value);
    int Value() const noexcept { return value_; }
    Stepper& Range(int minimum, int maximum);
    Stepper& Step(int step);
    Stepper& Suffix(std::wstring_view suffix);   // 数值后面的单位（如 L"%"、L" kg"）
    Stepper& Label(std::wstring_view label, std::wstring_view description = {});
    Stepper& SizeClass(GlassSize size);
    Stepper& Width(float w);                     // 胶囊宽（默认 Small 104 / Medium 128 / Large 152）
    Stepper& OnChange(std::function<void(int)> fn) {
        change_ = std::move(fn);
        return *this;
    }

protected:
    lg::Size Measure(lg::Size available, const lg::Theme& theme) override;
    void Prepare(lg::Painter& painter, const lg::Theme& theme) override;
    void Draw(lg::Painter& painter, const lg::Theme& theme) override;
    void OnMouseDown(lg::Point local, uint32_t buttons) override;
    void OnMouseUp(lg::Point local, uint32_t buttons) override;
    void OnMouseMove(lg::Point local, uint32_t buttons) override;
    void OnMouseLeave() override;
    bool OnKey(uint32_t vk) override;
    bool TickMotion(float dt) override;
    bool Focusable() const noexcept override { return true; }
    lg::CursorShape CursorAt(lg::Point local) const override;
    lg::AutomationControlType AutomationType() const noexcept override {
        return lg::AutomationControlType::Slider;
    }
    std::wstring AutomationValue() const override { return std::to_wstring(value_) + suffix_; }

private:
    float Height() const noexcept;
    float CapsuleWidth() const noexcept;
    lg::Rect Capsule() const;         // 静止胶囊（绝对）
    int SideAt(lg::Point local) const;   // -1 = −，+1 = +，0 = 中间 / 外面
    bool Bump(int dir, int steps);       // 走一步（或几步）；到头时拉一下，返回是否变了
    void PaintContent(lg::Painter& painter, const lg::Theme& theme, bool prepare);

    int value_ = 0, min_ = 0, max_ = 99, step_ = 1;
    std::wstring suffix_, label_, description_;
    LabelBlock label_block_;
    GlassSize size_ = GlassSize::Medium;
    float width_ = 0.0f;
    TextRun now_run_, old_run_;
    std::wstring old_text_;
    int roll_dir_ = 0;                   // 最近一次滚动方向
    kit::Spring roll_{};                 // 1 → 0：新数从一侧滑进来
    kit::Spring nudge_{};                // 到头时朝那一侧拉一下（DIP）
    int held_ = 0;                       // 正按住的一侧
    float hold_t_ = 0.0f, repeat_t_ = 0.0f;
    int repeats_ = 0;
    std::function<void(int)> change_;
};

}  // namespace lg
