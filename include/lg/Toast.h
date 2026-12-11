// lg/Toast.h —— 玻璃通知（网站 GlassToast / GlassToaster，glass-toast.tsx）：
//   新通知从 80% 弹起（ω16 ζ0.6，与 Dialog 同一根弹簧）并淡入 0.2 s；旧的退到它后面：
//   堆叠时每张比前一张低 10px、小 5%（以底边为原点），和最新的一样高、不显示内容（0.3 s 后静下来）。
//   按一下这一堆（两张以上）展开成列表：标题行 44px（标题 + Show less / Clear 两个按钮）下面一张接一张、间隔 10；
//   位置 / 高度 / 缩放都走 0.45 s cubic-bezier(.22,1,.36,1)。离开：0.15 s 淡出并放大到 1.03。
//   每张：圆角 22、py12 pr12 pl16、gap 12；类型图标 20（成功 / 信息 / 警告 / 错误 / 加载转圈）；
//   标题 14px semibold、描述 14px 0.7；操作按钮 h32 px14 13px semibold、底 current/10；
//   悬停时左上角出现 22px 圆形关闭钮；投影 0 10 30 黑 10%；玻璃与 Dialog 的面板相同。
//   默认停 5 s 自己离开；指针在上面或列表展开时暂停计时；Loading 不计时，用 Update 原地变成结果（toast.promise）。
// 位置：Side(Top / Bottom) × Align(Start / Center / End)，离窗口边 16，宽 min(22.5rem, 窗口 − 2rem)。
// 滑动关闭（Base UI Toast 默认 swipeDirection = down / right）：按住正文拖，先动 1px 的方向定下轴；
//   允许的方向（右、下）跟手，反方向按 √距离 阻尼；松手时朝允许方向超过 40px、且没往回退超过 10px 就离开——
//   沿滑动方向飞出（左右 110% 宽、上下 100% 高，0.3 s cubic-bezier(.32,.72,0,1)）同时 0.15 s 淡出放大；
//   否则 0.45 s 回原位。拖过 6px 的松手不算“按一下展开”。
// 离开（含滑走）时文字与图标在 0.15 s 里糊掉（真高斯 blur，最多 4px）。
#pragma once
#include "Draw.h"
#include "Glass.h"
#include "GlassHost.h"
#include <functional>
#include <string>
#include <vector>

namespace lg {

enum class ToastType : uint8_t { Plain, Success, Info, Warning, Error, Loading };
enum class ToastSide : uint8_t { Top, Bottom };
enum class ToastAlign : uint8_t { Start, Center, End };

struct ToastSpec {
    ToastType type = ToastType::Plain;
    std::wstring title;
    std::wstring description;
    std::wstring action;                 // 操作按钮的字（空 = 没有）
    std::function<void()> on_action;     // 按下后通知离开
    float duration = 5.0f;               // 秒；<= 0 不自己离开（Loading 总是不计时）
};

// 放进页面任意位置（不占地方）；通知画在宿主顶层。
class Toaster : public GlassOf<Toaster>, public TopLayer {
public:
    Toaster();
    ~Toaster() override;

    Toaster& Side(ToastSide side);
    Toaster& Align(ToastAlign align);
    Toaster& Offset(float px);
    Toaster& MaxVisible(int n);
    // 展开列表时标题行开头的名字（空 = 只有两个按钮）。
    Toaster& Title(std::wstring_view text);
    Toaster& Labels(std::wstring_view less, std::wstring_view clear);
    // 新通知到来时页面先向它收拢、再荡开一圈波纹（glass-gather，默认开）；关掉则通知立刻出现。
    Toaster& Gather(bool enabled);

