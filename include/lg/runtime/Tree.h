// lg/runtime/Tree.h —— 独立底层（第 3 阶段）：控件树宿主（不含窗口）。
// 布局（脏标记 → Measure / Arrange）、绘制、脏区合并、动画时钟、
// 输入路由（命中、悬停进出、按下捕获、右键菜单沿祖先链、滚轮冒泡、键盘焦点与 Tab 遍历）。
// Win32 窗口（第 5 步）只把消息翻译成这里的调用；离屏测试直接驱动它。
// 输入坐标一律客户区 DIP；按钮位同 Win32 MK_*（见 Control.h 的 kMouse*）。
#pragma once
#include "Control.h"
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace lg::rt {

class Painter;

class Tree : public Host {
public:
    Tree();
    ~Tree() override;
    Tree(const Tree&) = delete;
    Tree& operator=(const Tree&) = delete;

    // ---- 根与主题 ----
    void SetRoot(std::unique_ptr<Control> root);
    template <class T, class... Args>
    T& EmplaceRoot(Args&&... args) {
        auto owned = std::make_unique<T>(std::forward<Args>(args)...);
        T& ref = *owned;
        SetRoot(std::move(owned));
        return ref;
    }
    Control* Root() const noexcept { return root_.get(); }
    // 借用根：不接管所有权（调用方保证活得比树久，或先 SetBorrowedRoot(nullptr) 再销毁）。弹出窗口借调用方栈上的内容用。
    void SetBorrowedRoot(Control* root);
    // 按给定宽度测根的期望尺寸（不排版、不改脏标记）：弹出窗口据此定高。
    Size MeasureRoot(float width);
    void SetTheme(const Theme& theme);
    const Theme& GetTheme() const noexcept { return theme_; }

    // ---- 布局 / 绘制 ----
    void SetClientSize(Size client);
    Size ClientSize() const noexcept { return client_; }
    bool NeedsLayout() const noexcept { return layout_dirty_; }
    void Layout();                                   // 有脏标记才重排：根测量 client，排到 (0,0,client)
    void Paint(Painter& painter);                    // 先 Layout，再画整棵树
    void Paint(Painter& painter, const Rect& clip);  // 只画与 clip 相交的子树

    // ---- 脏区 ----
    bool HasDirty() const noexcept { return full_dirty_ || !dirty_.empty(); }
    bool FullDirty() const noexcept { return full_dirty_; }
    // 取走脏区（full 时返回整客户区一块）。超过 kMaxDirtyRects 块时合并为外接矩形。
    std::vector<Rect> TakeDirty();

    // ---- 动画 ----
    bool Animating() const noexcept { return !animating_.empty(); }
    size_t AnimationCount() const noexcept { return animating_.size(); }
    // 推进一帧：对每个登记控件调 OnAnimate(dt)，返回 false 的摘除。返回是否仍有动画。
    bool Tick(float dt_seconds);

    // ---- 输入 ----
    void MouseMove(Point p, uint32_t buttons);
    void MouseDown(Point p, uint32_t buttons, uint32_t changed);   // changed：本次变化的按钮（kMouseLeft / Right / Middle）
    void MouseUp(Point p, uint32_t buttons, uint32_t changed);
    void MouseDoubleClick(Point p, uint32_t buttons);              // 按 Win32 序列：代替第二次按下
    void MouseLeave();
    bool Wheel(Point p, float delta);     // 从命中叶子沿祖先冒泡，直到有控件处理
    bool HWheel(Point p, float delta);
    bool KeyDown(uint32_t vk, bool shift = false);   // 焦点控件优先；未处理的 Tab / Shift+Tab 走焦点遍历
    bool Char(wchar_t ch);
    void LostFocus();                                 // 宿主窗口失焦：记住焦点并清除
    void GainedFocus();                               // 恢复失焦前的焦点（仍可用时）
    CursorShape CursorAt(Point p);

    // ---- OLE 拖放（窗口的 IDropTarget 转进来；坐标为客户区 DIP）----
    // 文件：命中叶子沿祖先找第一个 AcceptsFileDrop() 且 FilterFileDrop(paths) 非空的控件。
    // 目标变化时旧目标 OnFileDrag(false)、新目标 OnFileDrag(true)。返回是否接受（决定拖放光标）。
    bool FileDragOver(Point p, const std::vector<std::wstring>& paths);
    void FileDragLeave();
    // 松手：先 OnFileDrag(false)，再把过滤后的路径交给 OnFileDrop。返回是否有控件接收。
    bool FileDrop(Point p, const std::vector<std::wstring>& paths);
    // 文本：沿祖先找第一个 AcceptsTextDrop()。
    bool TextDragOver(Point p);
    bool TextDrop(Point p, std::wstring_view text);
    Control* FileDragTarget() const noexcept { return drag_target_; }
    // 焦点滚入视野：焦点控件的每个 ScrollViewer 祖先 EnsureVisible（键盘切焦点后自动调用）。
    void EnsureFocusVisible();

    Control* HitTest(Point p) const;
    Control* Hovered() const noexcept { return hovered_; }
    Control* Captured() const noexcept { return captured_; }
    Control* Focused() const noexcept { return focused_; }

    static Point ToLocal(const Control* control, Point absolute);
    // 焦点遍历顺序（可见、可用、Focusable，深度优先）。
    std::vector<Control*> FocusOrder() const;

    // 模态子树可脱离祖先布局显示。上方弹出的列表等仍由所属顶层处理。
    bool PushModal(Control& root, std::function<Control*(Point)> top_hit = {});
    void PopModal(Control& root);
    Control* ModalRoot() const noexcept;

    // ---- Host ----
    void HostInvalidate(const Rect& dirty) override;
    void HostAnimate(Control* control) override;
    void HostRelayout() override;
    void HostSetFocus(Control* control) override;
    Control* HostFocused() const noexcept override { return focused_; }
    bool HostKeyboardFocus() const noexcept override { return keyboard_focus_; }
    const Theme& HostTheme() const noexcept override { return theme_; }
    void HostForget(Control* subtree) override;

protected:
    // 焦点控件没处理的按键先问宿主（窗口快捷键），再走 Tab 焦点遍历。
    virtual bool TreeShortcut(uint32_t vk) { (void)vk; return false; }

private:
    // 外部宿主没有可嵌套的消息泵。借用当前焦点的选区，让同一棵树上的菜单接收输入。
    friend class TextBox;
    void ShowEditMenu(std::span<const PopupMenuItem> items, Point point, std::function<void(int)> pick);
    void DismissEditMenu();
    std::unique_ptr<Control> edit_menu_;

    static Control* HitTree(Control* control, Point p);
    static bool Within(const Control* node, const Control* subtree) noexcept;
    void SetHovered(Control* hit, Point p);
    bool BubbleWheel(Point p, float delta, bool horizontal);
    Control* FileTargetAt(Point p, const std::vector<std::wstring>& paths, std::vector<std::wstring>* filtered) const;
    void SetDragTarget(Control* target);
    void RefreshHover();
    Control* InputParent(Control* node) const noexcept;
    struct ModalScope {
        Control* root;
        Control* restore;
        std::function<Control*(Point)> top_hit;
    };
    std::vector<ModalScope> modals_;

    std::unique_ptr<Control> root_;
    bool root_borrowed_ = false;
    Theme theme_;
    Size client_{};
    bool layout_dirty_ = true;
    bool full_dirty_ = true;
    std::vector<Rect> dirty_;
    std::vector<Control*> animating_;
    // 隐藏（自己或祖先 Visible(false)）时暂停的动画：不推进、不出帧；下次重排（显示时必有）放回。
    std::vector<Control*> parked_;
    static bool Shown(const Control* c) noexcept;   // 自己和所有祖先都可见
    void ResumeShown();
    Control* hovered_ = nullptr;
    std::vector<Control*> spot_;   // 指针此刻所在的聚光控件（target 及其祖先里开了 Spotlight 的）
    void UpdateSpotlight(Control* target, Point p, bool inside);
    Control* captured_ = nullptr;
    Control* focused_ = nullptr;
    Control* focus_restore_ = nullptr;
    bool keyboard_focus_ = false;
    Control* drag_target_ = nullptr;
    Point pointer_{};             // 最近一次指针位置（悬停随内容移动刷新）
    bool pointer_inside_ = false;
};

}  // namespace lg::rt
