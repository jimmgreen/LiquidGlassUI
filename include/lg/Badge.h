// lg/Badge.h —— 玻璃徽章（网站 GlassBadge）：一滴小的着色玻璃，文字“New ▪ New ▪ …”在玻璃
// 下方流过，边缘把经过的字母弯折；背后的东西柔和地透出来。
// 尺寸 64×22（w-16，Width 可改，如 w-24 = 96），默认底色 #3291FF、白字 Geist 12px 半粗；
// 每秒 0.4 圈，指针悬停在“所在的东西”上时加速到 3.5 倍（网站：悬停定位父元素）。
// 关闭动效（MotionScale = 0）时文字静止居中。徽章不接收指针（pointer-events-none）。
#pragma once
#include "Draw.h"
#include "Glass.h"
#include <string>

namespace lg {

class Badge : public GlassOf<Badge> {
public:
    Badge() = default;
    explicit Badge(std::wstring_view text) : text_(text) {}

    Badge& Text(std::wstring_view text);
    // 底色与文字色（网站 className 的 bg-* / text-*）。Tint(color) 等价于 Paint(color)。
    Badge& Paint(lg::Color paint);
    Badge& Ink(lg::Color ink);
    Badge& DotColor(lg::Color dot);
    Badge& Speed(float loops_per_second);
    Badge& Coverage(float tint);   // 底色盖住背景的比例（网站 tint，默认 0.82）
    Badge& Width(float width);     // 默认 64（w-16）
    // 徽章所在的东西（网站：absolute 定位的父元素，例如卡片、图标瓦片）：
    //  · 指针在它上面时文字加速（HOVER_SPEED 3.5）；未设置时看徽章自身。
    //  · color.a > 0 时把它当成徽章背后的色块画进折射源（网站 drawDom 抓拍背后内容），
    //    圆角 radius；徽章贴在瓦片角上时，玻璃里能透出瓦片的颜色。
    // target 须比徽章活得久。
    Badge& Over(const lg::Control& target, lg::Color color = {0.0f, 0.0f, 0.0f, 0.0f}, float radius = 0.0f);

protected:
    lg::Size Measure(lg::Size available, const lg::Theme& theme) override;
    void Draw(lg::Painter& painter, const lg::Theme& theme) override;
    bool TickMotion(float dt) override;
    bool HitTransparent() const noexcept override { return true; }   // pointer-events-none
    lg::AutomationControlType AutomationType() const noexcept override {
        return lg::AutomationControlType::Text;
    }
    std::wstring AutomationName() const override { return accessible_name_.empty() ? text_ : accessible_name_; }

private:
    bool PointerOver() const;

    std::wstring text_;
    TextRun measure_;                                   // 一节“文字 + 12”的宽度（Geist 12 / 600）
    lg::Color paint_{0.196f, 0.569f, 1.0f, 1.0f};   // #3291FF
    lg::Color ink_{1.0f, 1.0f, 1.0f, 1.0f};
    lg::Color dot_{0.0f, 0.0f, 0.0f, 0.0f};          // a = 0 → 同文字色
    float speed_ = 0.4f;
    float coverage_ = 0.82f;
    float width_ = 64.0f;
    float offset_ = 0.0f;
    float rate_ = 1.0f;
    const lg::Control* over_ = nullptr;
    lg::Color over_color_{0.0f, 0.0f, 0.0f, 0.0f};
    float over_radius_ = 0.0f;
};

} // namespace lg
