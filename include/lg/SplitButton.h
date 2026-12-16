// lg/SplitButton.h —— 液态玻璃分裂按钮：主动作 + 下拉，两块玻璃像一滴被捏住的水。
//   形体     主钮是胶囊，下拉钮是一颗圆珠，中间留 3 DIP，按 smooth-min 融合：颈部收细但连着（一整滴液体）
//   悬停     指针下的那一半单独鼓起（宽高错相的欠阻尼弹簧），另一半被颈部牵着微微跟动
//   按下     按住的那一半下沉并从按点进光（GLOW）；菜单打开期间下拉珠保持亮起，箭头翻转
//   菜单     库的玻璃弹出菜单（Host::HostPopupMenu），左对齐到主钮下沿
//   Remember 选过的菜单项成为新的主动作（像“最近使用”）
//   Accent   强调色实色玻璃 + 白字；默认清透玻璃
// 高 36（Large 44）。静止零开销。
// Events: OnClick（主钮）、OnPick(index)（菜单项）
// Keys: Enter / Space 主动作，↓ / Alt+↓ / F4 打开菜单
#pragma once
#include "Draw.h"
#include "Glass.h"
#include "Icons.h"
#include <functional>
#include <string>
#include <vector>

namespace lg {

class SplitButton : public GlassOf<SplitButton> {
public:
    explicit SplitButton(std::wstring_view label = {}, lg::Icon icon = lg::Icon::None);
    SplitButton& Label(std::wstring_view label);
    SplitButton& Icon(lg::Icon icon);
    // 菜单项；label 为空 = 分隔线。返回序号。
    int AddItem(std::wstring_view label, std::function<void()> fn = {}, lg::Icon icon = lg::Icon::None);
    SplitButton& Remember(bool remember);   // 选过的项成为主动作
    SplitButton& Accent(bool accent);
    SplitButton& Large(bool large);
    // 强调色玻璃的颜色（Accent(true) 时生效；a = 0 用默认 tokens::kAccent）。
    SplitButton& AccentColor(lg::Color color);
    // 自定义高度（24..44 DIP，紧凑工具条用 30 / 32 / 34）；0 = 按 Large 取 36 / 44。
    SplitButton& Height(float height);
    SplitButton& OnClick(std::function<void()> fn) { click_ = std::move(fn); return *this; }
    SplitButton& OnPick(std::function<void(int)> fn) { pick_ = std::move(fn); return *this; }
    const std::wstring& Label() const noexcept { return label_; }
    int Current() const noexcept { return current_; }    // Remember 时当前主动作对应的项（-1 = 原始主动作）
    int ItemCount() const noexcept { return static_cast<int>(items_.size()); }
    // 程序触发（测试 / 读屏）：主动作、选中菜单项。
    void Invoke();
    void Pick(int index);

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
    lg::CursorShape CursorAt(lg::Point) const override { return lg::CursorShape::Hand; }
    lg::AutomationControlType AutomationType() const noexcept override {
        return lg::AutomationControlType::SplitButton;
    }
    std::wstring AutomationName() const override;

private:
    struct Item {
        std::wstring label;
        lg::Icon icon = lg::Icon::None;
        std::function<void()> fn;
    };
    float H() const noexcept { return height_ > 0.0f ? height_ : large_ ? 44.0f : 36.0f; }
    float TextSize() const noexcept { return large_ ? 15.0f : H() < 34.0f ? 13.0f : 14.0f; }
    lg::Color AccentTone() const noexcept;
    void Lay();                       // 主钮 / 下拉珠的静止矩形（相对控件）
    int HalfAt(lg::Point local) const;   // 0 主钮，1 下拉，-1 外面
    lg::Rect HalfRect(int half) const;    // 带悬停 / 按下变形的绝对矩形
    void OpenMenu();
    lg::Color Ink(const lg::Theme& theme) const;
    lg::Point TextAt() const;

    std::wstring label_;
    lg::Icon icon_ = lg::Icon::None;
    std::wstring base_label_;
    lg::Icon base_icon_ = lg::Icon::None;
    std::vector<Item> items_;
    std::function<void()> click_;
    std::function<void(int)> pick_;
    bool remember_ = false, accent_ = false, large_ = false, menu_open_ = false;
    int current_ = -1;
    int hot_ = -1, down_ = -1;
    TextRun run_;
    lg::Rect main_{}, drop_{};
    float natural_ = 0.0f;
    int menu_tone_ = 0;
    lg::Color accent_color_{0.0f, 0.0f, 0.0f, 0.0f};   // a = 0: tokens::kAccent
    float height_ = 0.0f;
    kit::Spring hx_[2]{}, hy_[2]{}, sink_[2]{}, flip_{}, lit_{};
};

}  // namespace lg
