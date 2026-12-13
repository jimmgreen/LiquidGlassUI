// lg/Drawer.h —— 靠边滑入的模态抽屉。内容超过可用高度时自动滚动。
#pragma once
#include "ContentDialog.h"

namespace lg {

enum class DrawerSide : uint8_t { Left, Right };

class Drawer final : public detail::ModalSurface {
public:
    Drawer();
    lg::Column& Content() noexcept { return content_; }
    // 固定在底部的操作行。未使用时不占空间，表单滚动不影响操作按钮。
    lg::Row& Actions();
    Drawer& Title(std::wstring_view text);
    Drawer& Side(DrawerSide side);
    Drawer& Width(float dip) { Resize(dip); return *this; }
    Drawer& DismissOnOutside(bool enabled) { dismiss_outside_ = enabled; return *this; }
    Drawer& InitialFocus(lg::Control& control) { initial_ = &control; return *this; }
    Drawer& OnClosed(std::function<void()> fn) { closed_ = std::move(fn); return *this; }
    void Open();
    void Close();

private:
    void Cancel() override { Close(); }
    lg::Label& title_;
    lg::Scroll& scroll_;
    lg::Column& content_;
    lg::Row* actions_ = nullptr;
    std::function<void()> closed_;
};

}  // namespace lg
