// lg/Kbd.h —— 液态玻璃键帽：把快捷键画成一排小玻璃键（"Ctrl+Shift+K"，空格分隔的是先后两步，中间写 then）。
//   键帽   一小块玻璃，底下一道“裙边”（键的侧面）让它立起来；文字 12px（Small 11px）
//   按下   Tap()：各键按按下的先后依次沉下去（每键错开 70 ms，裙边被盖住、强调色微光、字变强调色），
//          停一下后一起弹起（略回弹）。Bind(window, fn)：用同一个字符串绑定窗口快捷键，触发时先 Tap 再跑 fn
//   符号   Up / Down / Left / Right 画成 ↑ ↓ ← →
// 尺寸：键高 24（Small 20），键宽 = 文字 + 14（至少与键高相同）；静止零开销。
#pragma once
#include "Draw.h"
#include "Glass.h"
#include "Window.h"
#include <functional>
#include <string>
#include <vector>

namespace lg {

class Kbd : public GlassOf<Kbd> {
public:
    Kbd() = default;
    explicit Kbd(std::wstring_view chord) { Keys(chord); }
    Kbd& Keys(std::wstring_view chord);           // "Ctrl+Shift+K"；"Ctrl+K S" = 先 Ctrl+K 再 S
    Kbd& Small(bool on);
    Kbd& AccentColor(lg::Color color);
    Kbd& Tap();                                 // 按一遍（演示 / 快捷键触发时的回应）
    // 绑定窗口快捷键（只支持单步组合）；控件销毁后自动失效（不再 Tap，fn 照跑）。
    Kbd& Bind(lg::Window& window, std::function<void()> fn);
    const std::wstring& Chord() const noexcept { return chord_; }
    int KeyCount() const noexcept { return static_cast<int>(caps_.size()); }
    bool Flashing() const noexcept { return flash_t_ < kHold(); }

protected:
    lg::Size Measure(lg::Size available, const lg::Theme& theme) override;
    void Prepare(lg::Painter& painter, const lg::Theme& theme) override;
    void Draw(lg::Painter& painter, const lg::Theme& theme) override;
    bool TickMotion(float dt) override;
    lg::AutomationControlType AutomationType() const noexcept override { return lg::AutomationControlType::Text; }
    std::wstring AutomationName() const override;

private:
    struct Cap {
        std::wstring text;
        int sep = 0;          // 前面的分隔：0 无，1 “+”，2 “then”
        kit::Spring press{};
        TextRun run, sep_run;
        float x = 0.0f, w = 0.0f, sep_x = 0.0f;
    };
    float H() const noexcept { return small_ ? 20.0f : 24.0f; }
    float kHold() const noexcept { return static_cast<float>(caps_.size()) * 0.07f + 0.22f; }
    void LayoutCaps();
    void PaintText(lg::Painter& painter, const lg::Theme& theme, bool prepare);

    std::wstring chord_;
    std::vector<Cap> caps_;
    bool small_ = false;
    lg::Color accent_{0.0f, 0.0f, 0.0f, 0.0f};
    float flash_t_ = 1e3f;
    float width_ = 0.0f;
};

}  // namespace lg
