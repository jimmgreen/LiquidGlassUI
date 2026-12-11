// lg/Breadcrumb.h —— 玻璃面包屑（网站没有，按 Tabs 透镜的语法设计）：
//   Home › Projects › Liquid Glass › Settings，项之间一个细 ›（neutral-400）。最后一项是当前页：前景色 medium、不可点；
//   前面的是链接（14px，neutral-500，悬停变前景色）。没有指针时它只是一行字 —— 静止时没有玻璃。
//   指针落到一个链接上，一枚清透玻璃胶囊从指针处长出来罩住它（先是一颗水珠，再横向展开到字宽 + 20）；
//   在链接之间移动时胶囊滑过去（中心、宽度各一根弹簧），路上按速度拉长成液滴，经过的字被弯折放大；
//   指针离开时它在原地缩成水珠散掉。按住：胶囊膨胀 1.18 倍并从按点亮起。
//   项多于 MaxItems 时中间折成 “…”（同样是链接），按一下展开全部。
// Events: 每项自己的回调（Item 的 fn）
// Keys: ← → 在链接之间移动（胶囊跟着焦点走），Enter / Space 打开，Home / End 第一个 / 最后一个链接
#pragma once
#include "Draw.h"
#include "Glass.h"
#include "Icons.h"
#include <functional>
#include <string>
#include <vector>

namespace lg {

class Breadcrumb : public GlassOf<Breadcrumb> {
public:
    Breadcrumb() = default;
    Breadcrumb& Item(std::wstring_view label, std::function<void()> fn = {});
    Breadcrumb& Icon(lg::Icon icon);     // 第一项前面的图标（如 Home01）
    Breadcrumb& MaxItems(int n);         // 0 = 不折叠（默认）；≥ 3 时折成 首项 … 末尾 n-2 项
    Breadcrumb& Expand(bool expanded);   // 展开折叠的中间项
    size_t ItemCount() const noexcept { return items_.size(); }

protected:
    lg::Size Measure(lg::Size available, const lg::Theme& theme) override;
    void Prepare(lg::Painter& painter, const lg::Theme& theme) override;
    void Draw(lg::Painter& painter, const lg::Theme& theme) override;
    void OnMouseDown(lg::Point local, uint32_t buttons) override;
    void OnMouseUp(lg::Point local, uint32_t buttons) override;
    void OnMouseMove(lg::Point local, uint32_t buttons) override;
    void OnMouseLeave() override;
    void OnFocusChanged(bool focused) override;
    bool OnKey(uint32_t vk) override;
    bool TickMotion(float dt) override;
    bool Focusable() const noexcept override { return items_.size() > 1; }
    lg::CursorShape CursorAt(lg::Point local) const override;
    lg::AutomationControlType AutomationType() const noexcept override {
        return lg::AutomationControlType::List;
    }

private:
    struct Entry {
        std::wstring label;
        std::function<void()> fn;
    };
    struct Piece {
        int item = 0;   // ≥ 0 项下标；-1 = 折叠的 “…”
        TextRun run;
        lg::Rect text{};   // 字（相对控件）
        lg::Rect pill{};   // 胶囊（相对控件）
        bool link = false;
    };
    void Rebuild();
    int PieceAt(lg::Point local) const;
    void Target(int piece, bool from_pointer);
    void Activate(int piece);
    lg::Color InkOf(const Piece& p, const lg::Theme& theme) const;
    void PaintText(lg::Painter& painter, const lg::Theme& theme, bool prepare);

    std::vector<Entry> items_;
    std::vector<Piece> pieces_;
    lg::Icon icon_ = lg::Icon::None;
    int max_items_ = 0;
    bool expanded_ = false;
    int hot_ = -1, down_ = -1, focus_ = -1;   // 下标都是 pieces_ 的
    // 胶囊：中心 x、宽（相对控件），出现程度 0..1
    kit::Spring lx_{}, lw_{}, grow_{};
    bool laid_ = false;
};

}  // namespace lg
