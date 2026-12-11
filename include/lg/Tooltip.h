// lg/Tooltip.h —— 玻璃提示（网站没有，按 Dialog / Toast 的面玻璃设计）：包住一个控件，
//   指针在它上面（含子控件）静置 0.5 s，或者键盘焦点落到它里面，就从它的边上冒出一个玻璃小胶囊：
//   面玻璃（Dialog 的 PANE：10.25px 磨砂、60% 白 / 黑），h28，px10，Caption 12px medium，阴影 0 4 14 / 10%。
//   出场：从朝向控件的那一边长出来——缩放 0.86→1（弹簧 ω22 ζ0.68，略冲过头）、0.12 s 淡入，
//   文字从 3px 模糊聚焦；离开 0.1 s 后退场（0.1 s 淡出、缩回 0.94，文字糊掉）。
//   一个提示刚关不到 0.4 s 时指到另一个上，直接出现，不再等（同一页面的提示接力）。
//   放不下就翻到对边；左右超出宿主时向里推（与宿主边留 8）。
//   接管模式 Track(window)：不包控件，整个窗口放一个（尺寸 0，放进 GlassHost 任意位置）。它跟随窗口
//   当前悬停控件自己的 ToolTip() 文字，用同一枚玻璃胶囊显示，并让那些控件的窗口原生提示静音——
//   应用里所有 .ToolTip(text) 不用改就换成玻璃提示。文字里“  ·  ”之后的部分（快捷键）排成次级第二行；
//   过长的说明在中文标点处折成两行（单行最宽约 300）。按下 / 滚轮 / 按键时收起，换到别的控件才再出。
//   指针移动经窗口原生消息起钟，静止时不走帧。
// Events: 无
// Keys: 无（自己不取焦点；子控件取得可见的键盘焦点时显示，焦点离开时关）
#pragma once
#include "Draw.h"
#include "GlassHost.h"
#include "GlassPaint.h"
#include "Kit.h"
#include "Control.h"
#include "Window.h"
#include <string>
#include <vector>

namespace lg {

enum class TooltipSide : uint8_t { Top, Bottom, Left, Right };

class Tooltip : public lg::StackPanel, public TopLayer {
public:
    Tooltip();
    explicit Tooltip(std::wstring_view text, TooltipSide side = TooltipSide::Top);
    ~Tooltip() override;

    Tooltip& Text(std::wstring_view text);
    Tooltip& Side(TooltipSide side);
    Tooltip& Delay(float seconds);
    // 接管窗口提示（见文件头）。window 要比本控件活得久（通常就是控件所在的窗口）。
    Tooltip& Track(lg::Window& window);

protected:
    void Draw(lg::Painter& painter, const lg::Theme& theme) override;
    bool OnAnimate(float dt_seconds) override;

    // TopLayer
    void PrepareTop(lg::Painter& painter, const lg::Theme& theme) override;
    void DrawTop(lg::Painter& painter, const lg::Theme& theme) override;
    void TopDetached() override {
        host_ = nullptr;
        attached_ = false;
    }

private:
    bool Wanted() const;            // 指针在里面，或子控件有可见的键盘焦点
    bool FocusInside() const;
    bool HoveredInside() const;
    lg::Rect Bubble(TooltipSide& side) const;   // 静止位置（窗口 DIP）与实际朝向
    void PaintBubble(lg::Painter& painter, const lg::Theme& theme, bool prepare);
    // 接管模式
    const lg::Control* TrackTarget() const;       // 当前悬停、带提示、可用的控件
    void Native(uint32_t msg);
    void Load(const lg::Control& target);          // 读文字与锚点（只拷贝，不留指针去解引用）
    void Layout();                                 // 文字 → 行
    float BubbleW() const;
    float BubbleH() const;

    struct Line {
        TextRun run;
        bool hint = false;
    };

    std::wstring text_;
    std::vector<Line> lines_;      // 排好的行（普通模式只有一行）
    std::wstring laid_;            // lines_ 对应的文字
    bool track_ = false;
    const void* owner_ = nullptr;  // 接管模式：正在显示谁的提示（只比较地址）
    lg::Rect anchor_{};            // 接管模式：锚点（窗口 DIP）
    bool hushed_ = false;          // 按下 / 滚轮 / 按键后收起，直到换控件
    const void* hushed_owner_ = nullptr;
    lg::Connection native_;
    TooltipSide side_ = TooltipSide::Top;
    float delay_ = 0.5f;
    GlassHost* host_ = nullptr;
    bool attached_ = false;
    bool open_ = false;
    float wait_ = 0.0f;     // 进入后累计（开）/ 离开后累计（关）
    kit::Spring scale_{};
    float fade_ = 0.0f;     // 0..1
};

}  // namespace lg
