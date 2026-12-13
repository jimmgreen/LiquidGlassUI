// lg/InfoBar.h —— 液态玻璃信息条（页面里常驻的提示，和 Toast 不同：不会自己离开，占自己的一行）：
//   ┌ (●) 标题  说明文字……                       [ 操作 ]  × ┐   高 52（Compact 44），圆角 18
//   面板：Dialog / Toast 同一块磨砂玻璃；左缘一抹类型色的淡光（只在左侧 30% 渐隐，不铺满）。
//   类型珠：28 的实色玻璃珠（信息 #3291FF / 成功 #17C964 / 警告 #F5A524 / 错误 #F31260），里面白色图标；
//     出现时从 0.55 倍凝出并回弹一下（ω15 ζ0.55），比面板晚一点。
//   标题 14px semibold，说明 14px 0.7，同一行；放不下时说明在操作钮前渐隐（整段放在 ToolTip 里）。
//   操作钮：h30 px12 13px semibold 的清透玻璃药丸，悬停液滴晃动膨胀、按下进光。
//   关闭：安静的 ×，指针靠近时一滴清透玻璃从中心凝出（Button Quiet 同一语法）。
//   打开 / 关闭：高度与透明度同一根弹簧（开 ω14 ζ0.82，关 ω18 ζ1），关上后高度为 0、不占位置。
// Events: OnAction()、OnClose()（用户点 × 或按 Esc 关上时）
// Keys: Enter 触发操作，Esc 关闭（Closable 时）
#pragma once
#include "Draw.h"
#include "Glass.h"
#include <functional>
#include <string>

namespace lg {

enum class InfoSeverity : uint8_t { Info, Success, Warning, Error };

class InfoBar : public GlassOf<InfoBar> {
public:
    InfoBar() = default;
    InfoBar(std::wstring_view title, std::wstring_view message, InfoSeverity severity = InfoSeverity::Info);
    InfoBar& Title(std::wstring_view title);
    InfoBar& Message(std::wstring_view message);
    InfoBar& Severity(InfoSeverity severity);
    InfoSeverity SeverityKind() const noexcept { return severity_; }
    InfoBar& Action(std::wstring_view text, std::function<void()> fn);
    InfoBar& Closable(bool closable);
    InfoBar& Compact(bool compact);
    InfoBar& Open(bool open);                       // 动画开 / 关
    bool IsOpen() const noexcept { return open_; }
    InfoBar& OnAction(std::function<void()> fn) {
        action_fn_ = std::move(fn);
        return *this;
    }
    InfoBar& OnClose(std::function<void()> fn) {
        close_fn_ = std::move(fn);
        return *this;
    }

protected:
    lg::Size Measure(lg::Size available, const lg::Theme& theme) override;
    void Prepare(lg::Painter& painter, const lg::Theme& theme) override;
    void Draw(lg::Painter& painter, const lg::Theme& theme) override;
    void OnMouseDown(lg::Point local, uint32_t buttons) override;
    void OnMouseUp(lg::Point local, uint32_t buttons) override;
    void OnMouseMove(lg::Point local, uint32_t buttons) override;
    void OnMouseLeave() override;
    bool OnKey(uint32_t vk) override;
    bool TickMotion(float dt) override;
    bool Focusable() const noexcept override { return open_ && (!action_.empty() || closable_); }
    lg::CursorShape CursorAt(lg::Point local) const override;
    lg::AutomationControlType AutomationType() const noexcept override {
        return lg::AutomationControlType::StatusBar;
    }
    std::wstring AutomationName() const override;
    int AutomationLiveSetting() const noexcept override {
        return severity_ == InfoSeverity::Error || severity_ == InfoSeverity::Warning ? 2 : 1;
    }

private:
    float FullHeight() const noexcept { return compact_ ? 44.0f : 52.0f; }
    float Shown() const noexcept;                    // 0..1（打开程度）
    lg::Rect Body() const;                           // 面板（绝对）
    lg::Rect ActionRect() const;                     // 绝对；空 = 没有
    lg::Rect CloseRect() const;
    int PartAt(lg::Point local) const;               // 0 无，1 操作，2 关闭
    void Close(bool notify);
    void PaintText(lg::Painter& painter, const lg::Theme& theme, bool prepare);

    std::wstring title_, message_, action_;
    InfoSeverity severity_ = InfoSeverity::Info;
    bool closable_ = true, compact_ = false, open_ = true;
    TextRun title_run_, message_run_, action_run_;
    kit::Spring show_{1.0f, 0.0f};
    kit::Spring bead_{1.0f, 0.0f};
    kit::Spring act_hover_{}, act_press_{}, close_hover_{}, close_press_{};
    int hot_ = 0, down_ = 0;
    float last_h_ = -1.0f;
    std::function<void()> action_fn_, close_fn_;
};

}  // namespace lg
