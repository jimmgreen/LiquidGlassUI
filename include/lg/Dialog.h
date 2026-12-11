// lg/Dialog.h —— 玻璃对话框（网站 GlassDialog，glass-dialog.tsx）：一块升到整页之上的玻璃。
//   页面变暗（黑 30%，0.2 s ease-out 进、0.15 s 出），面板在窗口正中从 92% 弹起（ω16 ζ0.6，略冲过再落定）
//   并淡入（0.2 s ease-out）；关上时缩到 97% 淡出（0.15 s，cubic-bezier(.23,1,.32,1)），比来时快。
//   玻璃 = 卡片的玻璃再磨砂（色 60%：亮页白、暗页黑；10.25px 磨砂只透 11%；边缘更厚；0.3px 细线），
//   下方加一层更深的投影（0 28 70 黑 16%）。
// 布局照 Apple 的 Alert：标题与正文离边 22px，按钮离边 14px；按钮 h48 胶囊、间隔 10；圆角 14 + 24 = 38。
//   宽 min(28rem, 窗口 − 2rem)，Alert 为 20rem。标题 17/22 semibold；正文 15/20、0.7，离标题 6。
//   按钮一两个时并排、同宽、主按钮在后；放不下或三个时竖排，主按钮在上、Cancel 在下。
//   图标（Icon）：48 圆、底 current/8、图标 24，在标题上方靠前。
// 按钮：Quiet = current/10（悬停 /15）；Solid = Apple systemBlue #0088ff（暗 #0091ff）白字；
//   Destructive = 软底 + systemRed 字（#ff383c，暗 #ff4245）。按下缩到 0.97（0.15 s）。
// Alert(true)：点外面不关、面板更窄、焦点从第一个按钮（最不具破坏性的回答）开始。
// Field(值, 占位, 提交)：表单里的一个输入框（Rename 演示）——h48 胶囊、底 current/8、px20、-mx-2，与下面的按钮对齐；
//   打开时焦点落在框里、全文选中；Enter 或 Solid 按钮提交（required：去掉首尾空白后为空则不关），
//   Esc / Cancel / 点外面关上不提交。提交后的值是下次打开的默认值（网站 defaultValue={name}）。
//   编辑：←→ Home End（Shift 扩选）、Backspace Delete、Ctrl+A/C/X/V、鼠标点按 / 拖选，插入符 0.53 s 闪烁。
// Check(文字, 勾上, 回调)：按钮上方的复选框（"Don't ask again"）：方框 18、离字 8、比字的行低 2；
//   勾上 = systemBlue 底 + 白勾 0.2 s 画出来。点方框或文字、Tab 到它按 Space 都会切换。
// Confirms()：把刚加的按钮标为确认（网站 value="confirm"）；Ask(回答) = createConfirm()：打开对话框，
//   关上时回答——确认按钮 true，其余（Cancel、Esc、点外面）false；开着时再问的排队，关上后依次打开。
// 按下按钮时面板在按点处亮起（GLOW.select：0.45 份光，半径 48 ×（1.6 + 1.2 × 扩散））。
// Ctrl+.（Windows 上对应 Command-Period）与 Esc 一样关上。
// Inline(框, 圆角)：网站 inline + modal="trap-focus"——面板与暗层关在这个框里（框的正中、暗层只盖框），
//   框外的页面照常可用（只拦框里的指针）；Tab 仍困在面板里。宽 min(28rem, 框宽 − 2rem)。
// 未移植：浏览器的 required 提示气泡。
// Events: Action 的回调（点击即运行并关上）、OnOpenChange(bool)
// Keys: Esc 取消；Tab / Shift+Tab 在输入框与按钮间移动；Enter / Space 按下焦点按钮（输入框里 Enter 提交）
#pragma once
#include "Draw.h"
#include "Glass.h"
#include "GlassHost.h"
#include <functional>
#include "Core.h"
#include <memory>
#include <string>
#include <vector>

namespace lg {

enum class DialogAction : uint8_t { Quiet, Solid, Destructive };

// 放进页面任意位置（不占地方）；Open() 后画在宿主顶层、盖住整页。
class Dialog : public GlassOf<Dialog>, public TopLayer {
public:
    Dialog();
    ~Dialog() override;

    Dialog& Alert(bool alert);
    Dialog& Title(std::wstring_view text);
    Dialog& Description(std::wstring_view text);
    Dialog& Icon(lg::Icon icon);
    // 按行的顺序写：Cancel 在前，主操作在后。
    Dialog& Action(std::wstring_view label, DialogAction look = DialogAction::Quiet, std::function<void()> fn = {});
    // -1 自动（三个或放不下时竖排）；0 永远并排；1 永远竖排。
    Dialog& Stack(int mode);
    Dialog& Dim(float dim);
    // 关在 frame 里（inline）：frame 的绝对边界就是对话框的“页面”，radius = 框的圆角（暗层按它裁）。
    Dialog& Inline(lg::Control& frame, float radius = 0.0f);
    // 表单输入框：value = 默认值，placeholder 为空时不画占位，submit 收到去掉首尾空白的值。
    Dialog& Field(std::wstring_view value, std::wstring_view placeholder = {},
                  std::function<void(const std::wstring&)> submit = {});
    const std::wstring& FieldText() const noexcept { return field_; }
    // 按钮上方的复选框（"Don't ask again"）。
    Dialog& Check(std::wstring_view label, bool checked = false, std::function<void(bool)> fn = {});
    bool Checked() const noexcept { return check_on_; }
    // 把最后加入的按钮标为确认（value="confirm"）。
    Dialog& Confirms();
    // createConfirm()：打开并在关上时回答；已开着时排队。
    void Ask(std::function<void(bool)> answer);
    Dialog& OnOpenChange(std::function<void(bool)> fn) {
        on_open_ = std::move(fn);
        return *this;
    }

