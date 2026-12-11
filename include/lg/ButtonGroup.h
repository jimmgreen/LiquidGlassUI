// lg/ButtonGroup.h —— 按钮组（网站 GlassButtonGroup）：相关操作在同一块液态玻璃里。
// 所有项共用一枚透镜：指针指向任意一项，整块玻璃膨胀；按下一项，整块长大（与 Button 同一套
// 弹簧/光）。默认 material = tinted 白色玻璃（浅/暗页都是白，字 neutral-900）；
// Material(Clear) 改为折射背后页面。
// Split() 开始一个新的“嵌套组”：各组是独立的玻璃，相距 Gap()（默认 8），靠近处按 COHESION 融合；
// BodyTint / BodyClear 只改当前这块玻璃（网站内层 GlassButtonGroup 的 className / material）。
// 项：
//   Item(text)            文字按钮
//   Item(icon, text)      图标 + 文字
//   IconItem(icon, name)  方形图标按钮（网站 className="px-0"；name 只作无障碍名）
//   Reveal(icon, word)    图标；指针/键盘焦点在上时词从旁边展开（320ms），玻璃随之变宽；
//                         open = true 相当于 --glass-open: 1（始终展开）
//   Text(text, icon)      不是按钮的文字（medium，70% 不透明）
//   Separator()           细线（20%，随方向转）
// Vertical(true)：竖排（网站 orientation="vertical"），圆角 16/20/24。
// Events: 每项 OnClick
// Keys: ←/→（竖排 ↑/↓）在项之间移动（循环），Enter/Space 触发
#pragma once
#include "Draw.h"
#include "Glass.h"
#include "Icons.h"
#include <functional>
#include <string>
#include <vector>

namespace lg {

class ButtonGroup : public GlassOf<ButtonGroup> {
public:
    ButtonGroup();

    ButtonGroup& Item(std::wstring_view text, std::function<void()> handler = {});
    ButtonGroup& Item(lg::Icon icon, std::wstring_view text, std::function<void()> handler = {});
    ButtonGroup& IconItem(lg::Icon icon, std::wstring_view name, std::function<void()> handler = {});
    ButtonGroup& Reveal(lg::Icon icon, std::wstring_view word, std::function<void()> handler = {}, bool open = false);
    ButtonGroup& Text(std::wstring_view text, lg::Icon icon = lg::Icon::None);
    ButtonGroup& Separator();
    ButtonGroup& ItemEnabled(size_t index, bool enabled);   // 网站 disabled：40% 不透明、不可点
    ButtonGroup& Split();   // 之后的项属于新的一块玻璃（嵌套组）
    // 当前玻璃的实色与字色（网站 className="bg-… text-…"）；dark_* 为暗页取值（dark:bg-…），a = 0 表示同浅页。
    ButtonGroup& BodyTint(lg::Color fill, lg::Color ink, lg::Color dark_fill = {0, 0, 0, 0}, lg::Color dark_ink = {0, 0, 0, 0});
    ButtonGroup& BodyClear();   // 当前玻璃 material="clear"
    ButtonGroup& SizeClass(GlassSize size);   // Small / Medium / Large（项高 28 / 32 / 40）
    ButtonGroup& Vertical(bool vertical = true);
    ButtonGroup& Gap(float gap);              // 嵌套组之间的间距（默认 8）
    size_t ItemCount() const noexcept { return items_.size(); }

protected:
    lg::Size Measure(lg::Size available, const lg::Theme& theme) override;
    void Prepare(lg::Painter& painter, const lg::Theme& theme) override;
    void Draw(lg::Painter& painter, const lg::Theme& theme) override;
    void OnMouseMove(lg::Point local, uint32_t buttons) override;
    void OnMouseLeave() override;
    void OnMouseDown(lg::Point local, uint32_t buttons) override;
    void OnMouseUp(lg::Point local, uint32_t buttons) override;
    void OnFocusChanged(bool focused) override;
    bool OnKey(uint32_t vk) override;
    bool TickMotion(float dt) override;
    bool Focusable() const noexcept override { return true; }
    lg::CursorShape CursorAt(lg::Point local) const override {
        return HitIndex(local) >= 0 ? lg::CursorShape::Hand : lg::CursorShape::Arrow;
    }
    lg::AutomationControlType AutomationType() const noexcept override {
        return lg::AutomationControlType::Group;
    }

private:
    enum class Kind : uint8_t { Button, Text, Separator };
    struct Item_ {
        Kind kind = Kind::Button;
        std::wstring text;           // 按钮文字 / 展开词 / 文本
        lg::Icon icon = lg::Icon::None;
        bool square = false;         // IconItem：px-0，宽 = 高
        bool reveal = false;
        bool keep_open = false;      // --glass-open: 1
        bool enabled = true;
        std::function<void()> click;
        int body = 0;
        TextRun run;
        float open = 0.0f;           // 展开进度（线性 0..1，绘制时过缓动）
        float x = 0.0f, y = 0.0f;    // 相对控件（当前布局）
        float w = 0.0f, h = 0.0f;
    };
    struct Body_ {
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;   // 相对控件（当前布局）
        bool has_tint = false, clear = false;
        lg::Color fill{}, ink{}, dark_fill{}, dark_ink{};
        kit::Spring hover_x{}, hover_y{}, press{}, scale{1.0f, 0.0f};
    };
    float ItemHeight() const noexcept;
    float BodyPad() const noexcept;
    float ItemPad() const noexcept;
    float ItemGap() const noexcept;
    float IconSize() const noexcept;
    float FontSize() const noexcept;
    float RuleLength() const noexcept;
    float Corner() const noexcept;
    float Eased(const Item_& it) const noexcept;
    float ItemExtent(Item_& it, bool fully_open);   // 主轴长度（横排为宽）
    void Layout();
    lg::Rect BodyGlass(size_t b) const;   // 当前（膨胀后）玻璃，绝对 DIP
    float BodyRadius(size_t b, const lg::Rect& glass) const;
    lg::Material BodyMaterial(size_t b) const;
    lg::Color BodyInk(size_t b, const lg::Theme& theme) const;
    int HitIndex(lg::Point local) const;
    int BodyAt(lg::Point local) const;
    void PaintItems(lg::Painter& painter, const lg::Theme& theme, bool prepare);
    void Step(int dir);

    std::vector<Item_> items_;
    std::vector<Body_> bodies_;
    GlassSize size_ = GlassSize::Medium;
    bool vertical_ = false;
    float gap_ = 8.0f;
    float span_ = 0.0f;       // 预留的主轴长度（全部展开）
    int hot_ = -1;
    int down_ = -1;
    int hot_body_ = -1;
    int down_body_ = -1;
    int focus_ = 0;
    std::vector<GlassShape> scratch_;
};

} // namespace lg
