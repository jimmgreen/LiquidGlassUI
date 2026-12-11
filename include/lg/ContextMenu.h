// lg/ContextMenu.h —— 右键菜单：在点下去的地方凝出一滴玻璃（10 DIP），这滴玻璃就是菜单——
//   用 Menu 的 Grow 开法长成菜单卡（远边领先、近边跟着、内容随后显出），关上时流回那一点再消失。
//   项与 Menu 完全一样：Item（可带图标、快捷键列、destructive）、CheckItem、RadioItem、Label、Separator、Sub / EndSub。
// 用法：ContextArea 包住内容（子级铺满），在区域里任何地方右键都会打开它的 Menu()：
//     auto& area = page.Add<lg::ContextArea>();
//     area.Add<lg::List>() …;
//     area.Menu().Item(L"Copy", lg::Icon::Copy, copy, false, L"Ctrl+C").Separator() …;
//   菜单放不下时翻到点的另一边（Popup 的 Side 规则）。空闲时那滴玻璃不画、不挡指针（零开销）。
// Events: 同 Menu；ContextArea::OnOpening(Point)（打开前回调，可按位置改项目）
// Keys: 同 Menu（打开后 ↑ ↓ Home End、Enter、Esc、→ ← 子菜单、typeahead）
#pragma once
#include "Menu.h"
#include <functional>

namespace lg {

class ContextMenu : public Menu {
public:
    ContextMenu();

protected:
    void Draw(lg::Painter& painter, const lg::Theme& theme) override;
    bool HitTransparent() const noexcept override { return !InTop(); }
    bool Focusable() const noexcept override { return InTop(); }

private:
    friend class ContextArea;
    void OpenHere() { OpenNow(false); }
};

class ContextArea : public lg::PanelOf<ContextArea> {
public:
    ContextArea();

    static constexpr float kDrop = 10.0f;   // 凝出的那滴玻璃

    lg::ContextMenu& Menu() noexcept { return *menu_; }
    // 打开前回调（窗口坐标 DIP 相对本区域）：返回 false 不打开。
    ContextArea& OnOpening(std::function<bool(lg::Point)> fn) {
        opening_ = std::move(fn);
        return *this;
    }
    // 在区域内某点打开（相对本区域，DIP）。
    void OpenAt(lg::Point local);

protected:
    lg::Size Measure(lg::Size available, const lg::Theme& theme) override;
    void Arrange(const lg::Rect& absolute) override;
    bool ShowContextMenu(lg::Point window_dip) override;

private:
    void PlaceChildren();
    lg::ContextMenu* menu_ = nullptr;
    lg::Point at_{};
    std::function<bool(lg::Point)> opening_;
};

}  // namespace lg