    void Open();
    void Close();
    bool IsOpen() const noexcept { return open_; }

protected:
    lg::Size Measure(lg::Size, const lg::Theme&) override { return {0.0f, 0.0f}; }
    void Draw(lg::Painter&, const lg::Theme&) override {}
    bool TickMotion(float dt) override;
    bool OnKey(uint32_t vk) override;
    bool OnChar(wchar_t ch) override;
    void OnFocusChanged(bool focused) override;
    bool ImeCaret(lg::Point& window_dip, float& height_dip) const override;
    bool Focusable() const noexcept override { return open_; }
    lg::AutomationControlType AutomationType() const noexcept override {
        return lg::AutomationControlType::Pane;
    }
    std::wstring AutomationName() const override { return title_; }

    // TopLayer
    void PrepareTop(lg::Painter& painter, const lg::Theme& theme) override;
    void DrawTop(lg::Painter& painter, const lg::Theme& theme) override;
    bool CapturesTop(lg::Point p) const override;
    void TopMouseDown(lg::Point p, uint32_t buttons) override;
    void TopMouseMove(lg::Point p, uint32_t buttons) override;
    void TopMouseUp(lg::Point p, uint32_t buttons) override;
    void TopMouseLeave() override;
    lg::CursorShape TopCursor(lg::Point p) const override;
    void TopDetached() override { host_ = nullptr; attached_ = false; }

private:
    struct Button {
        std::wstring label;
        DialogAction look = DialogAction::Quiet;
        std::function<void()> fn;
        lg::Rect r{};      // 相对面板
        float press = 0.0f;   // 0 → 1：缩到 0.97
        float hover = 0.0f;
        bool confirm = false;
    };
    void Layout(float host_w);
    lg::Rect PaneRect() const;   // 未缩放的面板（窗口 DIP）
    lg::Rect Area() const;       // 对话框的“页面”：inline 的框，否则宿主
    int ButtonAt(lg::Point p) const;
    void Paint(lg::Painter& painter, const lg::Theme& theme, bool prepare);
    void Choose(int i);
    void Detach();
    void Repaint();
    // 输入框
    lg::Rect FieldRect() const;   // 未缩放（窗口 DIP）
    bool InField(lg::Point p) const;
    size_t CaretAt(lg::Point p) const;   // 窗口 DIP → 插入位置
    void Submit();
    void Relayout();   // 字变了：重排、把插入符滚进框里
    void Insert(std::wstring_view text);
    void EraseSelection();
    void Wake();   // 编辑 / 移动后插入符立刻亮，重新开始闪
    void Blink(uint64_t gen);
    lg::Rect CheckRect() const;   // 复选框整行（方框 + 文字，未缩放，窗口 DIP）
    void Toggle();

    std::wstring title_, desc_;
    lg::Icon icon_ = lg::Icon::None;
    std::vector<Button> buttons_;
    bool alert_ = false;
    int stack_mode_ = -1;
    float dim_ = 0.3f;
    lg::Control* frame_ = nullptr;   // inline 的框
    float frame_r_ = 0.0f;
    std::function<void(bool)> on_open_;

    // 布局（相对面板左上）
    float pane_w_ = 448.0f, pane_h_ = 0.0f, laid_for_ = -1.0f;
    float icon_y_ = 0.0f, title_y_ = 0.0f, desc_y_ = 0.0f;
    std::vector<std::wstring> title_lines_, desc_lines_;
    std::vector<TextRun> runs_;
    bool stacked_ = false;

    // 动作
    bool open_ = false;
    bool attached_ = false;
    GlassHost* host_ = nullptr;
    float t_ = 1.0f;                 // 当前过程已过的秒
    float op_from_ = 0.0f, op_ = 0.0f;
    float sc_from_ = 0.92f;
    kit::Spring scale_{0.92f, 0.0f};
    int hot_ = -1, down_ = -1, focus_ = -1;

    // 输入框
    bool has_field_ = false, field_focus_ = false, selecting_ = false, caret_on_ = true;
    std::wstring field_, field_default_, placeholder_;
    std::function<void(const std::wstring&)> submit_;
    size_t caret_ = 0, anchor_ = 0;
    float field_y_ = 0.0f, scroll_ = 0.0f;   // scroll_：太长时文字向左滚的量
    uint64_t blink_gen_ = 0;
    lg::TextLayout field_layout_;
    TextRun placeholder_run_;
    // 复选框
    bool has_check_ = false, check_on_ = false, check_focus_ = false, check_down_ = false;
    std::wstring check_label_;
    std::function<void(bool)> on_check_;
    float check_y_ = 0.0f, check_w_ = 0.0f, check_t_ = 0.0f;   // check_t_：0 → 1 勾画出来
    TextRun check_run_;
    // createConfirm
    std::function<void(bool)> asking_;
    std::vector<std::function<void(bool)>> asks_;
    int closed_by_ = -1;
    // 按下的光（GLOW.select）
    kit::Spring glow_{0.0f, 0.0f}, glow_spread_{0.0f, 0.0f};
    float glow_level_ = 0.0f, glow_hold_ = 0.0f;
    lg::Point glow_at_{};   // 相对面板中心
    lg::Control* return_to_ = nullptr;   // 关上时把焦点还给它（打开前的焦点，通常是触发按钮）
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
};

}  // namespace lg
