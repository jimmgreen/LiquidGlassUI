// lg/DocTabs.h —— 文档标签条（可关闭、可新建），放在 WindowFrame::Content() 或任何一行里。
//   选中     一滴清透玻璃（高 30）托着选中标签；换选时它流过去，途中鼓起（高 +22%）、跟着标签滑动
//   悬停     淡色胶囊（黑 4.5% / 白 6%）；选中或悬停的标签露出 ×；未保存的标签平时显示一个圆点
//   关闭     × 下长出一颗小玻璃珠；关掉的标签留下一滴玻璃，收缩成水滴后被吸走——关的是选中标签时，
//            那滴先和离开的选中玻璃融在一起（smooth-min），拉出液颈再断开；其余标签弹簧补位
//   新建     末尾一颗玻璃珠「+」，悬停鼓起
// 标签宽 = 内容宽夹在 [96, 220]；放不下时等分收窄（最窄 72），标题被裁掉。
// Events: OnSelect(int) / OnClose(int)（返回 false 取消）/ OnAdd()
// Keys: ← → Home End 切换；Delete 或 Ctrl+W 关闭选中；Ctrl+T 新建
#pragma once
#include "Draw.h"
#include "Glass.h"
#include "Icons.h"
#include "IconImage.h"
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace lg {

class DocTabs : public GlassOf<DocTabs>, public CaptionDragSource {
public:
    DocTabs() = default;

    // 标签与「+」以外的空白：交给窗口拖动（WindowFrame 查询）。
    bool DragsWindowAt(lg::Point window_dip) const override;

    // 追加一个标签，返回它的序号；select = true 时同时选中。
    int Add(std::wstring_view title, lg::Icon icon = lg::Icon::None, bool select = false);
    // 彩色文件图标（如 PDF 文档图标）：16 DIP。
    int Add(std::wstring_view title, lg::IconImage image, bool select = false);
    DocTabs& Title(int index, std::wstring_view title);
    DocTabs& Modified(int index, bool modified);   // 未保存：平时显示圆点，悬停时变回 ×
    DocTabs& Select(int index);
    // 关闭（会先问 OnClose）；动画由控件自己完成。
    void Close(int index);
    int Selected() const noexcept { return selected_; }
    int Count() const noexcept { return static_cast<int>(tabs_.size()); }
    std::wstring_view TitleOf(int index) const;
    DocTabs& ShowAdd(bool on);

    DocTabs& OnSelect(std::function<void(int)> fn) { on_select_ = std::move(fn); return *this; }
    DocTabs& OnClose(std::function<bool(int)> fn) { on_close_ = std::move(fn); return *this; }
    DocTabs& OnAdd(std::function<void()> fn) { on_add_ = std::move(fn); return *this; }

protected:
    lg::Size Measure(lg::Size available, const lg::Theme& theme) override;
    void Arrange(const lg::Rect& absolute) override;
    void Prepare(lg::Painter& painter, const lg::Theme& theme) override;
    void Draw(lg::Painter& painter, const lg::Theme& theme) override;
    void OnMouseDown(lg::Point local, uint32_t buttons) override;
    void OnMouseUp(lg::Point local, uint32_t buttons) override;
    void OnMouseLeave() override;
    bool OnKey(uint32_t vk) override;
    bool TickMotion(float dt) override;
    float PressTarget() const override { return 0.0f; }
    bool Focusable() const noexcept override { return true; }
    lg::CursorShape CursorAt(lg::Point) const override { return lg::CursorShape::Arrow; }
    lg::AutomationControlType AutomationType() const noexcept override { return lg::AutomationControlType::Tab; }
    uint32_t AutomationPatterns() const noexcept override { return lg::kPatternSelection; }
    int AutomationSelectedIndex() const noexcept override { return selected_; }
    int AutomationItemCount() const noexcept override { return Count(); }
    bool AutomationSelectIndex(int index) override;
    std::wstring AutomationItemName(int index) const override;

public:
    void Repaint() { Invalidate(); }

private:
    struct Tab {
        std::wstring title;
        lg::Icon icon = lg::Icon::None;
        lg::IconImage image;
        bool modified = false;
        TextRun run;
        float natural = 0.0f;
        float tx = 0.0f, tw = 0.0f;               // 目标位置 / 宽（相对控件）
        kit::Spring x{}, w{}, op{}, hv{}, cx{}, xb{};   // 位置、宽、出现、悬停、× 可见、× 珠
        bool fresh = true;
    };
    struct Drop {
        lg::Rect from;        // 起始形状（绝对）
        kit::Spring s{1.0f, 0.0f};
        bool alive = false;
    };
    enum class Part { None, Tab, Close, Add };
    struct HitResult {
        Part part = Part::None;
        int index = -1;
    };

    void Layout();
    HitResult Hit(lg::Point local) const;
    lg::Rect TabRect(int i) const;          // 当前（动画中）绝对矩形
    lg::Rect CloseRect(int i) const;        // × 的圆（绝对）
    lg::Rect AddRect() const;               // + 珠静止矩形（绝对）
    lg::Rect LensRect() const;
    float AddSlot() const noexcept;
    void Choose(int index);

    std::vector<Tab> tabs_;
    int selected_ = -1;
    bool show_add_ = true;
    HitResult down_{};
    kit::Spring lx_{}, lw_{}, add_grow_{}, add_x_{};
    float add_tx_ = 0.0f;   // + 珠目标 x（相对控件）
    bool add_fresh_ = true;
    bool lens_fresh_ = true;
    Drop drop_;
    std::function<void(int)> on_select_;
    std::function<bool(int)> on_close_;
    std::function<void()> on_add_;
};

}  // namespace lg
