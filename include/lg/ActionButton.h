// lg/ActionButton.h —— 异步动作按钮（网站 GlassActionButton，glass-action-button.tsx + glass-layer.tsx 的 droplet / pulse）：
//   idle     [ Deploy ]  ( → )     箭头是单独的一颗玻璃液滴，与按钮之间隔 0.25h
//   pending  [ Deploying     ◌ ]   按下时液滴融回按钮（融合桥），动作进行中保持合一，箭头处转一个圈
//   success  [ Deployed      ✓ ]   仍然合一；勾自己画出来，玻璃像被悬停 + 按下一样鼓起一次（pulse），
//                                   文字与图标随玻璃一起被拉伸；文字到齐、勾画完后再停 0.6 s 才放开
//   失败：液滴重新分开，ErrorLabel 代替文字直到下一次按下，并调用 OnActionError。
//   ResetAfter(秒)：成功后再分开；Reset()：随时回到 idle（网站 resetKey），液滴弹出、文字变回。
//   文字的每次更换一个字一个字出来（每字 0.25 s 强 ease-out，间隔 0.01 s，从暗处淡入）；图标从下方 4px 升起。
//   液滴分开 / 融回时玻璃点一下头（像悬停一样膨胀 0.16 s）。按钮宽度 0.3 s 缓动到新文字。
// 尺寸（sizes）：Small h32 pl16 13px 图标 14；Medium h40 pl20 14px 图标 16；Large h48 pl24 15px 图标 18；
//   Geist semibold；右侧留白 分开 52/65/78、合一 30/36/42。
// Sweep(from, colors, change)：成功时整页换页（网站 sweep，GlassHost::Sweep）——动作在跑时页面收向按钮所在那一边，
//   成功落在 change 里（按钮变成功与新页同一帧出现），一道彩色的波越过整个屏幕。不能播时（关闭动效等）
//   成功后直接 change。
// Events: OnAction(settle)（调用 settle(true) 成功 / settle(false) 失败，可异步）、OnActionError
// Keys: Enter / Space 触发
#pragma once
#include "Draw.h"
#include "Glass.h"
#include "GlassHost.h"
#include "Later.h"
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace lg {

enum class ActionState : uint8_t { Idle, Pending, Success };

class ActionButton : public GlassOf<ActionButton> {
public:
    using Settle = std::function<void(bool ok)>;

    ActionButton();
    explicit ActionButton(std::wstring_view text, GlassSize size = GlassSize::Medium);
    ~ActionButton() override;

    ActionButton& Text(std::wstring_view text);
    ActionButton& PendingLabel(std::wstring_view text);
    ActionButton& SuccessLabel(std::wstring_view text);
    ActionButton& ErrorLabel(std::wstring_view text);
    ActionButton& SizeClass(GlassSize size);
    // 液滴里 idle 时的图标（默认箭头）。
    ActionButton& Icon(lg::Icon icon);
    // 文字 / 图标颜色覆盖（a = 0 恢复自动）。
    ActionButton& Ink(lg::Color color);
    // 成功后多少秒液滴重新分开（0 = 保持合一）。
    ActionButton& ResetAfter(float seconds) {
        reset_after_ = seconds;
        return *this;
    }
    ActionButton& OnAction(std::function<void(Settle)> handler) {
        action_ = std::move(handler);
        return *this;
    }
    ActionButton& OnActionError(std::function<void()> handler) {
        error_ = std::move(handler);
        return *this;
    }
    // 成功时整页换页：from = 波从哪来（Center = 从按钮下面开出一圈），colors = 四色（deep、vivid、light、pale，
    // 空 = 套件自己的），change = 换页（新页面须在它返回时就在）。
    ActionButton& Sweep(SweepFrom from, std::vector<lg::Color> colors, std::function<void()> change) {
        sweep_ = true;
        sweep_from_ = from;
        sweep_colors_ = std::move(colors);
        sweep_change_ = std::move(change);
        return *this;
    }
    // 回到 idle（网站换 resetKey）：进行中的动作结果不再影响按钮。
    void Reset();
    ActionState State() const noexcept { return state_; }

protected:
    lg::Size Measure(lg::Size available, const lg::Theme& theme) override;
    void Prepare(lg::Painter& painter, const lg::Theme& theme) override;
    void Draw(lg::Painter& painter, const lg::Theme& theme) override;
    void OnMouseDown(lg::Point local, uint32_t buttons) override;
    void OnMouseUp(lg::Point local, uint32_t buttons) override;
    void OnMouseMove(lg::Point local, uint32_t buttons) override;
    bool TickMotion(float dt) override;
    float PressTarget() const override { return pressed_ || settle_ > 0.0f ? 1.0f : 0.0f; }
    bool OnKey(uint32_t vk) override;
    bool Focusable() const noexcept override { return true; }
    lg::CursorShape CursorAt(lg::Point) const override {
        return state_ == ActionState::Idle ? lg::CursorShape::Hand : lg::CursorShape::Arrow;
    }
    lg::AutomationControlType AutomationType() const noexcept override {
        return lg::AutomationControlType::Button;
    }
    uint32_t AutomationPatterns() const noexcept override { return lg::kPatternInvoke; }
    std::wstring AutomationName() const override { return text_; }
    bool AutomationInvoke() override;

private:
    struct Metrics {
        float h, pl, font, icon, apart, merged;
    };
    static Metrics MetricsOf(GlassSize size) noexcept;
    // 0.3 s cubic-bezier(.2,.8,.2,1) 的过渡（CSS transition）。
    struct Tween {
        float from = 0.0f, to = 0.0f, t = 1.0f;
        float Value() const noexcept;
        void Go(float target) noexcept;
        bool Step(float dt) noexcept;
    };
    struct Frame {
        float cx = 0, cy = 0, w = 0, h = 0;          // 宿主（动画宽度）
        lg::Rect body{}, drop{};
        float drop_r = 0.0f, k = 0.0f;
        bool has_drop = false;
        float sc = 1.0f;                              // 宿主缩放
        float bend_x = 1.0f, bend_y = 1.0f;           // --glass-bend
    };
    Frame Geometry() const;
    const std::wstring& LabelText() const;
    void SetState(ActionState s);
    void Run();
    void Land();
    void Fail();
    void PlayNod();
    float Swollen() const;
    lg::Color InkColor(const lg::Theme& theme) const;
    float HostWidth() const;
    int PushContent(lg::Painter& painter, const Frame& f) const;
    void PaintLabel(lg::Painter& painter, const lg::Theme& theme, const Frame& f, bool prepare);
    void PaintIcon(lg::Painter& painter, const lg::Theme& theme, const Frame& f);

    std::wstring text_, pending_, success_, error_text_;
    GlassSize size_ = GlassSize::Medium;
    lg::Icon icon_ = lg::Icon::None;
    lg::Color ink_{0.0f, 0.0f, 0.0f, 0.0f};
    float reset_after_ = 0.0f;
    std::function<void(Settle)> action_;
    std::function<void()> error_;
    bool sweep_ = false;
    SweepFrom sweep_from_ = SweepFrom::Top;
    std::vector<lg::Color> sweep_colors_;
    std::function<void()> sweep_change_;

    ActionState state_ = ActionState::Idle;
    bool failed_ = false, touched_ = false;
    int run_id_ = 0;
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);

    // 文字：每个字一段
    std::wstring shown_;
    std::vector<TextRun> chars_;
    std::vector<float> char_x_;
    float label_w_target_ = 0.0f;
    TextRun probe_;

    // 弹簧与计时
    kit::Spring gx_{}, gy_{}, scale_{1.0f, 0.0f}, drop_{1.0f, 0.0f};
    kit::PullState pull_{};
    lg::Point down_at_{};
    float closing_ = 0.0f;
    float settle_ = 0.0f, nod_ = 0.0f;
    bool nod_due_ = false;
    float bend_ = 0.0f, bend_from_ = 0.0f;
    float letters_t_ = 99.0f, icon_t_ = 99.0f, spin_ = 0.0f;
    Tween label_w_, spacer_, shift_;
    float laid_w_ = -1.0f;
};

} // namespace lg
