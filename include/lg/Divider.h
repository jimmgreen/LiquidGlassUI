// lg/Divider.h —— 玻璃上的接缝：不是一根灰线，而是刻进玻璃的一道槽。
//   刻痕     1px 暗线 + 紧贴的 1px 高光线（光从上 / 左来：槽的一壁背光、另一壁受光）；
//            浅页 黑 10% + 白 85%，深页 黑 45% + 白 7%，玻璃面板与纯色底上都读得出
//   渐隐     两端各约 18%（最多 32 DIP）淡出，像接缝消失在玻璃里，不是被裁断（Fade(false) 关）
//   标签     Text("今天") 时中间鼓出一颗清透玻璃胶囊（与按钮同一套光学），两侧各有一段玻璃细丝
//            与胶囊 smooth-min 融合——接缝在这里“流”成一滴，再流回刻痕（仅横向）
// 横线占满宽度，竖线占满高度；Inset 两端留白。静止零开销；不接收指针。
// Events: 无
// Keys: 无
#pragma once
#include "Control.h"
#include "Draw.h"
#include <string>
#include <string_view>

namespace lg {

class Divider : public lg::ControlOf<Divider> {
public:
    explicit Divider(bool vertical = false) : vertical_(vertical) {}
    explicit Divider(std::wstring_view text) : text_(text) {}

    Divider& Vertical(bool value);
    Divider& Inset(float value);          // 两端留白（DIP）
    Divider& Strong(bool value);          // 槽更深（暗线、高光各 × 1.6）
    Divider& Fade(bool value);            // 两端渐隐（默认开）
    Divider& Ink(lg::Color color);        // 暗线颜色；a = 0 随 Scheme
    Divider& Text(std::wstring_view text);   // 中间的玻璃胶囊标签（空 = 无；仅横向）
    bool Vertical() const noexcept { return vertical_; }

protected:
    lg::Size Measure(lg::Size available, const lg::Theme& theme) override;
    void Prepare(lg::Painter& painter, const lg::Theme& theme) override;
    void Draw(lg::Painter& painter, const lg::Theme& theme) override;
    bool HitTransparent() const noexcept override { return true; }
    lg::AutomationControlType AutomationType() const noexcept override {
        return lg::AutomationControlType::Separator;
    }
    std::wstring AutomationName() const override { return text_; }

private:
    bool HasLabel() const noexcept { return !vertical_ && !text_.empty(); }
    lg::Rect Capsule() const;
    // 一段刻痕：from..to 沿主轴，at = 横轴位置；两端按 fade_lo / fade_hi 渐隐。
    void Groove(lg::Painter& painter, float from, float to, float at, bool fade_lo, bool fade_hi, lg::Color shade,
                lg::Color light) const;

    bool vertical_ = false;
    bool strong_ = false;
    bool fade_ = true;
    float inset_ = 0.0f;
    lg::Color ink_{0.0f, 0.0f, 0.0f, 0.0f};
    std::wstring text_;
    TextRun run_;
};

}  // namespace lg
