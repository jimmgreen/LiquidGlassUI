// lg/ContentDialog.h —— 带真实控件树的模态玻璃。把表单放进 Content()，单行输入框可在 OnSubmit 调 Confirm。
#pragma once
#include "GlassHost.h"
#include "Kit.h"

namespace lg {

class Label;
class Button;
class Scroll;

namespace detail {

// 三种模态面共用宿主、输入作用域与滚动视口。控件仍由原树管理，IME、动画、UIA 都走宿主。
class ModalSurface : public lg::Panel, public TopLayer {
public:
    ~ModalSurface() override;
    bool IsOpen() const noexcept { return open_; }
    lg::Rect PaneBounds() const noexcept { return pane_; }

protected:
    enum class Place { Center, Left, Right };
    explicit ModalSurface(float width, Place place = Place::Center);
    bool Present(bool preview = false);
    void HidePreview();
    bool preview_ = false;
    bool instant_ = false;
    bool Dismiss();
    void Resize(float width);
    virtual void Cancel() {}
    bool OnKey(uint32_t vk) override;
    lg::Column& stack_;
    lg::WeakRef<lg::Control> initial_, anchor_;
    Place place_ = Place::Center;
    bool dismiss_outside_ = false;
    float dim_ = 0.30f;
    // 从锚点长出来（DatePicker 的弹出面）：玻璃从锚点的形状流成面板——远边领先、近边跟着，
    // 内容在后半程淡入、裁在玻璃里；关上时沿原路流回锚点。需要 anchor_；不影响其它模态面。
    bool morph_ = false;

private:
    using lg::Panel::Add;
    using lg::Panel::Clear;
    using lg::Panel::Remove;
    lg::Size Measure(lg::Size, const lg::Theme&) override { return {}; }
    void Arrange(const lg::Rect& absolute) override;
    void Draw(lg::Painter&, const lg::Theme&) override {}
    // 普通树只负责布局，视口由顶层画一次。
    lg::Rect MapClipToChildren(const lg::Rect&) const override { return {}; }
    bool HitTransparent() const noexcept override { return !open_; }
    void OnMouseDown(lg::Point local, uint32_t buttons) override;
    bool OnAnimate(float dt) override;
    void DrawTop(lg::Painter& painter, const lg::Theme& theme) override;
    void TopDetached() override;
    void PlaceViewport();
    void Detach();
    lg::GlassHost* glass_ = nullptr;
    lg::Rect pane_{};
    kit::Spring slide_{};
    float width_, height_ = 0.0f;
    bool open_ = false;
};

}  // namespace detail

class ContentDialog final : public detail::ModalSurface {
public:
    ContentDialog();
    lg::Column& Content() noexcept { return content_; }
    ContentDialog& Title(std::wstring_view text);
    ContentDialog& Description(std::wstring_view text);
    ContentDialog& Actions(std::wstring_view cancel, std::wstring_view confirm);
    // 只读详情可隐藏底部按钮行，Enter 和 Esc 均关闭，不触发提交。
    ContentDialog& ShowActions(bool visible);
    // 快览只画内容，不遮暗底图、不进入模态、不接管鼠标和键盘。Open 可直接切到交互模式。
    void Preview(bool visible);
    bool IsPreviewing() const noexcept { return preview_; }
    // 靠近触发器展开，固定时沿用同一位置；未设置或触发器销毁时居中。
    ContentDialog& Anchor(lg::Control& control) { anchor_ = &control; Relayout(); return *this; }
    ContentDialog& Instant(bool enabled = true) { instant_ = enabled; return *this; }
    ContentDialog& Width(float dip) { Resize(dip); return *this; }
    ContentDialog& InitialFocus(lg::Control& control) { initial_ = &control; return *this; }
    ContentDialog& DismissOnOutside(bool enabled) { dismiss_outside_ = enabled; return *this; }
    // 返回 false 时留在表单里。校验器可以显示错误并把焦点移到对应字段。
    ContentDialog& Validate(std::function<bool()> fn) { validate_ = std::move(fn); return *this; }
    ContentDialog& OnClosed(std::function<void(bool)> fn) { closed_ = std::move(fn); return *this; }
    void Open();
    bool Confirm();
    void Close();

private:
    void Cancel() override { Close(); }
    bool OnKey(uint32_t vk) override;
    lg::Label& title_;
    lg::Label& description_;
    lg::Column& content_;
    lg::Button& cancel_;
    lg::Button& confirm_;
    std::function<bool()> validate_;
    std::function<void(bool)> closed_;
    uint64_t session_ = 0;
    bool validating_ = false;
};

}  // namespace lg
