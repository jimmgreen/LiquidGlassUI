// lg/Card.h —— 玻璃卡片（网站 GlassCard）：纵向容器。卡面磨砂并着色（白 85%，暗色页面为
// #282828 的 62% + 白色内描边 + 黑色外细线），边缘每点看向中心（Glisse 的径向弯折，(1-d/(0.7×半短边))^12），
// 背后的东西在边缘被拉弯；透过的颜色饱和度 ×1.5。
// 交互（glass-card.tsx + engine.ts LIGHT）：卡片装内容、不是按钮——不随指针膨胀、没有按下的光（GLOW）、
// 边缘光不朝指针转；它是“表面”，按住时按点处有一团白光（亮页 0.3 / 暗页 0.16，半径 0.9 × 长边，
// 夹在 36..180），按住多久亮多久，光停在按下的地方不跟手，松开后 0.42 s 淡出。
// 卡片下方的页面内容（例如滚动的色条）用 Under 交给玻璃，玻璃每帧重新弯折它（网站 live）。
#pragma once
#include "GlassPaint.h"
#include "Control.h"

namespace lg {

class Card : public lg::StackPanel {
public:
    Card();
    Card& Material(const lg::Material& material);
    Card& Material(MaterialKind kind) { return Material(lg::Material::Of(kind)); }
    Card& Radius(float radius);
    Card& Coverage(float tint);   // 网站 tint：着色盖住背景的比例（默认 0.85 / 暗色 0.62）
    Card& Under(UnderFn fn) {
        under_ = std::move(fn);
        return *this;
    }

protected:
    void Draw(lg::Painter& painter, const lg::Theme& theme) override;
    bool OnAnimate(float dt_seconds) override;
    // 按在卡片的内容（文字、图标）上也算按在卡片上；只有可交互的子控件（按钮等）自己收指针。
    bool CapturesOverlay(lg::Point p) const override;
    void OnMouseDown(lg::Point local, uint32_t buttons) override;
    void OnMouseUp(lg::Point local, uint32_t buttons) override;

private:
    lg::Material material_{};
    bool own_material_ = false;
    float radius_ = 28.0f;   // glass-card.tsx rounded-[28px]
    float coverage_ = -1.0f;
    UnderFn under_;
    std::vector<GlassOverlay> under_buf_;
    kit::Spring light_{};
    bool pressed_ = false;
    lg::Point light_at_{};   // 相对卡片中心（DIP）
};

} // namespace lg
