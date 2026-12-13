// lg/TeachingTip.h —— 液态玻璃引导气泡（网站没有，按 ColorPicker 的“面板从珠子里流出来”设计）：
//   目标控件边上凝出一颗强调色实色玻璃小珠（d 12，回弹），磨砂面板从珠子里流出来——远边领先、近边跟着；
//   展开后珠子和面板之间一直留着一道细颈（smooth-min 融合），这道液体的颈就是“指向”，不是画上去的三角。
//   面板：图标 + 标题（15px semibold）+ ×；正文（14px，自动换行）；底部左边步点（当前步是强调色小胶囊），
//   右边次要按钮（淡墨底）与主按钮（强调色实色玻璃）。按钮按住时微缩、主按钮亮起 GLOW。
//   换目标（Target）时，珠子与面板一起沿弹簧滑到新目标（ω14 ζ0.78），高度随内容变化（ω16 ζ0.8）——
//   分步引导时整个气泡像一滴液体在页面上流动。
//   关上：内容先走，面板沿原路流回珠子，珠子再化掉。非模态：页面照常可点；LightDismiss(true) 时点外面就关。
//   放哪边：Side（默认 Auto：下 → 上 → 右 → 左，放得下为准），面板沿另一轴居中、贴在宿主内。
// Events: OnClose()；Action / Secondary 的回调（主按钮没给回调时按下就关）
// Keys: 打开时焦点在气泡上：Enter 主按钮，Esc 关
#pragma once
#include "Draw.h"
#include "Glass.h"
#include "GlassHost.h"
#include <functional>
#include <string>

namespace lg {

enum class TipSide : uint8_t { Auto, Bottom, Top, Right, Left };

class TeachingTip : public GlassOf<TeachingTip>, private TopLayer {
public:
    TeachingTip() = default;
    ~TeachingTip() override;

    TeachingTip& Target(lg::Control& target);         // 打开时换目标：气泡流过去
    TeachingTip& Title(std::wstring_view text);
    TeachingTip& Text(std::wstring_view text);
    TeachingTip& Icon(lg::Icon icon);
    TeachingTip& Action(std::wstring_view label, std::function<void()> fn = {});
    TeachingTip& Secondary(std::wstring_view label, std::function<void()> fn = {});
    TeachingTip& ShowClose(bool show);
    TeachingTip& Step(int index, int count);          // 0 起；count ≤ 1 不显示步点
    TeachingTip& Side(TipSide side);
    TeachingTip& Width(float width);                  // 默认 304
    TeachingTip& LightDismiss(bool on);
    TeachingTip& AccentColor(lg::Color color);
    TeachingTip& OnClose(std::function<void()> fn) { close_ = std::move(fn); return *this; }

    void Open();
    void Close();
    bool IsOpen() const noexcept { return open_; }

protected:
    lg::Size Measure(lg::Size, const lg::Theme&) override { return {0.0f, 0.0f}; }
    void Draw(lg::Painter&, const lg::Theme&) override {}
    bool OnKey(uint32_t vk) override;
    bool TickMotion(float dt) override;
    bool Focusable() const noexcept override { return open_; }
    bool HitTransparent() const noexcept override { return true; }
    lg::AutomationControlType AutomationType() const noexcept override { return lg::AutomationControlType::Group; }
    std::wstring AutomationName() const override { return title_.empty() ? text_ : title_; }

private:
    // ---- TopLayer ----
    void PrepareTop(lg::Painter& painter, const lg::Theme& theme) override;
    void DrawTop(lg::Painter& painter, const lg::Theme& theme) override;
    bool CapturesTop(lg::Point p) const override;
    void TopMouseDown(lg::Point p, uint32_t buttons) override;
    void TopMouseMove(lg::Point p, uint32_t buttons) override;
    void TopMouseUp(lg::Point p, uint32_t buttons) override;
    void TopMouseLeave() override;
    lg::CursorShape TopCursor(lg::Point p) const override;
    void TopDetached() override {
        host_ = nullptr;
        attached_ = false;
    }

    enum class Part : int8_t { None = -1, Panel, Close, Primary, Secondary };
    struct Frame {
        TipSide side = TipSide::Bottom;
        lg::Rect bead{};        // 珠子此刻的玻璃
        lg::Rect panel{};       // 面板最终位置（绝对）
        lg::Rect blob{};        // 面板玻璃此刻的形状
        float blob_r = 0.0f;
        float k = 0.0f, neck_x = 0.0f, neck_w = 0.0f;
        float out = 0.0f;       // 伸出程度（投影）
        float content = 0.0f;   // 内容不透明度
    };
    struct Layout {             // 相对面板左上角
        lg::Rect icon{}, title{}, close{}, body{}, primary{}, secondary{};
        float dots_y = 0.0f;
        float h = 0.0f;
    };

    bool TargetRect(lg::Rect& out) const;
    TipSide ResolveSide(const lg::Rect& t, float h) const;
    lg::Point AnchorFor(const lg::Rect& t, TipSide side) const;
    Layout MakeLayout() const;
    Frame Geometry() const;
    Part PartAt(lg::Point p) const;
    void Attach();
    void Detach();
    void Repaint();
    void Retarget(bool snap);
    void Press(Part part);
    void PaintTinted(lg::Painter& painter, const lg::Theme& theme, const lg::Rect& r, lg::Color color, float rest_h,
                     float press, float alpha, const GlassShape* neighbor = nullptr, float k = 0.0f,
                     float neck_x = 0.0f, float neck_w = 0.0f);
    void PaintContent(lg::Painter& painter, const lg::Theme& theme, const Frame& f, bool prepare);

    lg::WeakRef<lg::Control> target_;
    std::wstring title_, text_, primary_, secondary_;
    std::function<void()> primary_fn_, secondary_fn_, close_;
    lg::Icon icon_ = lg::Icon::None;
    bool show_close_ = true, light_dismiss_ = false;
    int step_ = 0, steps_ = 0;
    TipSide side_ = TipSide::Auto, placed_side_ = TipSide::Bottom;
    float width_ = 304.0f, body_h_ = 40.0f;
    lg::Color accent_{0.0f, 0.0f, 0.0f, 0.0f};

    GlassHost* host_ = nullptr;
    bool attached_ = false, open_ = false;
    kit::Spring lead_{}, follow_{}, bead_{};    // 面板远边 / 近边；珠子凝出
    kit::Spring ax_{}, ay_{}, ph_{};            // 珠心（随目标滑动）；面板高度
    Part hot_ = Part::None, down_ = Part::None;
    kit::Spring press_primary_{}, press_secondary_{};
    TextRun title_run_, primary_run_, secondary_run_;
};

}  // namespace lg
