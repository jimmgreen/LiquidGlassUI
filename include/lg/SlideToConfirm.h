// lg/SlideToConfirm.h —— 滑动确认（网站 GlassSlideToConfirm）：滑钮是一块液态玻璃透镜，拖到尽头运行一个慎重的动作；
// 半路松手它弹回去。
//   静止   ( › )  Slide to send $240      滑钮是磨砂白玻璃；标签变淡，一道光一遍遍扫过它（Shimmer）
//   拖动   ███═( › )  to send $240        玻璃变清透，弯折它经过的填充与标签，随速度拉长（宽 +20%、高 −12%）；
//                                         图标换成填充上的文字色；填充以一根越拉越细的颈跟着它（约 90 ms 之后），
//                                         轨道像一层膜在它周围鼓起（高 4.3%，宽 1.35 个半径，欠阻尼晃一下）。
//                                         到达尽头即确认（手指还按着）；顶着起点时墙会让一点
//   等待            Sending ((◌))        轨道收拢成滑钮外的一圈；箭头换成转圈
//   成功               Sent  ( ✓ )       玻璃染成填充色，箭头的三点弯成勾，滑钮鼓一下（按钮的两根弹簧）；
//                                         同时一圈四色涟漪（Sweep 的小号：pale 在最外、light、填充色、deep）
//                                         从滑钮荡开、淡出（约 0.9 s，只在成功那一刻；减少动态时不放）；
//                                         ResetAfter 时轨道先张开、标签随它的边离开，滑钮随后飞回起点，撞墙时压扁一点
// 甩动也能确认：松手时最后 80 ms 每毫秒仍向前 ≥ 0.6 px 且过了一半。Threshold（默认 0.9）之后松手确认。
// 键盘：← → 移十分之一，PageUp/PageDown 四分之一，End 确认，Home 回去，按住 Space / Enter 0.9 s 滑到尽头。
// 没摸过时每 4.2 s 轻推一下（Hint）。
// Events: OnConfirm(settle)（settle(true) 成功，settle(false) 失败：弹回、写 ErrorLabel）
#pragma once
#include "Draw.h"
#include "Glass.h"
#include <chrono>
#include <functional>
#include <memory>
#include <string>

namespace lg {

enum class SlideSize : uint8_t { Small, Medium, Large, XLarge };   // 轨道 40 / 48 / 56 / 96 DIP

class SlideToConfirm : public GlassOf<SlideToConfirm> {
public:
    enum class State : uint8_t { Idle, Pending, Success };
    using Settle = std::function<void(bool ok)>;
    // 自定义图标：box = 图标框（svg 尺寸），ink = 当前图标色（已含不透明度）。
    using MarkFn = std::function<void(lg::Painter& painter, const lg::Rect& box, lg::Color ink)>;

    SlideToConfirm() = default;
    explicit SlideToConfirm(std::wstring_view label) : label_(label) {}

