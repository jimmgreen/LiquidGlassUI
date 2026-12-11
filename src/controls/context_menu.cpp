// context_menu.cpp —— lg::ContextMenu / lg::ContextArea：在右键处凝出一滴玻璃，长成菜单。
#include "lg/ContextMenu.h"
#include <algorithm>

namespace lg {

ContextMenu::ContextMenu() {
    // 触发器缩成一滴：Grow 开法从这滴玻璃长成菜单卡，关上时流回这一点。
    look_.width = ContextArea::kDrop;
    look_.height = ContextArea::kDrop;
    look_.pad_l = look_.pad_r = 0.0f;
    look_.gap = 0.0f;
    look_.icon_only = true;
    look_.side_offset = 4.0f;
    look_.align_start = true;
    look_.side = PopupSide::Bottom;
}

void ContextMenu::Draw(lg::Painter&, const lg::Theme&) {
    // 空闲：什么都不画（打开与开关动画都在宿主顶层画）。
}

ContextArea::ContextArea() {
    menu_ = &Add<lg::ContextMenu>();
}

lg::Size ContextArea::Measure(lg::Size available, const lg::Theme& theme) {
    lg::Size out{0.0f, 1.0f};
    for (size_t i = 0; i < ChildCount(); ++i) {
        const lg::Size s = MeasureChildAt(i, available, theme);
        if (&Child(i) == menu_) continue;
        out.w = std::max(out.w, s.w);
        out.h = std::max(out.h, s.h);
    }
    if (available.w < 1e5f) out.w = std::max(out.w, available.w);
    return out;
}

void ContextArea::Arrange(const lg::Rect& absolute) {
    lg::Control::Arrange(absolute);
    PlaceChildren();
}

void ContextArea::PlaceChildren() {
    const lg::Rect a = AbsoluteBounds();
    for (size_t i = 0; i < ChildCount(); ++i) {
        if (&Child(i) == menu_) {
            Child(i).SetBounds({at_.x - kDrop * 0.5f, at_.y - kDrop * 0.5f, kDrop, kDrop});
        } else {
            Child(i).SetBounds({0.0f, 0.0f, a.w, a.h});
        }
        ArrangeChildAt(i);
    }
}

void ContextArea::OpenAt(lg::Point local) {
    const lg::Rect a = AbsoluteBounds();
    if (opening_ && !opening_(local)) return;
    if (menu_->IsOpen()) menu_->Close();
    at_ = {std::clamp(local.x, kDrop * 0.5f, std::max(kDrop * 0.5f, a.w - kDrop * 0.5f)),
           std::clamp(local.y, kDrop * 0.5f, std::max(kDrop * 0.5f, a.h - kDrop * 0.5f))};
    PlaceChildren();
    menu_->OpenHere();
    menu_->Focus();   // 打开后才可聚焦（空闲时不进 Tab 序）
}

bool ContextArea::ShowContextMenu(lg::Point window_dip) {
    const lg::Rect a = AbsoluteBounds();
    OpenAt({window_dip.x - a.x, window_dip.y - a.y});
    return true;
}

}  // namespace lg
