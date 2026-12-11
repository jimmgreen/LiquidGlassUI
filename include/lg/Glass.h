// lg/Glass.h —— 玻璃控件基类（CRTP）：材质/着色、网站的悬停与按压弹簧、
// 按下的光（GLOW：按钮）与按住的白光（LIGHT：所有玻璃）、边缘光向指针倾斜。
// 弹簧与光的数值全部来自 lg/Kit.h（engine.ts 原值）。
#pragma once
#include "GlassPaint.h"
#include "Control.h"
#include <algorithm>
#include <cmath>

namespace lg {

template <class D>
class GlassOf : public lg::ControlOf<D> {
public:
    D& Material(const lg::Material& material) {
        material_ = material;
        own_material_ = true;
        this->Invalidate();
        return this->Self();
    }
    D& Material(MaterialKind kind) { return Material(lg::Material::Of(kind)); }
    // 实色玻璃（网站 material="tinted"）：a = 颜色盖住页面的比例。a = 0 取消。
    D& Tint(lg::Color color) {
        tint_ = color;
        this->Invalidate();
        return this->Self();
    }

protected:
    lg::Material ResolveMaterial() const {
        lg::Material m = own_material_ ? material_ : HostMaterial(*this);
        if (tint_.a > 0.0f) {
            m.tinted = true;
            m.color = tint_;
        }
        return m;
    }

    // ---- 指针 ----
    void OnMouseEnter() override {
        lg::ControlOf<D>::OnMouseEnter();
        hovered_ = true;
        this->Animate();
    }
    void OnMouseLeave() override {
        lg::ControlOf<D>::OnMouseLeave();
        hovered_ = false;
        this->Animate();
    }
    void OnMouseMove(lg::Point local, uint32_t buttons) override {
        (void)buttons;
        pointer_ = local;
        if (hovered_) this->Animate();
    }

    // 按下：记录光的落点（相对 glass 中心，DIP），按钮再点亮 GLOW。
    void BeginPress(lg::Point local, const lg::Rect& glass_abs, bool button) {
        pressed_ = true;
        const auto& a = this->AbsoluteBounds();
        const float cx = glass_abs.x - a.x + glass_abs.w * 0.5f;
        const float cy = glass_abs.y - a.y + glass_abs.h * 0.5f;
        light_at_ = {std::clamp(local.x - cx, -glass_abs.w * 0.5f, glass_abs.w * 0.5f),
                     std::clamp(local.y - cy, -glass_abs.h * 0.5f, glass_abs.h * 0.5f)};
        if (button) Flash(light_at_, glass_abs, false);
        this->Animate();
    }
    void EndPress() {
        pressed_ = false;
        this->Animate();
    }

    // GLOW：engine.ts flash()。at = 相对玻璃中心；brief = GLOW_BRIEF（透镜停下时的轻闪）。
    void Flash(lg::Point at, const lg::Rect& glass_abs, bool brief) {
        if (flash_.x < 0.08f) spread_.Snap(0.0f);
        flash_at_ = at;
        flash_brief_ = brief;
        flash_height_ = glass_abs.h;
        flash_small_ = 1.0f - kit::Smooth(2.0f, 2.4f, glass_abs.w / std::max(glass_abs.h, 1.0f));
        const kit::GlowSet t = GlowTune();
        flash_level_ = std::min(std::max(flash_.x, 0.0f) + 1.0f, t.stack);
        flash_hold_ = t.hold;
        this->Animate();
    }

    bool OnAnimate(float dt) override {
        const bool base = lg::ControlOf<D>::OnAnimate(dt);
        const bool moving = TickMotion(std::min(dt, 0.05f));
        this->Invalidate();
        return base || moving;
    }

    // 透镜膨胀的目标（默认 = 按住）；开关穿越时也保持膨胀。
    virtual float PressTarget() const { return pressed_ ? 1.0f : 0.0f; }

    // 派生类追加自己的弹簧时覆盖，并调用 GlassOf::TickMotion。
    virtual bool TickMotion(float dt) {
        const bool still = this->MotionScale() <= 0.0f;
        const float h = hovered_ && this->Enabled() ? 1.0f : 0.0f;
        const float p = PressTarget();
        if (still) {
            hover_x_.Snap(h);
            hover_y_.Snap(h);
            press_.Snap(p);
            light_.Snap(pressed_ ? 1.0f : 0.0f);
            flash_.Snap(0.0f);
            spread_.Snap(0.0f);
            flash_hold_ = 0.0f;
            aim_mix_ = h;
            return false;
        }
        bool moving = hover_x_.Step(h, kit::kHoverX, dt);
        moving = hover_y_.Step(h, kit::kHoverY, dt) || moving;
        moving = press_.Step(p, kit::kPress, dt) || moving;
        // LIGHT：按住时上升（略回弹），松开后淡出。
        moving = light_.Step(pressed_ ? 1.0f : 0.0f, pressed_ ? kit::kLight.rise : kit::kLight.fade, dt) || moving;
        // GLOW：上升 → 保持 hold → 淡出并扩散。
        const bool lit = pressed_ || flash_hold_ > 0.0f;
        const bool holding = flash_hold_ > 0.0f;
        flash_hold_ = std::max(0.0f, flash_hold_ - dt);
        const kit::GlowSet t = GlowTune();
        const bool a = flash_.Step(lit ? flash_level_ : 0.0f, {lit ? t.rise_speed : t.fade_speed, 1.0f}, dt);
        const bool b = spread_.Step(lit || flash_.x > 0.004f ? 1.0f : 0.0f, {t.spread_speed, 1.0f}, dt);
        moving = holding || a || (b && flash_.x > 0.004f) || moving;
        // 指针在场：边缘光倾斜（网站 pointer.mix 随指针出现/离开渐变）。
        const float mix_target = h;
        aim_mix_ += (mix_target - aim_mix_) * std::min(1.0f, dt * 10.0f);
        if (std::fabs(aim_mix_ - mix_target) < 0.002f) aim_mix_ = mix_target;
        else moving = true;
        return moving;
    }

