// lg/Pagination.h —— 液态玻璃分页（网站没有，按 COHESION 融合 + 强调色实色玻璃的语法设计）：
//   ‹ 1 … 4 5 6 … 20 ›：每格 32（Small 28 / Large 40）、格距 4，数字 14px medium。当前页是一颗强调色（#3291FF）
//   实色玻璃珠（tinted：中部是颜色、边缘变薄透光，有边光），白字。
//   换页时它是液体：前头（弹簧 ω19 ζ0.62）先走，尾巴（ω8.5 ζ0.92）留在原格，两滴按 smooth-min 融合（融合半径 = 格 × 0.62）——
//   相邻页：被拉成一条液柱再收过去；远处的页：颈部越拉越细直到断开，尾巴缩成小水珠追过去，碰到前头又融回一颗，
//   前头落位时晃一下。字随前头 / 尾巴覆盖程度变白。中间窗口滚动（当前格不动只换数字）时，珠子原地鼓一下。
//   悬停格子：淡底圆（黑 5% / 白 8%）；在首页 / 末页时对应箭头变淡且不响应。
//   格子数在页数多时固定（首、尾、当前 ± Siblings、两个省略号），翻页时整排不跳动。
// Events: OnChange(int page)（页码从 1 起）
// Keys: ← → 上一页 / 下一页，Home / End 首页 / 末页
#pragma once
#include "Draw.h"
#include "Glass.h"
#include <functional>
#include <string>
#include <vector>

namespace lg {

class Pagination : public GlassOf<Pagination> {
public:
    explicit Pagination(int count = 1, int page = 1);
    Pagination& Count(int count);
    int Count() const noexcept { return count_; }
    Pagination& Page(int page);
    int Page() const noexcept { return page_; }
    Pagination& Siblings(int n);              // 当前页两边各留几页（默认 1）
    Pagination& SizeClass(GlassSize size);    // Small 28 / Medium 32 / Large 40
    Pagination& AccentColor(lg::Color color);
    Pagination& OnChange(std::function<void(int)> fn) {
        change_ = std::move(fn);
        return *this;
    }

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
    bool Focusable() const noexcept override { return count_ > 1; }
    lg::CursorShape CursorAt(lg::Point local) const override;
    lg::AutomationControlType AutomationType() const noexcept override {
        return lg::AutomationControlType::List;
    }
    std::wstring AutomationName() const override;

private:
    struct Slot {
        int page = 0;   // > 0 页码；0 = 省略号；-1 = 上一页；-2 = 下一页
        std::wstring label;
        TextRun run;
        lg::Rect r{};   // 相对控件
    };
    void Rebuild();
    float Cell() const noexcept;
    int SlotAt(lg::Point local) const;
    int SlotOfPage(int page) const;
    bool Usable(const Slot& s) const noexcept;
    void Go(int page, bool notify);
    void PaintText(lg::Painter& painter, const lg::Theme& theme, bool prepare);

    std::vector<Slot> slots_;
    int count_ = 1, page_ = 1, siblings_ = 1;
    GlassSize size_ = GlassSize::Medium;
    lg::Color accent_{0.0f, 0.0f, 0.0f, 0.0f};
    int hot_ = -1, down_ = -1;
    kit::Spring pill_{};    // 前头中心 x（相对控件）
    kit::Spring tail_{};    // 尾巴中心 x（慢弹簧；与前头融合）
    kit::Spring pulse_{};   // 原地换页时鼓一下（0 = 静止）
    bool placed_ = false;
    std::function<void(int)> change_;
};

}  // namespace lg
