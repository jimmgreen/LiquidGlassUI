// lg/Button.h —— 玻璃按钮（网站 GlassButton / GlassLayer）：
//   悬停：宽高各走一根欠阻尼弹簧（17/0.42、12/0.34）错相膨胀 0.08×高度，整体放大 1.04；
//   按下：1.08、斜面 50.4→62、折射 44→37，按点进光（GLOW）+ 白光（LIGHT）；
//   按住拖动：跟随一小段并沿拉拽方向拉长（PULL，可 Pull(false) 关闭）。
// 尺寸（glass-button.tsx sizes）：高 32/40/48/64，左右内边距 16/20/24/32，图文间距 6/8/8/10，
//   字号 13/14/15/18（Geist semibold），图标 14/16/18/20；图标默认在文字后（iconPosition end）。
// 文字色跟随玻璃明暗（清透：浅页 neutral-900、暗页白；实色：按色块亮度取黑/白），可 Ink 覆盖。
// 安静（Quiet(true)，工具条 / 工具坞里的图标钮）：静止时没有玻璃、只有图标与文字；指针靠近时一滴清透玻璃
//   从中心凝出（0.72 → 1 倍，弹簧 ω15 ζ0.62，带一点回弹），离开时缩回消失；按下照常。
// 选中（Selected(true, 色)）：安静钮常驻一滴实色玻璃（色 a = 0 时为宿主材质的磨砂玻璃）——换选时旧的那滴缩回、
//   新的那滴凝出；文字/图标按实色亮度取黑/白。非安静钮的 Selected 只换成实色玻璃。
// Events: OnClick
// Keys: Enter / Space 触发
#pragma once
#include "Draw.h"
#include "Glass.h"
#include <functional>
#include <string>

namespace lg {

class Button : public GlassOf<Button> {
public:
    Button() = default;
    explicit Button(std::wstring_view text, GlassSize size = GlassSize::Medium)
        : text_(text), size_(size) {}

    Button& Text(std::wstring_view text);
    const std::wstring& Text() const noexcept { return text_; }
    Button& SizeClass(GlassSize size);
    // 图标（网站 icon / iconPosition，默认在文字后）。只有图标没有文字时为正圆按钮。
    Button& Icon(lg::Icon icon, bool at_end = true);
    lg::Icon IconId() const noexcept { return icon_; }
    // 文字/图标颜色覆盖（a = 0 恢复自动）。
    Button& Ink(lg::Color color);
    // 网站 pull：按住拖动时玻璃跟随指针（默认开）。
    Button& Pull(bool enabled) {
        pull_enabled_ = enabled;
        return *this;
    }
    Button& Quiet(bool quiet = true);
    bool IsQuiet() const noexcept { return quiet_; }
    Button& Selected(bool selected, lg::Color tint = {0.0f, 0.0f, 0.0f, 0.0f});
    bool IsSelected() const noexcept { return selected_; }
    Button& OnClick(std::function<void()> handler) {
        click_ = std::move(handler);
        return *this;
    }

protected:
    lg::Size Measure(lg::Size available, const lg::Theme& theme) override;
    void Prepare(lg::Painter& painter, const lg::Theme& theme) override;
    void Draw(lg::Painter& painter, const lg::Theme& theme) override;
    void OnMouseDown(lg::Point local, uint32_t buttons) override;
    void OnMouseUp(lg::Point local, uint32_t buttons) override;
    void OnMouseMove(lg::Point local, uint32_t buttons) override;
    bool TickMotion(float dt) override;
    bool OnKey(uint32_t vk) override;
    bool Focusable() const noexcept override { return true; }
    lg::CursorShape CursorAt(lg::Point) const override { return lg::CursorShape::Hand; }
    lg::AutomationControlType AutomationType() const noexcept override {
        return lg::AutomationControlType::Button;
    }
    uint32_t AutomationPatterns() const noexcept override { return lg::kPatternInvoke; }
    std::wstring AutomationName() const override {
        return accessible_name_.empty() ? text_ : accessible_name_;
    }
    bool AutomationInvoke() override;

private:
    struct Metrics {
        float h, px, gap, font, icon;
    };
    static Metrics MetricsOf(GlassSize size) noexcept;
    lg::Rect GlassRect() const;
    lg::Color InkColor(const lg::Theme& theme) const;
    // 内容（图标 + 文字）在静止矩形中的布局。
    void LayoutContent(lg::Rect& icon_box, lg::Point& text_at) const;
    // 压内容变换（平移 + 缩放），返回压栈次数；Prepare 与 Draw 共用。
    int PushContent(lg::Painter& painter) const;

    std::wstring text_;
    GlassSize size_ = GlassSize::Medium;
    lg::Icon icon_ = lg::Icon::None;
    bool icon_end_ = true;
    lg::Color ink_{0.0f, 0.0f, 0.0f, 0.0f};
    TextRun label_;
    std::function<void()> click_;
    bool pull_enabled_ = true;
    kit::Spring scale_{1.0f, 0.0f};
    // 安静钮：玻璃出现量（悬停 / 按下 / 选中 → 1）与选中量（实色玻璃的份额）。
    float PresenceTarget() const noexcept;
    lg::Material DrawMaterial() const;
    bool quiet_ = false;
    bool selected_ = false;
    lg::Color selected_tint_{0.0f, 0.0f, 0.0f, 0.0f};
    kit::Spring presence_{1.0f, 0.0f};
    kit::Spring chosen_{0.0f, 0.0f};
    kit::PullState pull_{};
    lg::Point down_at_{};
};

} // namespace lg
