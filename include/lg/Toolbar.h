// lg/Toolbar.h —— 液态玻璃工具条（命令条）：一条浮在页面上的磨砂玻璃胶囊（Dialog / Toast / StatusBar 的面玻璃）。
//   命令     Button(icon, label, fn)：只有图标时 36 × 36 的方格，有文字时 px12 图标 18 + 13px medium
//   开关     Toggle(...)：打开时底下凝出一滴强调色实色玻璃（0.6 → 1 倍，ω15 ζ0.6），白色图标；相邻两个打开的
//            开关按 smooth-min 融成一块（像 ButtonGroup 的一整块玻璃）
//   单选组   Choice(group, ...)：同组里选中的是一颗强调色液珠——前头（ω19 ζ0.62）先走，尾巴（ω8.5 ζ0.92）
//            留在原处，两滴融合：相邻被拉成液柱，远处颈部拉断再融回（工具：手形 / 选择 / 缩放）
//   分隔     Separator()：一道短刻痕（Divider 的暗线 + 高光线）
//   悬停     一颗清透玻璃珠在可点项之间滑动并鼓起（欠阻尼），按下从按点进光（GLOW）
//   溢出     放不下的项收进末尾的“…”，点开是库的玻璃弹出菜单（开关 / 单选在右侧打 ✓）
// 尺寸：高 44（Compact 36），内边距 4，项间距 2。静止零开销。
// Events: 各项自己的回调
// Keys: ← → 在项之间移动（跳过分隔），Home / End，Enter / Space 触发
#pragma once
#include "Draw.h"
#include "Glass.h"
#include "Icons.h"
#include <functional>
#include <string>
#include <vector>

namespace lg {

class Toolbar : public GlassOf<Toolbar> {
public:
    Toolbar() = default;
    // 追加项，返回序号。tooltip 为空时用 label（图标项的溢出菜单 / 读屏名称也用它）。
    int Button(lg::Icon icon, std::wstring_view label, std::function<void()> fn, std::wstring_view tooltip = {});
    int Toggle(lg::Icon icon, std::wstring_view label, bool on, std::function<void(bool)> fn,
               std::wstring_view tooltip = {});
    int Choice(int group, lg::Icon icon, std::wstring_view label, bool selected, std::function<void()> fn,
               std::wstring_view tooltip = {});
    Toolbar& Separator();
    Toolbar& Compact(bool compact);
    Toolbar& AccentColor(lg::Color color);
    Toolbar& SetToggle(int index, bool on);          // 不触发回调
    Toolbar& Select(int index);                      // 选中 Choice 项（不触发回调）
    bool IsOn(int index) const noexcept;
    int Selected(int group) const noexcept;          // 组里选中的项序号（-1 = 无）
    int Count() const noexcept { return static_cast<int>(items_.size()); }
    int VisibleCount() const noexcept { return shown_; }   // 没有收进溢出的项数

protected:
    lg::Size Measure(lg::Size available, const lg::Theme& theme) override;
    void Arrange(const lg::Rect& absolute) override;
    void Prepare(lg::Painter& painter, const lg::Theme& theme) override;
    void Draw(lg::Painter& painter, const lg::Theme& theme) override;
    void OnMouseDown(lg::Point local, uint32_t buttons) override;
    void OnMouseUp(lg::Point local, uint32_t buttons) override;
    void OnMouseMove(lg::Point local, uint32_t buttons) override;
    void OnMouseLeave() override;
    bool OnKey(uint32_t vk) override;
    bool TickMotion(float dt) override;
    bool Focusable() const noexcept override { return !items_.empty(); }
    lg::CursorShape CursorAt(lg::Point local) const override;
    lg::AutomationControlType AutomationType() const noexcept override {
        return lg::AutomationControlType::MenuBar;
    }
    std::wstring AutomationName() const override;

private:
    enum class Kind : uint8_t { Command, Toggle, Choice, Separator, Overflow };
    struct Item {
        Kind kind = Kind::Command;
        lg::Icon icon = lg::Icon::None;
        std::wstring label, tooltip;
        int group = -1;
        bool on = false;
        std::function<void()> fn;
        std::function<void(bool)> toggle_fn;
        TextRun run;
        float w = 0.0f;           // 宽（DIP）
        lg::Rect box{};           // 相对控件
        kit::Spring presence{};   // 开关的实色玻璃凝出量
    };
    struct GroupState {
        kit::Spring head{}, tail{}, width{};
        bool placed = false;
    };
    float H() const noexcept { return compact_ ? 36.0f : 44.0f; }
    float Cell() const noexcept { return H() - 8.0f; }
    float WidthOf(Item& it) const;
    void Lay(float width);
    float BarWidth() const noexcept;
    int HitItem(lg::Point local) const;
    bool Clickable(int index) const noexcept;
    void Activate(int index);
    void OpenOverflow();
    GroupState& Group(int g);
    int GroupBlobs(const GroupState& s, lg::Rect out[2]) const;
    void Paint(lg::Painter& painter, const lg::Theme& theme, bool prepare);

    std::vector<Item> items_;
    Item overflow_{};
    std::vector<GroupState> groups_;
    int shown_ = 0;               // 显示的项数（其余进溢出）
    bool has_overflow_ = false;
    bool compact_ = false;
    lg::Color accent_{0.0f, 0.0f, 0.0f, 0.0f};
    int hot_ = -1, down_ = -1, focus_ = -1;   // -2 = 溢出钮
    kit::Spring bx_{}, bw_{}, ba_{};          // 悬停珠：中心 x、宽、显隐
    float laid_w_ = -1.0f;
    float natural_ = 0.0f;
    float used_w_ = 0.0f;
    int menu_tone_ = 0;
};

}  // namespace lg
