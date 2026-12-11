// lg/IconView.h —— 库图标单独成控件，三种玻璃形态（与按钮同一套光学和弹簧）：
//   Glyph   纯图标：空状态、列表行首、标题旁。浅页带一道 1px 高光“刻”在玻璃上（与 Divider 同一语言）
//   Bead    清透玻璃珠：圆形透镜托着图标，图标在玻璃里随按压放大；悬停鼓起、按下回弹、光从按点进入
//   Tile    着色玻璃瓦片（实色玻璃，白图标）：模式开关、文件类型、空状态主图；同样会鼓、会弹
// 颜色随 Scheme 与 LabelTone（与 Label 同一套取色）。Bead / Tile 接收指针（只为液态反馈，
// 给了 OnClick 才算按钮）；Glyph 默认不接收指针（有提示时接收）。
// 静止零开销：只在悬停、按压时请求动画时钟。
// Events: OnClick
// Keys: Enter / Space（给了 OnClick 且有焦点时）
#pragma once
#include "Glass.h"
#include "Icons.h"
#include "Label.h"
#include <functional>

namespace lg {

enum class IconStyle : uint8_t { Glyph, Bead, Tile };

class IconView : public GlassOf<IconView> {
public:
    IconView() = default;
    explicit IconView(lg::Icon icon, float size = 16.0f) : icon_(icon), size_(size) {}

    IconView& Glyph(lg::Icon icon);
    lg::Icon Glyph() const noexcept { return icon_; }
    IconView& IconSize(float size);           // 图标边长（DIP），默认 16
    IconView& Stroke(float stroke);           // 视口单位，≤ 0 用默认
    IconView& Tone(LabelTone tone);
    IconView& Ink(lg::Color color);           // a = 0 随 Tone 与 Scheme
    IconView& Engrave(bool value);            // Glyph 的高光刻痕（默认开，只在浅页可见）
    // 清透玻璃珠：pad = 图标到珠子边的距离。
    IconView& Bead(float pad = 9.0f);
    // 着色玻璃瓦片：tint = 着色；pad = 图标到瓦片边的距离；radius < 0 = 边长 × 0.28。
    IconView& Tile(lg::Color tint, float pad = 10.0f, float radius = -1.0f);
    IconView& OnClick(std::function<void()> fn);
    IconStyle Style() const noexcept { return style_; }

protected:
    lg::Size Measure(lg::Size available, const lg::Theme& theme) override;
    void Draw(lg::Painter& painter, const lg::Theme& theme) override;
    bool HitTransparent() const noexcept override { return style_ == IconStyle::Glyph && !HasToolTip() && !click_; }
    bool Focusable() const noexcept override { return static_cast<bool>(click_); }
    void OnMouseDown(lg::Point local, uint32_t buttons) override;
    void OnMouseUp(lg::Point local, uint32_t buttons) override;
    bool OnKey(uint32_t vk) override;
    lg::CursorShape CursorAt(lg::Point) const override {
        return click_ ? lg::CursorShape::Hand : lg::CursorShape::Arrow;
    }
    uint32_t AutomationPatterns() const noexcept override { return click_ ? lg::kPatternInvoke : 0u; }
    bool AutomationInvoke() override;
    lg::AutomationControlType AutomationType() const noexcept override {
        return click_ ? lg::AutomationControlType::Button : lg::AutomationControlType::Image;
    }

private:
    lg::Color InkOf(const lg::Theme& theme) const;
    float Box() const noexcept;               // 珠子 / 瓦片边长（Glyph = 图标边长）
    lg::Rect Rest() const;                    // 静止外形（绝对 DIP）
    float Scale() const noexcept;             // 按压缩放（与按钮同：1 → 1.08）

    lg::Icon icon_ = lg::Icon::None;
    float size_ = 16.0f;
    float stroke_ = 0.0f;
    LabelTone tone_ = LabelTone::Primary;
    lg::Color ink_{0.0f, 0.0f, 0.0f, 0.0f};
    IconStyle style_ = IconStyle::Glyph;
    lg::Color tile_{0.0f, 0.0f, 0.0f, 0.0f};
    float pad_ = 10.0f;
    float tile_radius_ = -1.0f;
    bool engrave_ = true;
    std::function<void()> click_;
};

}  // namespace lg
