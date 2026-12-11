// lg/Overlay.h —— 层叠面板：底下是内容，上面钉着浮动的玻璃（工具条、缩放胶囊、页码……）。
//   默认    子级铺满（第一个子级通常是内容 / 画布）
//   Pin     把某个子级钉到九宫格的一个位置（按它自己的期望尺寸，离边 margin），后加的在上层
//   Reveal  显示 / 隐藏钉住的子级：朝它靠的那条边滑出 22 DIP 并淡出（ω16 ζ0.82，回来时略回弹 ζ0.7），
//           完全隐藏后不再接收指针；居中的只淡入淡出。关闭动效时直接切换
// 比 ZStack 多了逐个子级的锚点和显隐动画；静止时零开销（不跑时钟）。
#pragma once
#include "Control.h"
#include "Kit.h"
#include <vector>

namespace lg {

enum class Place : uint8_t {
    Fill,
    TopLeft, Top, TopRight,
    Left, Center, Right,
    BottomLeft, Bottom, BottomRight,
};

class Overlay : public lg::PanelOf<Overlay> {
public:
    Overlay() = default;

    // child 必须已经是本面板的子级。margin：离边距离（DIP）。
    Overlay& Pin(lg::Control& child, Place place, float margin_x = 16.0f, float margin_y = 16.0f);
    Overlay& Reveal(lg::Control& child, bool shown);
    bool Revealed(const lg::Control& child) const;

protected:
    lg::Size Measure(lg::Size available, const lg::Theme& theme) override;
    void Arrange(const lg::Rect& absolute) override;
    bool OnAnimate(float dt) override;
    void PushChildDrawAt(size_t index, lg::Painter& painter) const override;
    void PopChildDrawAt(size_t index, lg::Painter& painter) const override;

private:
    struct Pinned {
        const lg::Control* child = nullptr;
        Place place = Place::Fill;
        float mx = 16.0f, my = 16.0f;
        bool shown = true;
        kit::Spring t{1.0f, 0.0f};   // 显示进度
    };
    Pinned* Find(const lg::Control& child);
    const Pinned* Find(const lg::Control& child) const;
    int IndexOf(const lg::Control& child) const;
    void PlaceChildren();

    std::vector<Pinned> pins_;
};

}  // namespace lg
