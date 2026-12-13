// lg/AutoSuggestBox.h —— 液态玻璃自动补全输入框（Input 的玻璃 + 从框的下唇涌出的磨砂候选面板）：
//   打字时按“开头 > 词开头 > 包含”（不分大小写）筛出候选，磨砂面板从输入框下唇涌出——远边领先（回弹）、近边跟着，
//   高度随候选个数弹簧变化（ω16 ζ0.8）；每行里与输入相同的那段加粗，其余淡一点，右侧可带说明文字。
//   高亮是一块柔和的玻璃药丸：↑↓ / 指针移动时沿行“流”过去（ω20 ζ0.74），走得快时沿运动方向拉长、两端收细。
//   选中：文字补进框里、面板沿原路流回；没高亮时 Enter = 提交原文（OnQuery）。Esc 收起面板（再按一次不清空，同 Input）。
//   失焦收起；面板里按下时焦点留在框里。候选可来自 Items（静态列表）或 Source（每次输入回调，可异步后 Refresh）。
// Events: OnPick(suggestion)、OnQuery(text)，以及 Input 的 OnTextChanged / OnSubmit
// Keys: Input 的编辑键；面板开着时 ↑ ↓ 移动高亮、Enter 选中、Esc 收起；关着时 ↓ 打开
#pragma once
#include "Draw.h"
#include "GlassHost.h"
#include "Input.h"
#include <functional>
#include <string>
#include <vector>

namespace lg {

struct Suggestion {
    std::wstring text;
    std::wstring detail;               // 右侧淡色说明（可空）
    lg::Icon icon = lg::Icon::None;
};

class AutoSuggestBox : public lg::Input, private TopLayer {
public:
    AutoSuggestBox();
    explicit AutoSuggestBox(std::wstring_view placeholder, InputSize size = InputSize::Medium);
    ~AutoSuggestBox() override;

    AutoSuggestBox& Items(const std::vector<std::wstring>& items);
    AutoSuggestBox& Suggestions(std::vector<Suggestion> items);
    // 每次输入调用；返回的候选按原顺序显示（仍会标出匹配段）。异步来的结果可在拿到后调 Refresh()。
    AutoSuggestBox& Source(std::function<std::vector<Suggestion>(std::wstring_view query)> fn);
    AutoSuggestBox& MaxResults(int n);                 // 默认 6
    AutoSuggestBox& MinChars(int n);                   // 默认 1；0 = 获得焦点即显示全部
    AutoSuggestBox& EmptyText(std::wstring_view text); // 没有匹配时显示的一行（空 = 直接收起）
    AutoSuggestBox& OnPick(std::function<void(const Suggestion&)> fn) { pick_ = std::move(fn); return *this; }
    AutoSuggestBox& OnQuery(std::function<void(const std::wstring&)> fn) { query_ = std::move(fn); return *this; }

    void Refresh();
    void Close();
    bool IsOpen() const noexcept { return open_; }
    int ResultCount() const noexcept { return static_cast<int>(results_.size()); }
    int Highlighted() const noexcept { return highlight_; }
    const Suggestion& Result(int i) const { return results_[static_cast<size_t>(i)].s; }

protected:
    bool OnKey(uint32_t vk) override;
    void OnFocusChanged(bool focused) override;
    bool OnAnimate(float dt) override;

private:
    // ---- TopLayer ----
    void PrepareTop(lg::Painter& painter, const lg::Theme& theme) override;
    void DrawTop(lg::Painter& painter, const lg::Theme& theme) override;
    bool CapturesTop(lg::Point p) const override;
    void TopMouseDown(lg::Point p, uint32_t buttons) override;
    void TopMouseMove(lg::Point p, uint32_t buttons) override;
    void TopMouseUp(lg::Point p, uint32_t buttons) override;
    void TopMouseLeave() override;
    bool TopWheel(lg::Point, float) override { return open_; }
    lg::CursorShape TopCursor(lg::Point p) const override;
    void TopDetached() override {
        host_ = nullptr;
        attached_ = false;
    }

    struct Hit {
        Suggestion s;
        size_t at = 0, len = 0;   // 匹配段
        int rank = 0;
    };
    struct Frame {
        lg::Rect field{};     // 输入框（绝对）
        lg::Rect panel{};     // 面板最终位置
        lg::Rect blob{};      // 面板此刻的形状
        float blob_r = 0.0f;
        float out = 0.0f;
        float content = 0.0f;
    };

    void Init();
    void Update(bool force_open);
    void Open();
    void Pick(int index);
    void Attach();
    void Detach();
    void Repaint();
    float FieldHeight() const noexcept;
    float ContentHeight() const noexcept;
    Frame Geometry() const;
    int RowAt(lg::Point p) const;
    lg::Rect RowRect(const Frame& f, float index) const;
    void PaintPanel(lg::Painter& painter, const lg::Theme& theme, const Frame& f, bool prepare);

    std::vector<Suggestion> items_;
    std::function<std::vector<Suggestion>(std::wstring_view)> source_;
    std::function<void(const Suggestion&)> pick_;
    std::function<void(const std::wstring&)> query_;
    std::vector<Hit> results_;
    std::wstring empty_text_;
    int max_results_ = 6, min_chars_ = 1;
    int highlight_ = -1, pressed_ = -1;
    bool by_key_ = false;
    bool suppress_ = false;      // 选中时补文字：不再触发筛选
    bool blur_pending_ = false;  // 失焦：下一帧再收（面板里的按下会先把焦点要回来）

    GlassHost* host_ = nullptr;
    bool attached_ = false, open_ = false;
    kit::Spring lead_{}, follow_{}, ph_{}, hy_{}, ha_{};   // 面板远边 / 近边 / 高度；高亮位置 / 不透明度
};

}  // namespace lg
