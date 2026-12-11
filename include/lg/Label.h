// lg/Label.h —— 页面文字：随 Scheme（浅 / 深）取正文、次级、三级或状态色，玻璃上下都清楚。
//   单行     放不下时尾部省略“…”；指针停留时一块面玻璃从文字本身长出来、向右流开，
//            全文在玻璃里原位续上（文字不跳），离开后缩回（替代系统提示框）
//   多行     Wrap(true) 按可用宽度换行；MaxLines(n) 超出时末行省略，停留时玻璃向下流开显示全部行
//   通透     次级 / 三级色是半透明的前景色（不是实色灰），放在彩色玻璃上会透出底色（vibrancy）
// 字号字重按网站排版（默认 Geist，中文由系统字体回退），Role 给出常用预设：
//   Display 32/600 · Title 20/600 · Subtitle 16/600 · Body 14/400 · BodyStrong 14/600
//   Caption 12/400 · CaptionStrong 12/600 · Overline 11/600 · Mono 13/400 · Numeric 14/500
// 静止零开销：只在文字、字体或宽度变化时重排；只在展开 / 收起时请求动画时钟。
// 默认不接收指针（被省略或有提示时才接收）。Reveal(false) 关掉玻璃展开，改用普通提示。
// Events: 无
// Keys: 无（不可聚焦）
#pragma once
#include "Control.h"
#include "GlassHost.h"
#include "Kit.h"
#include <cstdint>
#include <string>
#include <string_view>

namespace lg {

enum class LabelTone : uint8_t { Primary, Secondary, Tertiary, Accent, Success, Warning, Danger };

class Label : public lg::ControlOf<Label>, public TopLayer {
public:
    Label() = default;
    explicit Label(std::wstring_view text, lg::TextRole role = lg::TextRole::Body);
    Label(std::wstring_view text, float size, uint16_t weight = 400);
    ~Label() override;

    Label& Text(std::wstring_view text);
    const std::wstring& Text() const noexcept { return text_; }
    // 预设字号字重（见文件头）；之后的 FontSize / Weight 可再覆盖。
    Label& Role(lg::TextRole role);
    Label& FontSize(float size);
    Label& Weight(uint16_t weight);
    Label& Family(std::wstring_view family);   // 空 = OverlayFontFamily()（Geist）
    Label& Italic(bool value);
    Label& Tone(LabelTone tone);
    // 固定文字色；a = 0 恢复随 Tone 与 Scheme。
    Label& Ink(lg::Color color);
    Label& TextAlign(lg::Align align);         // 行在控件里的水平对齐，默认 Leading
    Label& Wrap(bool value);
    Label& MaxLines(int lines);                // 0 = 不限（仅 Wrap 时有意义）
    Label& LineHeight(float px);               // 0 = 字体自然行高
    Label& Reveal(bool value);                 // 省略时停留展开全文的玻璃（默认开）

    LabelTone Tone() const noexcept { return tone_; }
    bool Wrap() const noexcept { return wrap_; }
    // 当前显示的是否是省略后的文字。
    bool Truncated() const noexcept { return truncated_; }

protected:
    lg::Size Measure(lg::Size available, const lg::Theme& theme) override;
    void Arrange(const lg::Rect& absolute) override;
    void Prepare(lg::Painter& painter, const lg::Theme& theme) override;
    void Draw(lg::Painter& painter, const lg::Theme& theme) override;
    bool HitTransparent() const noexcept override { return !HasToolTip() && !(reveal_ && truncated_); }
    void OnMouseEnter() override;
    void OnMouseLeave() override;
    bool OnAnimate(float dt_seconds) override;
    // TopLayer：展开的玻璃画在所有控件之上。
    void PrepareTop(lg::Painter& painter, const lg::Theme& theme) override;
    void DrawTop(lg::Painter& painter, const lg::Theme& theme) override;
    void TopDetached() override {
        host_ = nullptr;
        attached_ = false;
    }
    lg::AutomationControlType AutomationType() const noexcept override {
        return lg::AutomationControlType::Text;
    }
    std::wstring AutomationName() const override { return accessible_name_.empty() ? text_ : accessible_name_; }

private:
    void Changed();
    // 按宽度排版（含省略）；返回内容尺寸。
    lg::Size Fit(float width);
    lg::TextTypography Typography() const;
    lg::Color InkOf(const lg::Theme& theme) const;
    lg::Point Origin() const;
    void Paint(lg::Painter& painter, const lg::Theme& theme, bool prepare);
    void PaintReveal(lg::Painter& painter, const lg::Theme& theme, bool prepare);
    lg::Rect RevealRect(float t) const;        // t = 0 贴着文字，1 = 全文（绝对 DIP）

    std::wstring text_;
    std::wstring family_;
    float size_ = 14.0f;
    uint16_t weight_ = 400;
    bool italic_ = false;
    LabelTone tone_ = LabelTone::Primary;
    lg::Color ink_{0.0f, 0.0f, 0.0f, 0.0f};
    lg::Align align_ = lg::Align::Leading;
    bool wrap_ = false;
    int max_lines_ = 0;
    float line_height_ = 0.0f;

    lg::TextLayout layout_;
    std::wstring shown_;          // 实际排版的文字（可能带“…”）
    float laid_width_ = -1.0f;    // 上次排版的宽度；< 0 = 需要重排
    lg::Size content_{0.0f, 0.0f};
    float natural_w_ = 0.0f;      // 不换行、不省略时的整行宽
    bool truncated_ = false;
    bool auto_tip_ = false;       // 提示是本控件因省略而自动设的
    float arranged_w_ = -1.0f;    // 上次实际排布的宽度（多行：父级给无限宽时据此量高）
    float measured_h_ = -1.0f;    // 上次 Measure 报告的高度
    // 玻璃展开
    bool reveal_ = true;
    bool open_ = false;
    float wait_ = 0.0f;
    float fade_ = 0.0f;
    kit::Spring grow_{};
    lg::TextLayout full_;         // 全文（单行不换行 / 多行按当前宽换行）
    float full_for_w_ = -1.0f;
    lg::Size full_size_{0.0f, 0.0f};
    GlassHost* host_ = nullptr;
    bool attached_ = false;
};

}  // namespace lg
