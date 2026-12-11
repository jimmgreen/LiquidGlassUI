// lg/Chip.h —— 玻璃标签 / 筛选片（网站没有，按 Button 的清透胶囊设计）：
//   一颗小清透玻璃胶囊（高 Small 24 / Medium 28 / Large 32，字 13 medium，左右 12），可带前置图标。
//   指针在上时胶囊鼓起 4%，按下从按点亮起再鼓（Button 同款弹簧与光）。
//   Selectable(true)：筛选片。选中时一滴强调色（#3291FF）像墨水滴进玻璃，从按点（键盘：中心）向外晕开铺满，
//     字随之变白，前面挤出一个白色的勾（勾的位置从 0 宽长出来，后面的字被推开）；取消时颜色缩回按点。
//   Removable(true)：右边一个 ×。按下 × 后胶囊先收成一颗圆水珠、再缩小蒸发掉，旁边的项顺势滑过来补位，最后触发 OnRemove。
//   Tag = Chip（同一个控件）。
// Events: OnToggle(bool), OnRemove()
// Keys: Space / Enter 切换（Selectable），Delete / Backspace 移除（Removable）
#pragma once
#include "Draw.h"
#include "Glass.h"
#include "Icons.h"
#include <functional>
#include <string>

namespace lg {

class Chip : public GlassOf<Chip> {
public:
    Chip() = default;
    explicit Chip(std::wstring_view text, lg::Icon icon = lg::Icon::None);
    Chip& Text(std::wstring_view text);
    Chip& Icon(lg::Icon icon);
    Chip& Selectable(bool on = true);
    Chip& Selected(bool on);
    bool Selected() const noexcept { return selected_; }
    Chip& Removable(bool on = true);
    Chip& SizeClass(GlassSize size);
    Chip& OnToggle(std::function<void(bool)> fn) {
        toggle_ = std::move(fn);
        return *this;
    }
    Chip& OnRemove(std::function<void()> fn) {
        remove_ = std::move(fn);
        return *this;
    }

protected:
    lg::Size Measure(lg::Size available, const lg::Theme& theme) override;
    void Prepare(lg::Painter& painter, const lg::Theme& theme) override;
    void Draw(lg::Painter& painter, const lg::Theme& theme) override;
    void OnMouseDown(lg::Point local, uint32_t buttons) override;
    void OnMouseUp(lg::Point local, uint32_t buttons) override;
    void OnMouseMove(lg::Point local, uint32_t buttons) override;
    void OnMouseEnter() override;
    void OnMouseLeave() override;
    bool OnKey(uint32_t vk) override;
    bool TickMotion(float dt) override;
    bool Focusable() const noexcept override { return selectable_ || removable_; }
    lg::CursorShape CursorAt(lg::Point local) const override;
    lg::AutomationControlType AutomationType() const noexcept override {
        return selectable_ ? lg::AutomationControlType::CheckBox : lg::AutomationControlType::Text;
    }
    std::wstring AutomationName() const override { return text_; }
    int AutomationToggleState() const noexcept override { return selectable_ ? (selected_ ? 1 : 0) : -1; }
    bool AutomationToggle() override;

private:
    float Height() const noexcept;
    float FontSize() const noexcept { return size_ == GlassSize::Small ? 12.0f : (size_ == GlassSize::Medium ? 13.0f : 14.0f); }
    float IconSize() const noexcept { return size_ == GlassSize::Small ? 12.0f : 14.0f; }
    float NaturalWidth() const;         // 当前（勾展开程度下）的完整宽度
    lg::Rect Capsule() const;        // 当前胶囊（绝对，含收缩）
    lg::Rect CloseRect() const;      // × 的圆（绝对）
    bool InClose(lg::Point local) const;
    void Flip(lg::Point origin_local);
    void StartRemove();
    void PaintContent(lg::Painter& painter, const lg::Theme& theme, bool prepare);

    std::wstring text_;
    lg::Icon icon_ = lg::Icon::None;
    bool selectable_ = false, selected_ = false, removable_ = false;
    GlassSize size_ = GlassSize::Medium;
    TextRun run_;
    kit::Spring dye_{};                 // 0..1 墨水晕开
    kit::Spring check_{};               // 0..1 勾挤出来
    kit::Spring swell_{};
    kit::Spring gone_{};                // 0..1 蒸发
    bool removing_ = false, removed_ = false;
    lg::Point dye_origin_{};         // 本地
    bool close_hot_ = false, close_down_ = false;
    std::function<void(bool)> toggle_;
    std::function<void()> remove_;
};

using Tag = Chip;

}  // namespace lg
