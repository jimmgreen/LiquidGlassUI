// lg/Textarea.h —— 玻璃多行文本框（网站没有，按 Input 的输入框玻璃设计）：
//   玻璃与 Input / Search 的输入框同一组值（3.5px 磨砂、74% 白 / 黑、外缘 13% 黑细线、Card 的投影、饱和度 2），
//   圆角 20（= Medium Input 的半高，单行时看起来和 Input 一样）；按下在按点亮一束白光（LIGHT），指针决定边缘光向。
//   高度随内容长：最少 Rows(3) 行、最多 MaxRows(8) 行（行高 22），超过后在框里滚动；长高时玻璃跟着
//   弹簧（ω18 ζ0.86）伸展，不跳。字 14px medium，占位符 400、50%；内边距 上下 9、左右 16。
//   Label：上方 14px medium，左缩进 16，离框 8。MaxLength(n) > 0 时右下角显示「已输入/上限」（12px，neutral-500，
//   到上限变红 #E5484D）。
// Events: OnTextChanged、OnSubmit（Ctrl+Enter）
// Keys: TextBox 的全部编辑键；Enter 换行；Ctrl+Enter 提交
#pragma once
#include "Draw.h"
#include "Type.h"
#include "GlassPaint.h"
#include "Kit.h"
#include "TextBox.h"
#include <string>

namespace lg {

class Textarea : public lg::TextBox {
public:
    Textarea();
    explicit Textarea(std::wstring_view placeholder, int rows = 3);
    ~Textarea() override;

    Textarea& Placeholder(std::wstring_view text);
    Textarea& Label(std::wstring_view text);
    Textarea& Rows(int rows);        // 最少行数（默认 3）
    Textarea& MaxRows(int rows);     // 最多行数（默认 8；0 = 不限）
    Textarea& Width(float w);        // 默认 360；配合 Grow() 为最小宽度
    Textarea& Limit(size_t n);       // = MaxLength(n) + 右下角计数
    Textarea& Material(const lg::Material& m) {
        material_ = m;
        own_material_ = true;
        Invalidate();
        return *this;
    }

protected:
    lg::Size Measure(lg::Size available, const lg::Theme& theme) override;
    void Prepare(lg::Painter& painter, const lg::Theme& theme) override;
    void Draw(lg::Painter& painter, const lg::Theme& theme) override;
    bool OnAnimate(float dt) override;
    bool OnKey(uint32_t vk) override;
    bool OnChar(wchar_t ch) override;
    void OnMouseDown(lg::Point local, uint32_t buttons) override;
    void OnMouseMove(lg::Point local, uint32_t buttons) override;
    void OnMouseUp(lg::Point local, uint32_t buttons) override;
    void OnMouseEnter() override;
    void OnMouseLeave() override;
    float PadLeft() const override { return kPadX; }
    float PadRight() const override { return kPadX; }
    bool PaintChrome() const noexcept override { return false; }

private:
    static constexpr float kPadX = 16.0f, kPadY = 9.0f, kLine = 22.0f, kFont = type::kBody;
    float Band() const noexcept { return label_text_.empty() ? 0.0f : 28.0f; }
    float Footer() const noexcept { return limit_ > 0 ? 18.0f : 0.0f; }
    float WantedBoxHeight(float width) const;   // 内容决定的框高（不含标签）
    lg::Rect Box() const noexcept;           // 当前（弹簧中）的框，绝对 DIP
    void Restyle();
    void PaintGlass(lg::Painter& painter, const lg::Theme& theme, const lg::Rect& box, bool dark);
    void PaintExtras(lg::Painter& painter, const lg::Theme& theme, bool prepare);

    std::wstring placeholder_text_, label_text_;
    TextRun placeholder_run_, label_run_, count_run_;
    int rows_ = 3, max_rows_ = 8;
    float width_ = 360.0f;
    size_t limit_ = 0;
    lg::Material material_{};
    bool own_material_ = false;
    // 框高弹簧（DIP）；laid_h_ = 最近一次布局给的目标高
    kit::Spring height_{};
    float laid_h_ = 0.0f;
    bool height_placed_ = false, shrinking_ = false;
    // LIGHT 与指针光向
    kit::Spring light_{};
    lg::Point light_at_{}, pointer_{};
    float aim_mix_ = 0.0f;
    bool hover_ = false, holding_ = false;
    int dark_ = -1;
    float laid_pad_top_ = -1.0f;
};

}  // namespace lg
