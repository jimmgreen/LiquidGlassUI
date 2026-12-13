// content_dialog.cpp —— 模态玻璃与表单。所有命中使用实际排布坐标，过渡中也可编辑。
#include "lg/ContentDialog.h"
#include "lg/Button.h"
#include "lg/Label.h"
#include "lg/Scroll.h"
#include "lg/runtime/Tree.h"
#include "pane_glass.h"
#include <algorithm>
#include <cmath>

namespace lg {
namespace detail {

ModalSurface::ModalSurface(float width, Place place)
    : stack_(place == Place::Center ? Add<lg::Scroll>().Add<lg::Column>() : Add<lg::Column>()),
      place_(place), width_(width) {
    SetChildVisibility(0, false);
    stack_.Padding(22.0f, 12.0f).Spacing(12.0f);
}

ModalSurface::~ModalSurface() { Detach(); }

void ModalSurface::Detach() {
    if (glass_) glass_->DetachTop(*this);
    TopDetached();
}

void ModalSurface::TopDetached() {
    glass_ = nullptr;
    open_ = preview_ = false;
    SetChildVisibility(0, false);
    slide_.Snap(0.0f);
    pane_ = {};
    absolute_ = {};
}

void ModalSurface::HidePreview() {
    if (preview_) Detach();
}

bool ModalSurface::Present(bool preview) {
    if (open_ || (preview && preview_)) return false;
    auto* tree = dynamic_cast<rt::Tree*>(HostOf());
    auto* host = FindGlassHost(*this);
    if (!host || !tree) return false;
    // PushModal 会回调触发器的 OnMouseLeave。先结束快览，避免回调摘除刚固定的内容。
    HidePreview();
    WeakRef<ModalSurface> live(this);
    if (!preview && (!tree->PushModal(*this, [this](Point p) -> Control* {
            return glass_ && glass_->CapturesAbove(*this, p) ? glass_ : nullptr;
        }) || !live)) return false;
    // 快速重开时从当前位置折返，并把它提到较晚打开的顶层之上。
    if (glass_) glass_->DetachTop(*this);
    glass_ = host;
    glass_->AttachTop(*this);
    preview_ = preview;
    open_ = !preview;
    SetChildVisibility(0, true);
    // 关闭整个视口的输入，快览里的按钮也不能进入 Tab 序列。
    Child(0).Enabled(!preview);
    if (place_ == Place::Center) static_cast<Scroll&>(Child(0)).ScrollToY(0.0f, false);
    if (preview || instant_ || MotionScale() <= 0.0f) slide_.Snap(1.0f);
    else Animate();
    tree->Layout();
    Arrange({});
    if (preview) return true;
    const auto stops = tree->FocusOrder();
    Control* target = stops.empty() ? this : stops.front();
    if (initial_ && std::find(stops.begin(), stops.end(), initial_.Get()) != stops.end()) target = initial_.Get();
    tree->HostSetFocus(target);
    if (live && open_) tree->EnsureFocusVisible();
    return true;
}

bool ModalSurface::Dismiss() {
    if (!open_) return false;
    open_ = false;
    Child(0).Enabled(false);
    if (instant_ || MotionScale() <= 0.0f || slide_.x <= 0.0f) Detach();
    else Animate();
    if (auto* tree = dynamic_cast<rt::Tree*>(HostOf())) tree->PopModal(*this);
    return true;
}

void ModalSurface::Resize(float width) {
    if (!std::isfinite(width)) return;
    width_ = std::max(180.0f, width);
    Relayout();
}

void ModalSurface::Arrange(const Rect&) {
    absolute_ = glass_ ? glass_->AbsoluteBounds() : Rect{};
    if (absolute_.IsEmpty() || !HostOf()) return;
    const float w = std::min(width_, std::max(1.0f, absolute_.w - 24.0f));
    const float max_h = std::max(1.0f, absolute_.h - 24.0f);
    // 居中弹窗整张滚动。抽屉由标题和操作行先占位，中间的滚动区分配剩余高度。
    const float available = place_ == Place::Center ? rt::kUnbounded : std::max(1.0f, max_h - 20.0f);
    const auto desired = MeasureChildAt(0, {w, available}, HostOf()->HostTheme());
    height_ = place_ == Place::Center ? std::min(desired.h + 20.0f, max_h) : max_h;
    pane_.w = w;
    PlaceViewport();
}

void ModalSurface::PlaceViewport() {
    if (absolute_.IsEmpty()) return;
    const float t = slide_.x;
    pane_.h = height_;
    pane_.y = absolute_.y + (absolute_.h - height_) * 0.5f;
    if (place_ == Place::Center) {
        pane_.x = absolute_.x + (absolute_.w - pane_.w) * 0.5f;
        if (anchor_ && anchor_->HostOf() == HostOf() && anchor_->Visible()) {
            const Rect a = anchor_->AbsoluteBounds();
            constexpr float gap = 10.0f, edge = 12.0f;
            const float left = absolute_.x + edge, top = absolute_.y + edge;
            const float right = std::max(left, absolute_.Right() - edge - pane_.w);
            const float bottom = std::max(top, absolute_.Bottom() - edge - pane_.h);
            if (a.Bottom() + gap <= bottom || a.y - gap - pane_.h >= top) {
                pane_.x = std::clamp(a.x + (a.w - pane_.w) * 0.5f, left, right);
                pane_.y = a.Bottom() + gap <= bottom ? a.Bottom() + gap : a.y - gap - pane_.h;
            } else if (a.x - gap - pane_.w >= left || a.Right() + gap <= right) {
                pane_.x = a.x - gap - pane_.w >= left ? a.x - gap - pane_.w : a.Right() + gap;
                pane_.y = std::clamp(a.y, top, bottom);
            }
        }
        if (!morph_) pane_.y += (1.0f - t) * 24.0f;
    } else {
        const float offset = t * (pane_.w + 12.0f);
        pane_.x = place_ == Place::Left ? absolute_.x - pane_.w + offset : absolute_.Right() - offset;
    }
    SetChildBounds(Child(0), {pane_.x - absolute_.x, pane_.y - absolute_.y + 10.0f,
                              pane_.w, std::max(1.0f, pane_.h - 20.0f)});
    ArrangeChildAt(0);
}

bool ModalSurface::OnAnimate(float dt) {
    if (!glass_ || preview_) return false;
    const float to = open_ ? 1.0f : 0.0f;
    const auto spring = open_ ? kit::SpringParam{19.0f, 0.82f} : kit::SpringParam{31.0f, 1.0f};
    const bool moving = MotionScale() > 0.0f && slide_.Step(to, spring, std::min(dt, 0.05f));
    if (!moving) slide_.Snap(to);
    if (!open_ && !moving) {
        Detach();
        return false;
    }
    PlaceViewport();
    glass_->RepaintTop();
    return moving;
}

void ModalSurface::DrawTop(Painter& painter, const Theme& theme) {
    if (!glass_ || pane_.IsEmpty() || slide_.x <= 0.0f) return;
    for (Control* p = this; p; p = p->Parent())
        if (!p->Visible() || !p->Enabled()) return;
    const float alpha = std::clamp(slide_.x, 0.0f, 1.0f);
    const auto page = PageOf(*this, theme);
    float radius = std::min({30.0f, pane_.w * 0.5f, pane_.h * 0.5f});
    Rect shape = pane_;
    float glass_a = alpha, content_a = alpha;
    const bool morph = morph_ && anchor_ && anchor_->HostOf() == HostOf() && anchor_->Visible();
    if (morph) {
        // 远边领先（带回弹）、近边跟着（平方缓入）：面板像从触发器里倒出来，离开时颈部收细、断开。
        const Rect a = anchor_->AbsoluteBounds();
        const float lead = slide_.x, follow = alpha * alpha;
        const bool below = pane_.y >= a.y;
        auto mix = [](float from, float to, float k) { return from + (to - from) * k; };
        const float x0 = mix(a.x, pane_.x, lead), x1 = mix(a.Right(), pane_.Right(), lead);
        // 近边从锚点的下唇（上方展开时是上唇）出发：锚点上的文字始终露着，面板像从它的边缘涌出来。
        const float lip = a.h * 0.35f;
        const float y0 = below ? mix(a.Bottom() - lip, pane_.y, follow) : mix(a.y, pane_.y, lead);
        const float y1 = below ? mix(a.Bottom(), pane_.Bottom(), lead) : mix(a.y + lip, pane_.Bottom(), follow);
        shape = {x0, y0, std::max(1.0f, x1 - x0), std::max(1.0f, y1 - y0)};
        radius = std::min({mix(a.h * 0.5f, 24.0f, alpha), shape.w * 0.5f, shape.h * 0.5f});
        glass_a = kit::Smooth(0.0f, 0.12f, alpha);
        content_a = kit::Smooth(0.55f, 0.95f, alpha);
    }
    painter.PushClip(absolute_);
    if (!preview_ && dim_ > 0.0f) painter.FillRect(absolute_, {0.0f, 0.0f, 0.0f, alpha * dim_});
    DrawBoxShadow(painter, shape, radius, 18.0f, 54.0f, {0.0f, 0.0f, 0.0f, alpha * (morph ? alpha : 1.0f) * 0.19f});
    pane::Paint(painter, *this, shape, radius, glass_a, page.dark, page.stage, HostMaterial(*this));
    if (content_a > 0.003f) {
        if (morph) painter.PushRoundedClip(shape, radius);
        painter.PushOpacity(content_a);
        rt::DrawControlTree(painter, theme, ChildAt(0), pane_);
        painter.PopOpacity();
        if (morph) painter.PopRoundedClip();
    }
    painter.PopClip();
}

bool ModalSurface::OnKey(uint32_t vk) {
    if (vk != 0x1b || !open_) return false;
    Cancel();
    return true;
}

void ModalSurface::OnMouseDown(Point local, uint32_t buttons) {
    const Point p{absolute_.x + local.x, absolute_.y + local.y};
    if (open_ && dismiss_outside_ && (buttons & rt::kMouseLeft) && !pane_.Contains(p)) Cancel();
}

}  // namespace detail

ContentDialog::ContentDialog()
    : ModalSurface(432.0f),
      title_(stack_.Add<Label>()),
      description_(stack_.Add<Label>()),
      content_(stack_.Add<Column>()),
      cancel_(stack_.Add<Row>().Add<Button>(L"Cancel", GlassSize::Large)),
      confirm_(cancel_.Parent()->Add<Button>(L"Save", GlassSize::Large)) {
    title_.Role(TextRole::Title).Wrap(true).Visible(false);
    description_.Tone(LabelTone::Secondary).Wrap(true).Visible(false);
    content_.Spacing(12.0f).Margin(0.0f, 6.0f);
    static_cast<Row*>(cancel_.Parent())->Spacing(10.0f);
    cancel_.OnClick([this] { Close(); }).Grow();
    confirm_.Tint(tokens::kAccent).OnClick([this] { Confirm(); }).Grow();
}

ContentDialog& ContentDialog::Title(std::wstring_view text) {
    title_.Text(text).Visible(!text.empty());
    AccessibleName(text);
    return *this;
}

ContentDialog& ContentDialog::Description(std::wstring_view text) {
    description_.Text(text).Visible(!text.empty());
    return *this;
}

ContentDialog& ContentDialog::Actions(std::wstring_view cancel, std::wstring_view confirm) {
    cancel_.Text(cancel);
    confirm_.Text(confirm);
    return *this;
}

ContentDialog& ContentDialog::ShowActions(bool visible) {
    cancel_.Parent()->Visible(visible);
    return *this;
}

void ContentDialog::Preview(bool visible) {
    if (visible) Present(true);
    else HidePreview();
}

void ContentDialog::Open() {
    if (!IsOpen()) {
        ++session_;
        Present();
    }
}

bool ContentDialog::Confirm() {
    if (!IsOpen() || validating_) return false;
    // 单行框可能通过 OnSubmit 直接调用 Confirm，隐藏按钮行后同样不能提交。
    if (!cancel_.Parent()->Visible()) {
        Close();
        return false;
    }
    if (validate_) {
        const auto validate = validate_;
        const auto session = session_;
        WeakRef<ContentDialog> live(this);
        validating_ = true;
        bool valid = false;
        try {
            valid = validate();
        } catch (...) {
            if (live) validating_ = false;
            throw;
        }
        if (!live) return false;
        validating_ = false;
        if (!valid || !IsOpen() || session != session_) return false;
    }
    const auto done = closed_;
    if (!Dismiss()) return false;
    if (done) done(true);
    return true;
}

void ContentDialog::Close() {
    if (preview_) { HidePreview(); return; }
    const auto done = closed_;
    if (Dismiss() && done) done(false);
}

bool ContentDialog::OnKey(uint32_t vk) {
    if (vk == 0x0d) {
        Confirm();
        return true;
    }
    return ModalSurface::OnKey(vk);
}

}  // namespace lg