    int Show(ToastSpec spec);
    int Show(std::wstring_view title, std::wstring_view description = {}, std::wstring_view action = {},
             std::function<void()> on_action = {});
    int Success(std::wstring_view title, std::wstring_view description = {});
    int Info(std::wstring_view title, std::wstring_view description = {});
    int Warning(std::wstring_view title, std::wstring_view description = {});
    int Error(std::wstring_view title, std::wstring_view description = {});
    int Loading(std::wstring_view title, std::wstring_view description = {});
    // 原地换成新的内容（高度缓动过去），计时重新开始。
    void Update(int id, ToastSpec spec);
    void Dismiss(int id);
    void Clear();
    int Count() const noexcept;

protected:
    lg::Size Measure(lg::Size, const lg::Theme&) override { return {0.0f, 0.0f}; }
    void Draw(lg::Painter&, const lg::Theme&) override {}
    bool TickMotion(float dt) override;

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

public:
    struct Tween {
        float from = 0.0f, to = 0.0f, t = 1.0f, dur = 0.45f;
        float Value() const noexcept;
        void Go(float target, float duration) noexcept;
        void Snap(float v) noexcept {
            from = to = v;
            t = 1.0f;
        }
        bool Step(float dt) noexcept;
    };

private:
    enum class Part : uint8_t { None, Body, Action, Close, Less, ClearAll };
    struct Item {
        int id = 0;
        ToastSpec spec;
        float h = 0.0f, action_w = 0.0f;
        std::vector<std::wstring> title_lines, desc_lines;
        std::vector<TextRun> runs;
        bool placed = false;
        Tween y, height, scale, content, vis;
        kit::Spring arrive{0.8f, 0.0f};
        float arrive_t = 0.0f;
        float lead = 0.0f;            // > 0：还要等多久页面开始收拢（LEAD 48 ms）
        float wait = 0.0f;            // > 0：还要等多久才开始出现（LEAD + GATHER.in × ARRIVE.wait）
        bool leaving = false;
        float leave_t = 0.0f;
        float left = 5.0f;
        float spin = 0.0f;
        float corner = 0.0f;          // 关闭钮的不透明度
        float action_hover = 0.0f, action_press = 0.0f, close_press = 0.0f;
        Tween ox, oy;                 // 滑动的位移（跟手时 Snap，回去时缓动）
        int swipe = 0;                // 滑走的方向：0 无，1 右，2 下
        float swipe_x = 0.0f, swipe_y = 0.0f;   // 滑走时的起点
    };
    struct Placed {
        lg::Rect r{};      // 屏幕上的玻璃（已缩放）
        float op = 0.0f;      // 整体不透明度
        float content = 0.0f; // 内容不透明度
        float scale = 1.0f;
    };

    void Layout(Item& it, float w);
    void Retarget();
    Placed Place(const Item& it) const;
    lg::Rect Region() const;   // 区域（窗口 DIP）：x、宽、顶部 / 底部基线
    lg::Point GatherPoint(const Item& it) const;   // 它将要站的位置的中点
    lg::Rect HeadRect() const;
    lg::Rect ActionRect(const Item& it, const Placed& pl) const;
    lg::Rect CornerRect(const Placed& pl) const;
    lg::Rect LessRect() const;
    lg::Rect ClearRect() const;
    int Hit(lg::Point p, Part& part) const;
    bool Open() const noexcept;
    int Live() const noexcept;
    void Attach();
    void Repaint();
    void Paint(lg::Painter& painter, const lg::Theme& theme, bool prepare);
    void PaintIcon(lg::Painter& painter, const Item& it, lg::Rect r, lg::Color ink) const;

    std::vector<Item> items_;   // 最新的在前
    int next_id_ = 1;
    ToastSide side_ = ToastSide::Top;
    ToastAlign align_ = ToastAlign::End;
    float offset_ = 16.0f;
    int max_visible_ = 3;
    std::wstring title_;
    std::wstring less_ = L"Show less", clear_ = L"Clear";
    bool listed_ = false;
    Tween head_;   // 标题行的出现
    std::vector<TextRun> head_runs_;
    bool attached_ = false;
    GlassHost* host_ = nullptr;
    int hot_ = -1, down_ = -1;
    Part hot_part_ = Part::None, down_part_ = Part::None;
    bool hovering_ = false;
    float width_ = 360.0f;
    bool gather_ = true;
    // 滑动
    int drag_id_ = 0;              // 0 = 没在拖
    lg::Point drag_from_{};
    int drag_axis_ = 0;            // 0 未定，1 横，2 竖
    float drag_max_ = 0.0f, drag_moved_ = 0.0f;
};

}  // namespace lg
