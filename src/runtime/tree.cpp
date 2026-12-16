// tree.cpp —— lg::rt::Tree：控件树宿主（布局、绘制、脏区、动画、输入路由、焦点）。
#include "lg/runtime/Tree.h"
#include "lg/runtime/Painter.h"
#include "lg/runtime/Panel.h"
#include "lg/runtime/ScrollViewer.h"

#include <algorithm>

namespace lg::rt {
namespace {
constexpr uint32_t kVkTab = 0x09;
}

Tree::Tree() : theme_(MakeTheme()) {}

Tree::~Tree() {
    // 先摘宿主再析构：控件析构过程中的 Invalidate / Forget 不再回到这里。
    if (edit_menu_) Control::BindHostRecursive(edit_menu_.get(), nullptr);
    if (root_) Control::BindHostRecursive(root_.get(), nullptr);
    if (root_borrowed_) (void)root_.release();
    hovered_ = captured_ = focused_ = focus_restore_ = nullptr;
    animating_.clear();
    parked_.clear();
}

void Tree::SetRoot(std::unique_ptr<Control> root) {
    if (root_) {
        HostForget(root_.get());
        Control::BindHostRecursive(root_.get(), nullptr);
    }
    if (root_borrowed_) (void)root_.release();
    root_borrowed_ = false;
    root_ = std::move(root);
    if (root_) Control::BindHostRecursive(root_.get(), this);
    HostRelayout();
}

void Tree::SetBorrowedRoot(Control* root) {
    SetRoot(nullptr);
    if (!root) return;
    root_.reset(root);
    root_borrowed_ = true;
    Control::BindHostRecursive(root, this);
    HostRelayout();
}

Size Tree::MeasureRoot(float width) {
    if (!root_) return {};
    return root_->Measure({width, 100000.0f}, root_->EffectiveTheme(theme_));
}

void Tree::SetTheme(const Theme& theme) {
    theme_ = theme;
    HostRelayout();
}

void Tree::SetClientSize(Size client) {
    if (client.w == client_.w && client.h == client_.h) return;
    if (edit_menu_) DismissEditMenu();
    client_ = client;
    HostRelayout();
}

void Tree::Layout() {
    if (edit_menu_ && (!focused_ || !focused_->CanInteract())) DismissEditMenu();
    if (!layout_dirty_) return;
    layout_dirty_ = false;
    if (!root_) return;
    root_->desired_ = root_->Measure(client_, root_->EffectiveTheme(theme_));
    root_->Arrange({0.0f, 0.0f, client_.w, client_.h});
}

void Tree::Paint(Painter& painter) { Paint(painter, {0.0f, 0.0f, client_.w, client_.h}); }

void Tree::Paint(Painter& painter, const Rect& clip) {
    Layout();
    if (root_) DrawControlTree(painter, theme_, root_.get(), clip);
    if (edit_menu_) DrawControlTree(painter, theme_, edit_menu_.get(), clip);
}

std::vector<Rect> Tree::TakeDirty() {
    std::vector<Rect> out;
    if (full_dirty_) {
        out.push_back({0.0f, 0.0f, client_.w, client_.h});
    } else {
        out.swap(dirty_);
    }
    full_dirty_ = false;
    dirty_.clear();
    return out;
}

void Tree::HostInvalidate(const Rect& dirty) {
    // 有东西要重画时（显示一棵子树必然伴随重画），把已重新可见的暂停动画放回去；
    // 仍隐藏的继续停着——别处每帧重画也不会把它们拖回来空转。
    if (!parked_.empty()) ResumeShown();
    if (full_dirty_) return;
    if (dirty.IsEmpty()) {
        full_dirty_ = true;
        dirty_.clear();
        return;
    }
    const Rect r = dirty.Intersect({0.0f, 0.0f, client_.w, client_.h});
    if (r.IsEmpty()) return;
    // 被已有块包含的不再记；包含已有块的替换掉它们。
    for (const Rect& d : dirty_) {
        if (r.x >= d.x && r.y >= d.y && r.Right() <= d.Right() && r.Bottom() <= d.Bottom()) return;
    }
    dirty_.erase(std::remove_if(dirty_.begin(), dirty_.end(),
                                [&](const Rect& d) {
                                    return d.x >= r.x && d.y >= r.y && d.Right() <= r.Right() && d.Bottom() <= r.Bottom();
                                }),
                 dirty_.end());
    dirty_.push_back(r);
    if (dirty_.size() > kMaxDirtyRects) {
        Rect u{};
        for (const Rect& d : dirty_) u = UnionRect(u, d);
        dirty_.assign(1, u);
    }
}

void Tree::HostRelayout() {
    layout_dirty_ = true;
    HostInvalidate({});
}

void Tree::HostAnimate(Control* control) {
    if (!control || control->anim_listed_) return;
    control->anim_listed_ = true;
    animating_.push_back(control);
}

bool Tree::Shown(const Control* c) noexcept {
    for (const Control* n = c; n; n = n->parent_)
        if (!n->visible_) return false;
    return true;
}

void Tree::ResumeShown() {
    std::erase_if(parked_, [&](Control* c) {
        if (!Shown(c)) return false;
        animating_.push_back(c);   // anim_listed_ 一直为 true，不会重复登记
        return true;
    });
}

bool Tree::Tick(float dt) {
    // 回调里可能登记新控件或删控件：按快照推进，弱引用防悬垂。
    std::vector<Control*> batch;
    batch.swap(animating_);
    std::vector<std::unique_ptr<WeakRef<Control>>> live;
    live.reserve(batch.size());
    for (Control* c : batch) live.push_back(std::make_unique<WeakRef<Control>>(c));
    for (size_t i = 0; i < batch.size(); ++i) {
        Control* c = live[i]->Get();
        if (!c) continue;
        if (!Shown(c)) {
            parked_.push_back(c);   // 仍算“已登记”：期间的 Animate() 不重复登记
            continue;
        }
        c->anim_listed_ = false;
        if (c->OnAnimate(dt) && live[i]->Get() && !c->anim_listed_) {
            c->anim_listed_ = true;
            animating_.push_back(c);
        }
    }
    RefreshHover();   // 内容在静止指针下移动（滚动弹簧等）：悬停跟着换
    return !animating_.empty();
}

void Tree::RefreshHover() {
    if (!pointer_inside_ || captured_ || !root_) return;
    Layout();
    SetHovered(HitTest(pointer_), pointer_);
}

bool Tree::Within(const Control* node, const Control* subtree) noexcept {
    for (const Control* n = node; n; n = n->parent_) {
        if (n == subtree) return true;
    }
    return false;
}

void Tree::DismissEditMenu() {
    // 菜单从未接管焦点。直接摘除它的模态范围、捕获与动画，不让表格编辑器先失焦提交。
    auto menu = std::move(edit_menu_);
    if (!menu) return;
    HostForget(menu.get());
    Control::BindHostRecursive(menu.get(), nullptr);
    HostInvalidate({});
}

void Tree::HostForget(Control* subtree) {
    if (!subtree) return;
    if (edit_menu_ && Within(focused_, subtree)) DismissEditMenu();
    // 销毁路径不回调用户代码，连同中途消失的触发器一起摘除。
    for (auto& scope : modals_) {
        if (Within(scope.restore, subtree)) scope.restore = nullptr;
    }
    std::erase_if(modals_, [&](const ModalScope& s) { return Within(s.root, subtree); });
    if (Within(hovered_, subtree)) hovered_ = nullptr;
    if (Within(captured_, subtree)) captured_ = nullptr;
    if (Within(focus_restore_, subtree)) focus_restore_ = nullptr;
    if (Within(focused_, subtree)) focused_ = nullptr;   // 子树即将销毁：不回调 OnFocusChanged
    if (Within(drag_target_, subtree)) drag_target_ = nullptr;
    spot_.erase(std::remove_if(spot_.begin(), spot_.end(), [&](Control* c) { return Within(c, subtree); }), spot_.end());
    animating_.erase(std::remove_if(animating_.begin(), animating_.end(),
                                    [&](Control* c) {
                                        if (!Within(c, subtree)) return false;
                                        c->anim_listed_ = false;
                                        return true;
                                    }),
                     animating_.end());
    std::erase_if(parked_, [&](Control* c) {
        if (!Within(c, subtree)) return false;
        c->anim_listed_ = false;
        return true;
    });
}

// ---- 命中 ----

Control* Tree::HitTree(Control* control, Point p) {
    if (!control || !control->visible_ || !control->enabled_) return nullptr;
    if (!control->absolute_.Contains(p)) return nullptr;
    if (control->CapturesOverlay(p)) return control->HitTransparent() ? nullptr : control;
    if (Panel* panel = control->AsPanel()) {
        if (!panel->ClipChildren() || panel->ChildrenClipBounds().Contains(p)) {
            const Point q = panel->MapToChildren(p);
            for (size_t i = panel->ChildCount(); i-- > 0;) {
                if (Control* hit = HitTree(&panel->Child(i), q)) return hit;
            }
        }
    }
    return control->HitTransparent() ? nullptr : control;
}

Control* Tree::ModalRoot() const noexcept {
    for (auto i = modals_.rbegin(); i != modals_.rend(); ++i)
        if (i->root->CanInteract()) return i->root;
    return nullptr;
}

bool Tree::PushModal(Control& root, std::function<Control*(Point)> top_hit) {
    if (root.host_ != this || !root.CanInteract()) return false;
    if (edit_menu_ && edit_menu_.get() != &root) DismissEditMenu();
    for (const auto& scope : modals_)
        if (scope.root == &root) return false;
    modals_.push_back({&root, focused_, std::move(top_hit)});
    if (captured_) {
        captured_->pressed_ = false;
        captured_ = nullptr;
    }
    SetHovered(nullptr, pointer_);
    return true;
}

void Tree::PopModal(Control& root) {
    const auto it = std::find_if(modals_.begin(), modals_.end(), [&](const ModalScope& s) { return s.root == &root; });
    if (it == modals_.end()) return;
    const bool active = it == modals_.end() - 1;
    Control* restore = it->restore;
    for (auto next = it + 1; next != modals_.end(); ++next)
        if (Within(next->restore, &root)) next->restore = restore;
    modals_.erase(it);
    if (!active) return;
    if (Within(captured_, &root)) {
        captured_->pressed_ = false;
        captured_ = nullptr;
    }
    Control* modal = ModalRoot();
    if (restore && (!restore->CanInteract() || (modal && !Within(restore, modal)))) restore = nullptr;
    HostSetFocus(restore);
}

Control* Tree::HitTest(Point p) const {
    for (auto i = modals_.rbegin(); i != modals_.rend(); ++i) {
        if (!i->root->CanInteract()) continue;
        if (i->top_hit)
            if (Control* top = i->top_hit(p)) return top;
        if (Control* hit = HitTree(i->root, p)) return hit;
        return i->root;
    }
    return HitTree(root_.get(), p);
}

Control* Tree::InputParent(Control* node) const noexcept {
    Control* modal = ModalRoot();
    return modal && (node == modal || !Within(node, modal)) ? nullptr : node->parent_;
}

Point Tree::ToLocal(const Control* control, Point absolute) {
    Point p = absolute;
    const Panel* chain[32];
    int depth = 0;
    for (const Panel* node = control->parent_; node && depth < 32; node = node->parent_) chain[depth++] = node;
    for (int i = depth - 1; i >= 0; --i) p = chain[i]->MapToChildren(p);
    return {p.x - control->absolute_.x, p.y - control->absolute_.y};
}

// ---- 鼠标 ----

void Tree::SetHovered(Control* hit, Point p) {
    if (hit == hovered_) return;
    // 悬停 / 按下标志由树维护（先改标志再回调）：子类覆盖 OnMouseEnter 等不必调基类。
    if (hovered_) {
        hovered_->mouse_local_ = ToLocal(hovered_, p);
        hovered_->hovered_ = false;
        hovered_->pressed_ = false;
        hovered_->OnMouseLeave();
    }
    hovered_ = hit;
    if (hovered_) {
        hovered_->mouse_local_ = ToLocal(hovered_, p);
        hovered_->hovered_ = true;
        hovered_->OnMouseEnter();
    }
}

void Tree::MouseMove(Point p, uint32_t buttons) {
    pointer_ = p;
    pointer_inside_ = true;
    Layout();
    if (!captured_) SetHovered(HitTest(p), p);
    // 捕获期间：捕获者的 hovered_ 表示指针是否仍在它上面（“移出后松开不算点击”），不发进出事件。
    if (captured_) captured_->hovered_ = captured_->absolute_.Contains(p);
    Control* target = captured_ ? captured_ : hovered_;
    if (target) {
        const Point local = ToLocal(target, p);
        target->mouse_local_ = local;
        target->OnMouseMove(local, buttons);
    }
    UpdateSpotlight(captured_ ? captured_ : hovered_, p, true);
}

// 聚光：target 及其祖先里开了 Spotlight 且包含指针的控件拿到 mouse_local_ / spotlight_inside_ 并重绘；
// 上一次在、这次不在的清掉。没有任何聚光控件时只是一次祖先遍历（零分配）。
void Tree::UpdateSpotlight(Control* target, Point p, bool inside) {
    Control* now[16];
    int n = 0;
    if (inside) {
        for (Control* c = target; c && n < 16; c = c->parent_)
            if (c->spotlight_enabled_ && c->absolute_.Contains(p)) now[n++] = c;
    }
    for (Control* old : spot_) {
        bool still = false;
        for (int i = 0; i < n; ++i) still |= now[i] == old;
        if (!still && old->spotlight_inside_) {
            old->spotlight_inside_ = false;
            if (!old->spotlight_deferred_) old->Invalidate();
        }
    }
    spot_.assign(now, now + n);
    for (int i = 0; i < n; ++i) {
        Control* c = now[i];
        c->mouse_local_ = ToLocal(c, p);
        c->spotlight_inside_ = true;
        if (!c->spotlight_deferred_) c->Invalidate();
    }
}

void Tree::MouseDown(Point p, uint32_t buttons, uint32_t) {
    Layout();
    keyboard_focus_ = false;
    WeakRef<Control> hit(HitTest(p));
    if (!edit_menu_ && focused_ != hit.Get()) HostSetFocus(hit && hit->Focusable() ? hit.Get() : nullptr);
    if (!hit) return;
    SetHovered(hit.Get(), p);
    if (!hit) return;
    captured_ = hit.Get();
    hit->pressed_ = true;
    hit->OnMouseDown(ToLocal(hit.Get(), p), buttons);
}

void Tree::MouseUp(Point p, uint32_t buttons, uint32_t changed) {
    Layout();
    const bool in_menu = edit_menu_ != nullptr;
    WeakRef<Control> target(captured_);
    if (captured_) {
        Control* t = captured_;
        captured_ = nullptr;
        t->pressed_ = false;
        t->hovered_ = t->absolute_.Contains(p) && hovered_ == t;
        t->OnMouseUp(ToLocal(t, p), buttons);
    }
    if (changed == kMouseRight && !in_menu) {
        Control* leaf = target ? target.Get() : HitTest(p);
        for (Control* node = leaf; node; node = InputParent(node)) {
            if (node->ShowContextMenu(p)) break;
        }
    }
    // 抬起后按当前位置重新判定悬停（捕获期间可能已移出）。
    if (!captured_) SetHovered(HitTest(p), p);
}

void Tree::MouseDoubleClick(Point p, uint32_t buttons) {
    MouseDown(p, buttons, kMouseLeft);
    if (captured_) captured_->OnMouseDoubleClick(ToLocal(captured_, p));
}

void Tree::MouseLeave() {
    if (captured_) return;   // 捕获期间指针离开窗口仍归捕获者
    pointer_inside_ = false;
    UpdateSpotlight(nullptr, {}, false);
    if (hovered_) {
        hovered_->hovered_ = false;
        hovered_->pressed_ = false;
        hovered_->OnMouseLeave();
        hovered_ = nullptr;
    }
}

bool Tree::BubbleWheel(Point p, float delta, bool horizontal) {
    Layout();
    for (Control* node = HitTest(p); node; node = InputParent(node)) {
        if (horizontal ? node->OnHWheel(delta) : node->OnWheelAt(p, delta)) {
            pointer_ = p;
            pointer_inside_ = true;
            RefreshHover();
            return true;
        }
    }
    return ModalRoot() != nullptr;
}

bool Tree::Wheel(Point p, float delta) { return BubbleWheel(p, delta, false); }
bool Tree::HWheel(Point p, float delta) { return BubbleWheel(p, delta, true); }

CursorShape Tree::CursorAt(Point p) {
    Layout();
    Control* c = captured_ ? captured_ : HitTest(p);
    return c ? c->CursorAt(ToLocal(c, p)) : CursorShape::Arrow;
}

// ---- 焦点 / 键盘 ----

void Tree::HostSetFocus(Control* control) {
    if (edit_menu_) {
        if (control == edit_menu_.get()) return;
        if (focused_ != control) DismissEditMenu();
    }
    if (Control* modal = ModalRoot(); modal && control && !Within(control, modal)) return;
    if (focused_ == control) return;
    WeakRef<Control> next(control), previous(focused_);
    focused_ = nullptr;
    if (previous) {
        previous->focused_ = false;
        previous->OnFocusChanged(false);
        if (previous) previous->NotifyFocusEvent(false);
    }
    focused_ = next.Get();
    if (focused_) {
        focused_->focused_ = true;
        focused_->OnFocusChanged(true);
        if (next) next->NotifyFocusEvent(true);
        focused_ = next.Get();
    }
    HostImeCaretChanged();   // 焦点换了：候选窗跟过去，密码框摘掉输入法
    HostInvalidate({});
}

std::vector<Control*> Tree::FocusOrder() const {
    std::vector<Control*> order;
    Control* modal = ModalRoot();
    std::vector<Control*> stack{modal ? modal : root_.get()};
    while (!stack.empty()) {
        Control* node = stack.back();
        stack.pop_back();
        if (!node || !node->visible_ || !node->enabled_) continue;
        if (node->Focusable()) order.push_back(node);
        if (Panel* panel = node->AsPanel()) {
            for (size_t i = panel->ChildCount(); i-- > 0;) stack.push_back(&panel->Child(i));
        }
    }
    return order;
}

bool Tree::KeyDown(uint32_t vk, bool shift) {
    keyboard_focus_ = true;
    WeakRef<Control> modal(ModalRoot());
    if (focused_ && focused_->CanInteract() && (!modal || Within(focused_, modal.Get()))) {
        WeakRef<Control> f(focused_);
        if (focused_->OnKey(vk)) return true;
        if (!f || modal.Get() != ModalRoot()) return true;
    }
    if (modal) {
        if (focused_ != modal.Get() && modal->OnKey(vk)) return true;
        if (vk != kVkTab || !modal) return true;
    } else if (TreeShortcut(vk)) return true;
    if (vk == kVkTab) {
        const std::vector<Control*> order = FocusOrder();
        if (order.empty()) return true;
        Control* next = nullptr;
        auto it = std::find(order.begin(), order.end(), focused_);
        if (it == order.end()) {
            next = shift ? order.back() : order.front();
        } else {
            const size_t i = static_cast<size_t>(it - order.begin());
            next = order[shift ? (i + order.size() - 1) % order.size() : (i + 1) % order.size()];
        }
        HostSetFocus(next);
        EnsureFocusVisible();
        return true;
    }
    return false;
}

void Tree::EnsureFocusVisible() {
    if (!focused_) return;
    Layout();
    for (Control* p = InputParent(focused_); p; p = InputParent(p)) {
        if (auto* sv = dynamic_cast<ScrollViewer*>(p)) sv->EnsureVisible(focused_->AbsoluteBounds());
    }
}

// ---- 拖放 ----

Control* Tree::FileTargetAt(Point p, const std::vector<std::wstring>& paths, std::vector<std::wstring>* filtered) const {
    for (Control* node = HitTest(p); node; node = InputParent(node)) {
        if (!node->AcceptsFileDrop()) continue;
        std::vector<std::wstring> ok = node->FilterFileDrop(paths);
        if (ok.empty()) continue;
        if (filtered) *filtered = std::move(ok);
        return node;
    }
    return nullptr;
}

void Tree::SetDragTarget(Control* target) {
    if (target == drag_target_) return;
    WeakRef<Control> next(target);
    if (Control* old = drag_target_) {
        drag_target_ = nullptr;
        old->OnFileDrag(false);
    }
    if (next) {
        drag_target_ = next.Get();
        drag_target_->OnFileDrag(true);
    }
}

bool Tree::FileDragOver(Point p, const std::vector<std::wstring>& paths) {
    Layout();
    SetDragTarget(FileTargetAt(p, paths, nullptr));
    return drag_target_ != nullptr;
}

void Tree::FileDragLeave() { SetDragTarget(nullptr); }

bool Tree::FileDrop(Point p, const std::vector<std::wstring>& paths) {
    Layout();
    std::vector<std::wstring> ok;
    WeakRef<Control> target(FileTargetAt(p, paths, &ok));
    SetDragTarget(nullptr);   // 与旧容器一致：先复位悬停态再投递
    if (!target) return false;
    target->OnFileDrop(std::move(ok));
    return true;
}

bool Tree::TextDragOver(Point p) {
    Layout();
    for (Control* node = HitTest(p); node; node = InputParent(node)) {
        if (node->AcceptsTextDrop()) return true;
    }
    return false;
}

bool Tree::TextDrop(Point p, std::wstring_view text) {
    Layout();
    for (Control* node = HitTest(p); node; node = InputParent(node)) {
        if (!node->AcceptsTextDrop()) continue;
        node->OnTextDrop(text, p);
        return true;
    }
    return false;
}

bool Tree::Char(wchar_t ch) {
    Control* modal = ModalRoot();
    if (focused_ && focused_->CanInteract() && (!modal || Within(focused_, modal))) return focused_->OnChar(ch);
    return modal != nullptr;
}

void Tree::LostFocus() {
    keyboard_focus_ = false;
    if (focused_) {
        focus_restore_ = focused_;
        HostSetFocus(nullptr);
    }
}

void Tree::GainedFocus() {
    if (focused_ || !focus_restore_) return;
    Control* restore = focus_restore_;
    focus_restore_ = nullptr;
    if (restore->host_ == this && restore->CanInteract()) HostSetFocus(restore);
}

}  // namespace lg::rt