    kit::GlowSet GlowTune() const {
        kit::GlowSet t = kit::kGlow;
        const kit::GlowSet& s = kit::kGlowSmall;
        const float k = std::clamp(flash_small_, 0.0f, 1.0f);
        t.reach = kit::Lerp(t.reach, s.reach, k);
        t.spread = kit::Lerp(t.spread, s.spread, k);
        t.rise_speed = kit::Lerp(t.rise_speed, s.rise_speed, k);
        if (flash_brief_) {
            t.hold = kit::kGlowBrief.hold;
            t.rise_speed = kit::kGlowBrief.rise_speed;
            t.fade_speed = kit::kGlowBrief.fade_speed;
            t.spread_speed = kit::kGlowBrief.spread_speed;
        }
        return t;
    }

    // 把光写进 GlassPaint（glass_abs = 玻璃当前绝对矩形）。
    void FillLight(GlassPaint& g, const lg::Rect& glass_abs, bool dark) const {
        const auto& a = this->AbsoluteBounds();
        const float cx = glass_abs.x + glass_abs.w * 0.5f, cy = glass_abs.y + glass_abs.h * 0.5f;
        const float dx = a.x + pointer_.x - cx, dy = a.y + pointer_.y - cy;
        const float d = std::sqrt(dx * dx + dy * dy);
        // 网站：光向按半度取整，避免指针微动就重画。
        g.light.aim = d > 0.5f ? std::round(std::atan2(dy, dx) * (360.0f / 3.14159265f)) * (3.14159265f / 360.0f)
                               : -1.5707963f;
        g.light.aim_mix = aim_mix_;
        if (flash_.x > 0.004f) {
            const kit::GlowSet t = GlowTune();
            const float reach_far = kit::Saturate(spread_.x);
            g.light.glow = flash_at_;
            g.light.glow_radius = flash_height_ * (t.reach + t.spread * reach_far);
            g.light.glow_amount = std::max(0.0f, flash_.x) * t.amount;
        }
        const float shine = kit::Saturate(light_.x);
        if (shine > 0.0f) {
            const float side = std::max(glass_abs.w, glass_abs.h) * 0.5f;
            g.light.light = light_at_;
            g.light.light_radius = std::clamp(kit::kLight.size * 2.0f * side, kit::kLight.size_min, kit::kLight.size_max);
            g.light.light_white = shine * (dark ? kit::kLight.strength_dark : kit::kLight.strength);
        }
    }

    static float Clamp01(float v) noexcept { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }
    static bool LocalInside(const lg::Rect& r, lg::Point p) noexcept {
        return p.x >= 0.0f && p.y >= 0.0f && p.x <= r.w && p.y <= r.h;
    }
    // 页面配色（宿主 Scheme 优先）。下面两个成员在控件成员函数里遮蔽同名自由函数，
    // 现有控件里的 IsDarkTheme(theme) / Surface(theme) 因而自动跟随宿主的明暗。
    PageColors Page(const lg::Theme& theme) const noexcept { return PageOf(*this, theme); }
    bool IsDarkTheme(const lg::Theme& theme) const noexcept { return Page(theme).dark; }
    // 页面底色（网站 surfaceColorOf：预览台 stage）。
    lg::Color Surface(const lg::Theme& theme) const noexcept { return Page(theme).stage; }
    // 清透玻璃上的文字色（data-glass-tone：浅色玻璃 neutral-900，深色玻璃白）。
    lg::Color GlassInk(const lg::Theme& theme) const noexcept {
        return Page(theme).dark ? lg::Color{1.0f, 1.0f, 1.0f, 1.0f} : neutral::k900;
    }

    lg::Material material_{};
    lg::Color tint_{0.0f, 0.0f, 0.0f, 0.0f};
    bool own_material_ = false;
    bool hovered_ = false;
    bool pressed_ = false;
    lg::Point pointer_{};
    kit::Spring hover_x_{}, hover_y_{}, press_{}, light_{};
    kit::Spring flash_{}, spread_{};
    lg::Point light_at_{}, flash_at_{};
    float flash_level_ = 0.0f, flash_hold_ = 0.0f, flash_small_ = 0.0f, flash_height_ = 0.0f;
    bool flash_brief_ = false;
    float aim_mix_ = 0.0f;
};

} // namespace lg
