// lg/NavigationView.h —— 液态玻璃导航窗格：贴在页面左侧的一整块磨砂玻璃（Toolbar / Dialog 的面玻璃）。
//   顶栏     汉堡钮 + 标题；点汉堡在展开（默认 248）与收起（56，只剩图标）之间切换，宽度走弹簧（ω14 ζ0.86），
//            文字随宽度淡出、被玻璃边裁掉，父级每帧跟着重排
//   项       图标 18 + 13.5px medium 文字，行高 40；Section(...) 是一行小标题（收起时变成一道短刻痕）；
//            FooterItem(...) 钉在窗格底部（设置 / 账户）
//   选中     一块清透凸起玻璃垫在选中行下，欠阻尼滑过去（ω17 ζ0.62）；左缘一滴强调色液珠——前头（ω19 ζ0.62）
//            先走，尾巴（ω8.5 ζ0.92）留在原处，两滴之间拉成液柱，远了颈部断开再融回；选中项图标染强调色
//   悬停     一层很淡的霜跟着指针在行之间滑，按下略收
//   角标     SetBadge(index, n)：展开时行尾一枚强调色小胶囊（n），收起时图标右上角一颗小点
// 尺寸：宽 248 / 56（Bounded 时不超过可用宽），高 Height(...)（默认按内容）。静止零开销。
// Events: OnSelect(index)、OnToggle(expanded)
// Keys: ↑ ↓ 在可选项之间选，Home / End，← 收起，→ 展开
#pragma once
#include "Draw.h"
#include "Glass.h"
#include "Icons.h"
#include <functional>
#include <string>
#include <vector>

namespace lg {

class NavigationView : public GlassOf<NavigationView> {
public:
    NavigationView() = default;
    // 追加一项，返回序号（Select / SetBadge 用）。
    int Item(lg::Icon icon, std::wstring_view label);
    int FooterItem(lg::Icon icon, std::wstring_view label);   // 钉在底部
    NavigationView& Section(std::wstring_view label);         // 小标题（不可选）
    NavigationView& Title(std::wstring_view title);           // 顶栏标题（汉堡钮右侧）
    NavigationView& Select(int index);                         // 不触发回调
    NavigationView& Expanded(bool expanded);                   // 不触发回调；带动画
    NavigationView& ExpandedWidth(float width);                // 默认 248
    NavigationView& Height(float height);                      // 0 = 按内容
    NavigationView& SetBadge(int index, int count);            // 0 = 去掉
    NavigationView& AccentColor(lg::Color color);
    NavigationView& OnSelect(std::function<void(int)> fn) { select_ = std::move(fn); return *this; }
    NavigationView& OnToggle(std::function<void(bool)> fn) { toggle_ = std::move(fn); return *this; }
    int Selected() const noexcept { return selected_; }
    bool IsExpanded() const noexcept { return expanded_; }
    int Count() const noexcept { return static_cast<int>(rows_.size()); }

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
    bool Focusable() const noexcept override { return true; }
    lg::CursorShape CursorAt(lg::Point local) const override;
    lg::AutomationControlType AutomationType() const noexcept override { return lg::AutomationControlType::List; }
    std::wstring AutomationName() const override;
    int AutomationItemCount() const noexcept override { return Count(); }
    std::wstring AutomationItemName(int i) const override;
    int AutomationSelectedIndex() const noexcept override { return selected_; }
    bool AutomationSelectIndex(int i) override;

private:
    struct Row {
        bool section = false, footer = false;
        lg::Icon icon = lg::Icon::None;
        std::wstring label;
        int badge = 0;
        TextRun run, badge_run;
        float y = 0.0f, h = 0.0f;   // 相对控件
    };
    static constexpr int kToggle = 1000;   // 汉堡钮的虚拟序号
    float Width() const noexcept;          // 此刻的窗格宽（随展开弹簧）
    float NaturalHeight() const noexcept;
    void Lay();
    lg::Rect RowRect(int i) const;         // 相对控件；行内留边
    lg::Rect ToggleRect() const;
    int HitRow(lg::Point local) const;
    bool Selectable(int i) const noexcept;
    void Choose(int i, bool notify);
    void SetExpanded(bool expanded, bool notify);
    void Paint(lg::Painter& painter, const lg::Theme& theme, bool prepare);

    std::vector<Row> rows_;
    std::wstring title_;
    TextRun title_run_;
    int selected_ = -1, hot_ = -1, down_ = -1;
    bool expanded_ = true, placed_ = false;
    float expanded_w_ = 248.0f, height_ = 0.0f, laid_h_ = -1.0f;
    lg::Color accent_{0.0f, 0.0f, 0.0f, 0.0f};
    kit::Spring open_{1.0f, 0.0f};        // 1 = 展开
    kit::Spring pad_y_{}, head_{}, tail_{};   // 选中垫（行中心 y）、强调色液珠前头 / 尾巴
    kit::Spring hy_{}, ha_{};               // 悬停霜：中心 y、显隐
    std::function<void(int)> select_;
    std::function<void(bool)> toggle_;
};

}  // namespace lg
