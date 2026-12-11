// lg/StatusBar.h —— 玻璃状态栏：一条浮在页面上的磨砂玻璃胶囊（Dialog / Toast 的面玻璃），左右两组状态项。
//   分隔     相邻项之间一道短的刻痕（Divider 的暗线 + 高光线）
//   可点项   指针下一颗清透玻璃珠在可点项之间滑动并鼓起（欠阻尼），按下从按点进光（GLOW）
//   进度     Progress(0..1)：胶囊底边一条强调色液线，长度走弹簧，头上一颗发光的小珠；< 0 淡出
//   消息     Message(文字, 秒)：左组下沉淡出，消息从下面浮上来，到时再换回
// 静止零开销：只在悬停、按下、进度变化、消息进出时请求动画时钟。
// Events: 每个可点项自己的回调
// Keys: 无（可点项同时出现在 UIA 名称里）
#pragma once
#include "Glass.h"
#include "Icons.h"
#include "Draw.h"
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace lg {

class StatusBar : public GlassOf<StatusBar> {
public:
    enum class Side { Left, Right };

    StatusBar() = default;

    // 追加一项，返回序号。fn 非空即为可点项。
    int Add(std::wstring_view text, Side side = Side::Left, lg::Icon icon = lg::Icon::None, std::function<void()> fn = {});
    StatusBar& Text(int index, std::wstring_view text);
    StatusBar& Icon(int index, lg::Icon icon);
    // 进度 0..1；< 0 隐藏（默认）。
    StatusBar& Progress(float value);
    StatusBar& ProgressColor(lg::Color color);
    // 临时消息：seconds 秒后换回左组。
    StatusBar& Message(std::wstring_view text, float seconds = 2.5f, lg::Icon icon = lg::Icon::None);

protected:
    lg::Size Measure(lg::Size available, const lg::Theme& theme) override;
    void Prepare(lg::Painter& painter, const lg::Theme& theme) override;
    void Draw(lg::Painter& painter, const lg::Theme& theme) override;
    void OnMouseDown(lg::Point local, uint32_t buttons) override;
    void OnMouseUp(lg::Point local, uint32_t buttons) override;
    void OnMouseLeave() override;
    lg::CursorShape CursorAt(lg::Point local) const override;
    bool TickMotion(float dt) override;
    lg::AutomationControlType AutomationType() const noexcept override { return lg::AutomationControlType::StatusBar; }
    std::wstring AutomationName() const override;

private:
    struct Item {
        std::wstring text;
        lg::Icon icon = lg::Icon::None;
        Side side = Side::Left;
        std::function<void()> fn;
        TextRun run;
        bool laid = false;
        lg::Rect box{};       // 内容区（绝对 DIP）
    };
    void Lay();
    int HitItem(lg::Point local) const;
    lg::Rect Capsule() const;
    void Paint(lg::Painter& painter, const lg::Theme& theme, bool prepare);

    std::vector<Item> items_;
    int hot_ = -1, down_ = -1;
    kit::Spring bx_{}, bw_{}, ba_{};     // 玻璃珠：中心 x、宽、显隐
    float progress_ = -1.0f;
    kit::Spring prog_{}, prog_a_{};
    lg::Color prog_color_{0.196f, 0.569f, 1.0f, 1.0f};   // #3291FF
    std::wstring msg_;
    lg::Icon msg_icon_ = lg::Icon::None;
    TextRun msg_run_;
    float msg_left_ = 0.0f;
    kit::Spring msg_t_{};                // 0 左组 → 1 消息
};

}  // namespace lg
