// lg/Tabs.h —— 玻璃分段控件（网站 GlassTabs + GlassLens）：浅色胶囊轨道（黑 5% / 白 8%，内边距 4、
// 间距 4），选中项是平的白色（暗色 #404040）高亮。换选时高亮离开原位，膨胀成清透玻璃
// （宽 +12%、高 +35%），弯折并放大经过的选项，落位后变回平的高亮并闪一下光。
// 按住选中项：透镜原地张开，可拖动，松开选中最近一项；按住其他项超过 100ms：玻璃从按点长出，
// 松开即选中；快速点击：透镜滑过去。透镜覆盖处标签呈选中色，其余呈各自颜色（按透镜形状切开）。
// Events: OnSelect(int)
// 每项可带图标（Item(text, icon)，图标 14/16/16、间距 6/6/8）；Vertical(true) 竖排（网站 orientation="vertical"，
// 圆角 18/20/24，透镜上下拖动）。
// Keys: ← → / ↑ ↓ 切换（立即到位）
#pragma once
#include "Draw.h"
#include "Glass.h"
#include "Icons.h"
#include <functional>
#include <initializer_list>
#include <string>
#include <vector>

namespace lg {

class Tabs : public GlassOf<Tabs> {
public:
    Tabs() = default;
    Tabs(std::initializer_list<std::wstring_view> items, int selected = 0);
    Tabs& Items(std::initializer_list<std::wstring_view> items);
    Tabs& Item(std::wstring_view text, lg::Icon icon = lg::Icon::None);   // 追加一项
    Tabs& Vertical(bool vertical = true);
    Tabs& Select(int index);
    int Selected() const noexcept { return selected_; }
    Tabs& SizeClass(GlassSize size);              // Small 28 / Medium 32 / Large 40 DIP 每项
    Tabs& HighlightColor(lg::Color color);     // 选中高亮 = 透镜颜色（默认白 / #404040）
    // 高亮的圆角 = 透镜的圆角（GlassLens 合约：rounded-full 胶囊滑动，rounded-lg 圆角矩形滑动，
    // 圆角随透镜膨胀一起长；方角透镜的弯折带 = bevel × 0.35）。负数 = 胶囊（默认）。轨道圆角取 r + 内边距（同心）。
    Tabs& HighlightCorner(float radius);
    // 选中项标签色（默认 neutral-900 / 白）。清透透镜下标签取选中色——只在选中色在轨道上读得不比
    // 自己的颜色差时（对比度）；否则保持自己的颜色（白字深色高亮放在浅色轨道上即如此）。
    Tabs& SelectedInk(lg::Color light, lg::Color dark);
    Tabs& OnSelect(std::function<void(int)> handler) {
        select_ = std::move(handler);
        return *this;
    }

protected:
    lg::Size Measure(lg::Size available, const lg::Theme& theme) override;
    void Arrange(const lg::Rect& absolute) override;
    void Prepare(lg::Painter& painter, const lg::Theme& theme) override;
    void Draw(lg::Painter& painter, const lg::Theme& theme) override;
    void OnMouseDown(lg::Point local, uint32_t buttons) override;
    void OnMouseMove(lg::Point local, uint32_t buttons) override;
    void OnMouseUp(lg::Point local, uint32_t buttons) override;
    bool OnKey(uint32_t vk) override;
    bool TickMotion(float dt) override;
    float PressTarget() const override { return 0.0f; }   // 透镜的按压弹簧自己管
    bool Focusable() const noexcept override { return true; }
    lg::CursorShape CursorAt(lg::Point) const override { return lg::CursorShape::Hand; }
    lg::AutomationControlType AutomationType() const noexcept override {
        return lg::AutomationControlType::Tab;
    }
    uint32_t AutomationPatterns() const noexcept override { return lg::kPatternSelection; }
    int AutomationSelectedIndex() const noexcept override { return selected_; }
    int AutomationItemCount() const noexcept override { return static_cast<int>(items_.size()); }
    bool AutomationSelectIndex(int index) override;
    std::wstring AutomationItemName(int index) const override;

private:
    struct Seg {
        std::wstring text;
        lg::Icon icon = lg::Icon::None;
        float natural = 0.0f;   // 内容宽（图标 + 间距 + 文字）
        TextRun run;            // Geist semibold 12/13/14（glass-tabs.tsx sizes）
        float x = 0.0f, y = 0.0f;   // 段中心（相对控件）
        float w = 0.0f, h = 0.0f;
    };
    struct Box {
        float x, y, w, h;      // 中心与尺寸（相对控件）
    };
    void Layout();
    float ItemH() const noexcept;
    float PadX() const noexcept;
    float FontSize() const noexcept;
    Box SegBox(int i) const;
    lg::Rect SegRect(int i) const;   // 绝对
    int Nearest(float main) const;                 // main：主轴坐标（横排 x，竖排 y）
    float Main(lg::Point p) const noexcept { return vertical_ ? p.y : p.x; }
    float SegMain(int i) const noexcept;
    Box DragBox(float main) const;                 // 主轴夹在首末项之间、尺寸取最近项
    float Corner() const noexcept;                 // 轨道圆角
    float IconSize() const noexcept;
    float ContentGap() const noexcept;
    void ContentRects(int i, lg::Rect& icon, lg::Rect& text) const;
    void Place(const Box& b);
    void Start();
    void Stop();
    void Choose(int index, bool slide);
    bool LensVisible() const noexcept { return active_ && bud_.x >= 0.02f; }
    lg::Rect LensRect() const;       // 绝对
    lg::Color HighlightOf(bool dark) const;
    lg::Color SelInk(bool dark) const;
    lg::Color Through(bool dark, lg::Color track, lg::Color own) const;   // 透镜下标签色
    float HlCorner(float w, float h) const noexcept;   // 静止高亮圆角
    float LensCorner(const lg::Rect& lens) const noexcept;

    std::vector<Seg> items_;
    bool vertical_ = false;
    int selected_ = 0;
    GlassSize size_ = GlassSize::Medium;
    lg::Color highlight_{0.0f, 0.0f, 0.0f, 0.0f};
    lg::Color sel_ink_light_{0.0f, 0.0f, 0.0f, 0.0f}, sel_ink_dark_{0.0f, 0.0f, 0.0f, 0.0f};
    float hl_corner_ = -1.0f;
    // 透镜（glass-lens.tsx）
    bool active_ = false, apart_ = false, leaving_ = false, was_traveling_ = false;
    bool lens_pressed_ = false, moved_ = false, by_key_ = false, have_drag_ = false;
    int down_index_ = -1;
    float down_x_ = 0.0f, drag_x_ = 0.0f;
    float hold_ = 0.0f, grace_ = 0.0f, fade_ = 1.0f;   // 计时（秒）与高亮不透明度
    kit::Spring mx_{}, my_{}, mw_{}, mh_{}, lp_{}, bud_{1.0f, 0.0f};
    lg::Rect lens_rect_{};
    std::function<void(int)> select_;
};

} // namespace lg