    SlideToConfirm& Label(std::wstring_view text);
    SlideToConfirm& PendingLabel(std::wstring_view text) {
        pending_label_ = std::wstring(text);
        return *this;
    }
    SlideToConfirm& SuccessLabel(std::wstring_view text) {
        success_label_ = std::wstring(text);
        return *this;
    }
    SlideToConfirm& ErrorLabel(std::wstring_view text) {
        error_label_ = std::wstring(text);
        return *this;
    }
    SlideToConfirm& Threshold(float share) {
        threshold_ = share;
        return *this;
    }
    // 成功后多少秒轨道重新张开（0 = 一直停在已确认）。
    SlideToConfirm& ResetAfter(float seconds) {
        reset_after_ = seconds;
        return *this;
    }
    SlideToConfirm& Hint(bool on) {
        hint_ = on;
        return *this;
    }
    SlideToConfirm& CompleteWave(bool on) {   // 成功时放一圈四色涟漪（默认开）
        wave_ = on;
        return *this;
    }
    bool Waving() const noexcept { return ripple_ >= 0.0f; }
    SlideToConfirm& Shimmer(bool on) {
        shimmer_ = on;
        Invalidate();
        return *this;
    }
    SlideToConfirm& SizeClass(SlideSize size);
    // false = 光秃的轨道：滑钮不拖填充，填充色只用于成功。
    SlideToConfirm& Fill(bool on) {
        fill_ = on;
        Invalidate();
        return *this;
    }
    // 填充色与写在它上面的文字色（默认 #3291FF / 白）；Dark 版本用于暗页（不设则同浅色）。
    SlideToConfirm& FillColors(lg::Color back, lg::Color ink);
    SlideToConfirm& FillColorsDark(lg::Color back, lg::Color ink);
    SlideToConfirm& Mark(MarkFn fn) {
        mark_ = std::move(fn);
        return *this;
    }
    // 最大宽度（默认撑满可用宽度）。
    SlideToConfirm& Width(float w) {
        width_ = w;
        RelayoutParent();
        return *this;
    }
    SlideToConfirm& OnConfirm(std::function<void(Settle)> fn) {
        confirm_ = std::move(fn);
        return *this;
    }
    SlideToConfirm& OnConfirmError(std::function<void()> fn) {
        confirm_error_ = std::move(fn);
        return *this;
    }
    State CurrentState() const noexcept { return state_; }

protected:
    lg::Size Measure(lg::Size available, const lg::Theme& theme) override;
    void Prepare(lg::Painter& painter, const lg::Theme& theme) override;
    void Draw(lg::Painter& painter, const lg::Theme& theme) override;
    void OnMouseDown(lg::Point local, uint32_t buttons) override;
    void OnMouseMove(lg::Point local, uint32_t buttons) override;
    void OnMouseUp(lg::Point local, uint32_t buttons) override;
    bool OnKey(uint32_t vk) override;
    void OnFocusChanged(bool focused) override;
    bool TickMotion(float dt) override;
    float PressTarget() const override { return open_ ? 1.0f : 0.0f; }
    bool Focusable() const noexcept override { return Enabled(); }
    bool PrefersDragOverPan() const noexcept override { return true; }
    lg::CursorShape CursorAt(lg::Point) const override;
    lg::AutomationControlType AutomationType() const noexcept override {
        return lg::AutomationControlType::Slider;
    }
    std::wstring AutomationName() const override { return label_; }
    uint32_t AutomationPatterns() const noexcept override { return lg::kPatternRange; }
    double AutomationRangeValue() const override { return state_ == State::Idle ? 0.0 : 100.0; }
    double AutomationRangeMin() const noexcept override { return 0.0; }
    double AutomationRangeMax() const noexcept override { return 100.0; }
    bool AutomationSetRange(double value) override;   // 读屏 / UIA 设到 100 = 确认（与滑到头同一条路）
    bool AutomationIsReadOnly() const noexcept override { return !Usable(); }   // 能确认时可写

private:
    enum class Input : uint8_t { None, Drag, Hold, Keys };
    struct Geo;   // 一帧的几何
    using Clock = std::chrono::steady_clock;

    Geo Geometry() const;
    void Paint(lg::Painter& painter, const lg::Theme& theme, bool prepare);
    void Run();
    void ToIdle(bool failed);
    void Commit();
    bool Usable() const noexcept { return !locked_ && Enabled() && state_ == State::Idle; }
    void Restyle();

    std::wstring label_, pending_label_, success_label_, error_label_;
    float threshold_ = 0.9f, reset_after_ = 0.0f, width_ = 0.0f;
    bool hint_ = true, shimmer_ = true, fill_ = true;
    SlideSize size_ = SlideSize::Medium;
    lg::Color fill_back_ = lg::Color::Hex(0x3291FF), fill_ink_{1.0f, 1.0f, 1.0f, 1.0f};
    lg::Color fill_back_dark_{0, 0, 0, 0}, fill_ink_dark_{0, 0, 0, 0};
    MarkFn mark_;
    std::function<void(Settle)> confirm_;
    std::function<void()> confirm_error_;

    State state_ = State::Idle;
    bool failed_ = false, touched_ = false;
    std::shared_ptr<int> run_id_ = std::make_shared<int>(0);
    Input input_ = Input::None;
    bool locked_ = false, arrived_ = false, reopening_ = false, homing_ = false, greeted_ = false, nudged_ = false;
    bool open_ = false, dark_ = false;
    bool drawn_ = false;         // 上一拍之后画过：光带 / 轻推只在看得见时走钟（滚出视口就停）
    float drag_goal_ = 0.0f, grab_ = 0.0f, hold_ = 0.0f, key_value_ = 0.0f;
    struct Trail {
        float x;
        Clock::time_point t;
    };
    Trail trail_[32]{};
    int trail_n_ = 0;
    kit::Spring x_{}, tail_{}, swell_{}, collapse_{}, spin_{}, dissolve_{}, morph_{}, swap_{}, pop_x_{}, pop_y_{};
    float ink_mix_ = 0.0f;       // 图标色：0 = neutral-900，1 = 填充上的文字色（150 ms）
    float shimmer_t_ = 0.0f, spin_angle_ = 0.0f, hint_t_ = 0.0f, reset_t_ = -1.0f;
    bool wave_ = true;
    float ripple_ = -1.0f;       // 成功时的四色涟漪 0..1（< 0 = 没在放）
    float status_t_ = 1.0f;      // 状态文字的 glass-in（0.38 s）
    std::wstring status_shown_;
    TextRun label_run_, status_run_;
};

}  // namespace lg
