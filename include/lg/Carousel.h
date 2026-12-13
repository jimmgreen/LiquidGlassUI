// lg/Carousel.h —— 液态玻璃轮播：圆角画框里横排的图片，玻璃浮在图片上（真的折射下面的画面）。
//   画面     每张图按 UniformToFill 铺满画框，翻页时图片相对画框做 0.3 倍视差；底部一层渐暗衬着标题 / 说明
//   页码     底部居中一枚清透玻璃胶囊，里面一排小白点；当前页是一颗白色液珠：前头先走、尾巴后到，
//            相邻拉成液柱、远处断开再融回（与 Calendar / Toolbar 同一套）
//   箭头     左右两颗清透玻璃圆珠，指针进画框时浮现（ω14 ζ0.8），按下从按点进光；到头的一侧淡掉
//   拖动     跟手；两端橡皮筋（越拉越沉）；松手按速度 / 位移落到最近的一页（ω13 ζ0.8，略过冲）
// 静止零开销。
// Events: OnChange(index)
// Keys: ← → 翻页，Home / End
#pragma once
#include "Draw.h"
#include "Glass.h"
#include "IconImage.h"
#include <functional>
#include <string>
#include <vector>

namespace lg {

class Carousel : public GlassOf<Carousel> {
public:
    Carousel() = default;
    int Add(IconImage image, std::wstring_view title = {}, std::wstring_view caption = {});
    Carousel& Select(int index);                 // 滑过去（不触发回调）
    Carousel& Height(float height);              // 默认 280
    Carousel& CornerRadius(float radius);        // 默认 24
    Carousel& OnChange(std::function<void(int)> fn) { change_ = std::move(fn); return *this; }
    int Index() const noexcept { return index_; }
    int Count() const noexcept { return static_cast<int>(slides_.size()); }

protected:
    lg::Size Measure(lg::Size available, const lg::Theme& theme) override;
    void Prepare(lg::Painter& painter, const lg::Theme& theme) override;
    void Draw(lg::Painter& painter, const lg::Theme& theme) override;
    void OnMouseDown(lg::Point local, uint32_t buttons) override;
    void OnMouseMove(lg::Point local, uint32_t buttons) override;
    void OnMouseUp(lg::Point local, uint32_t buttons) override;
    void OnMouseLeave() override;
    bool OnKey(uint32_t vk) override;
    bool TickMotion(float dt) override;
    bool Focusable() const noexcept override { return Count() > 1; }
    bool PrefersDragOverPan() const noexcept override { return true; }
    lg::CursorShape CursorAt(lg::Point local) const override;
    lg::AutomationControlType AutomationType() const noexcept override { return lg::AutomationControlType::List; }
    std::wstring AutomationName() const override;
    int AutomationItemCount() const noexcept override { return Count(); }
    std::wstring AutomationItemName(int i) const override;
    int AutomationSelectedIndex() const noexcept override { return index_; }
    bool AutomationSelectIndex(int i) override;

private:
    struct Slide {
        IconImage image;
        std::wstring title, caption;
        TextRun title_run, caption_run;
    };
    enum class Part : uint8_t { None, Prev, Next, Dot, Body };
    lg::Rect Frame() const;                       // 绝对
    lg::Rect ArrowRect(int dir) const;            // 绝对
    lg::Rect PagerRect() const;                   // 绝对
    lg::Point DotCenter(int i) const;             // 绝对
    Part PartAt(lg::Point local, int* dot = nullptr) const;
    void Go(int index, bool notify);
    void Paint(lg::Painter& painter, const lg::Theme& theme, bool prepare);
    void PaintSlide(lg::Painter& painter, int i, const lg::Rect& slot);
    void PaintLens(lg::Painter& painter, const lg::Rect& r, float magnify, float a);

    std::vector<Slide> slides_;
    int index_ = 0;
    float height_ = 280.0f, radius_ = 24.0f;
    std::function<void(int)> change_;
    kit::Spring pos_{}, head_{}, tail_{}, arrows_{};
    bool dragging_ = false, moved_ = false;
    float drag_x0_ = 0.0f, drag_pos0_ = 0.0f, drag_v_ = 0.0f, last_x_ = 0.0f;
    double last_t_ = 0.0;
    int drag_index_ = 0;   // 起拖时的页：甩动最多翻一页
    Part down_ = Part::None, hot_ = Part::None;
    int down_dot_ = -1;
};

}  // namespace lg
