// lg/Steps.h —— 液态玻璃步骤条（向导进度）：一排珠位由一道凹槽连起来。
//   完成   凹槽里是一股强调色液体，从第一步流到当前步：前头（ω19 ζ0.62）先到，尾巴（ω8.5 ζ0.92）后跟，
//          往回退时液体沿原路收回；走过的珠位凝成强调色实色玻璃珠，里面一个白色 ✓
//   当前   强调色实色玻璃珠，外圈一道柔光呼吸一次（只在到达时，静止零开销），里面是步号
//   未到   淡凹坑 + 步号（黑 5% / 白 8%，与 Rating 的空位同一种）
//   走完   Finish()：最后一颗也凝成 ✓，一道四色波（Sweep 的小号：pale 领头、light、强调色、deep 拖尾）
//          从第一步流到最后一步，每颗珠被波前经过时鼓一下（约 1.1 s，只放一次；减少动态时不放）；
//          之后 Current / Next / Prev 回到普通状态
//   标题在珠下居中（13px，当前步加粗），说明在标题下（12px 淡色）；放不下时省略号
//   Clickable(true) 时可以点到走到过的任一步（悬停的珠鼓起 1.06），没走到过的步不可点
// 尺寸：珠 28，凹槽 4；高 28 + 标题行（+ 说明行）；宽 = Width(...)，否则可用宽（Bounded），再否则 560。静止零开销。
// Events: OnChange(index)
// Keys（Clickable 时）: ← → 在走到过的步之间移动，Home / End（Next / Prev 由代码调用不受限）
#pragma once
#include "Draw.h"
#include "Glass.h"
#include <functional>
#include <string>
#include <vector>

namespace lg {

class Steps : public GlassOf<Steps> {
public:
    Steps() = default;
    int Add(std::wstring_view title, std::wstring_view description = {});
    Steps& Current(int index);       // 不触发回调；带动画
    Steps& Next();                   // 触发回调
    Steps& Prev();                   // 触发回调
    Steps& Finish();                 // 走完：所有步都 ✓ + 达成波（不触发回调）
    bool Finished() const noexcept { return finished_; }
    Steps& Clickable(bool clickable);
    Steps& AccentColor(lg::Color color);
    Steps& Width(float width);       // 0 = 可用宽（Bounded），否则 560
    Steps& OnChange(std::function<void(int)> fn) { change_ = std::move(fn); return *this; }
    int Current() const noexcept { return current_; }
    int Count() const noexcept { return static_cast<int>(steps_.size()); }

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
    bool Focusable() const noexcept override { return clickable_ && Count() > 1; }
    lg::CursorShape CursorAt(lg::Point local) const override;
    lg::AutomationControlType AutomationType() const noexcept override { return lg::AutomationControlType::List; }
    std::wstring AutomationName() const override;
    int AutomationItemCount() const noexcept override { return Count(); }
    std::wstring AutomationItemName(int i) const override;
    int AutomationSelectedIndex() const noexcept override { return current_; }
    bool AutomationSelectIndex(int i) override;

private:
    struct Step {
        std::wstring title, description;
        kit::Spring fill{};   // 0 = 凹坑，1 = 凝成实色珠
        TextRun num, title_run, desc_run;
    };
    float NodeX(int i) const;          // 相对控件
    int HitNode(lg::Point local) const;
    bool CanClick(int i) const noexcept;
    void Go(int index, bool notify);
    bool Done(int i) const noexcept { return i < current_ || finished_; }   // 画 ✓
    bool HasDescriptions() const noexcept;
    void PaintText(lg::Painter& painter, const lg::Theme& theme, bool prepare);

    std::vector<Step> steps_;
    int current_ = 0, reached_ = 0, hot_ = -1, down_ = -1;   // reached_：走到过的最远一步
    bool clickable_ = false, placed_ = false, finished_ = false;
    float crest_ = -1.0f;              // 达成波 0..1（< 0 = 没在放）
    int popped_ = 0;                   // 已被波前经过的珠数
    lg::Color accent_{0.0f, 0.0f, 0.0f, 0.0f};
    float width_ = 0.0f;
    kit::Spring head_{}, tail_{};      // 凹槽里液体的前头 / 尾巴（单位：步）
    kit::Spring halo_{};               // 到达时的一圈柔光（1 → 0）
    std::function<void(int)> change_;
};

}  // namespace lg
