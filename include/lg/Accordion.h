// lg/Accordion.h —— 玻璃手风琴（glass-accordion.tsx）。两种：
//   Pills（默认）：一列玻璃药丸，按一下长成卡片（宽高一起，0.45 s cubic-bezier(.645,.045,.355,1)），
//     别的药丸让位；标签 150 ms 缩到 90% 消失，卡片缩回 200 ms 后再 300 ms 回来；内容 150 ms 后
//     400 ms 上移 16px 淡入、离开 150 ms。左侧上 / 下按钮在卡片间跳（不先关），右上角 × 或 Esc 交还药丸。
//   Tiles：一块贴在一起的玻璃方块（问答），打开的一块离开邻居 10px、四角变圆、高度弹簧
//     （刚度 300 阻尼 20，冲过 11% 后 650 ms 停稳；Bounce(false) = 临界阻尼 35），答案从 2px 模糊里清晰。
// 玻璃同 Dialog 的面（pane_glass）。控件占一块固定的舞台（网站 demo：h-[34rem] / h-[30rem]），内部自己排版。
#pragma once
#include "Button.h"
#include "Draw.h"
#include "GlassPaint.h"
#include "Kit.h"
#include "Control.h"
#include <functional>
#include <string>
#include <vector>

namespace lg {

enum class AccordionVariant : uint8_t { Pills, Tiles };

class Accordion : public lg::PanelOf<Accordion> {
public:
    Accordion();
    ~Accordion() override;

    Accordion& Variant(AccordionVariant variant);
    // Pills：title = 药丸标签，卡片里是“**title.** text”。Tiles：title = 问题，text = 答案。
    Accordion& Item(std::wstring_view title, std::wstring_view text, bool open = false);
    // 舞台高度（默认 Pills 544 = 34rem，Tiles 480 = 30rem）与最大宽度（Pills 576 = max-w-xl，Tiles 448 = max-w-md）。
    Accordion& StageHeight(float h);
    Accordion& MaxWidth(float w);
    // Tiles：高度是否冲过头再停（默认 true）。
    Accordion& Bounce(bool on);
    // tempo="quick"：药丸 300 / 250 ms、内容 100 ms 后 200 ms；方块刚度 545 阻尼 35（无回弹 47）。
    Accordion& Quick(bool on);
    // 可同时开多个（默认一次一个）；Collapsible(false) 时总有一个开着。
    Accordion& Multiple(bool on);
    Accordion& Collapsible(bool on);
    // 透镜下方的东西（舞台网格等），同 Popup::Under。
    Accordion& Under(UnderFn fn);
    Accordion& OnValueChange(std::function<void(int open_index)> fn);

    void Open(int index);
    void Close();          // 全部关上
    int Value() const;     // 第一个开着的，没有 = -1

protected:
    lg::Size Measure(lg::Size available, const lg::Theme& theme) override;
    void Arrange(const lg::Rect& absolute) override;
    void Prepare(lg::Painter& painter, const lg::Theme& theme) override;
    void Draw(lg::Painter& painter, const lg::Theme& theme) override;
    void PushChildDrawAt(size_t index, lg::Painter& painter) const override;
    void PopChildDrawAt(size_t index, lg::Painter& painter) const override;
    bool OnAnimate(float dt) override;
    void OnMouseDown(lg::Point local, uint32_t buttons) override;
    void OnMouseMove(lg::Point local, uint32_t buttons) override;
    void OnMouseUp(lg::Point local, uint32_t buttons) override;
    void OnMouseLeave() override;
    bool OnKey(uint32_t vk) override;
    bool Focusable() const noexcept override { return true; }
    lg::CursorShape CursorAt(lg::Point local) const override;

public:
    // CSS transition：from → to，延迟后按时长走，缓动 = cubic-bezier。中途反向从当前值起。
    struct Fade {
        float from = 1.0f, to = 1.0f, t = 0.0f, delay = 0.0f, dur = 0.0f;
        float x1 = 0.0f, y1 = 0.0f, x2 = 0.58f, y2 = 1.0f;
        float Value() const noexcept;
        void Go(float target, float delay_s, float dur_s) noexcept;
        void Snap(float v) noexcept;
        bool Step(float dt) noexcept;
    };
    // 药丸的一边（bindPills 的 Tween + head / walk）。
    struct Side {
        float from = 0.0f, to = 0.0f, x = 0.0f, t = 0.0f, d = 0.0f, k = 1.0f;
    };
    // 质量 1 的弹簧（bindTiles 的 step，0.25 ms 切片）。
    struct Spr {
        float x = 0.0f, v = 0.0f, to = 0.0f;
    };

private:
    struct Line {
        std::wstring bold, rest;   // 同一行：粗体部分在前
        TextRun bold_run, rest_run;
    };
    struct Entry {
        std::wstring title, text;
        bool open = false;
        // Pills
        Side w, h;
        bool moving = false;
        bool aimed = false;           // 上次瞄准时是开着的
        Fade label, content;
        TextRun label_run;
        float label_w = 0.0f, card_w = 0.0f, card_h = 0.0f;
        // Tiles
        Spr height, mt, mb, top, bottom;
        bool settled = false;
        Fade chevron, answer;
        float trigger_h = 0.0f, answer_h = 0.0f;
        std::vector<Line> head_lines;
        // 共用
        std::vector<Line> lines;
        // 打开时的柔光（engine.light(host)：GLOW 的 select 值，从中心起）
        kit::Spring glow{}, spread{};
        float glow_hold = 0.0f, glow_level = 0.0f, glow_h = 0.0f;
        float laid_w = -1.0f;
    };

    void Layout(Entry& e);
    void SetOpen(int index, bool open);
    void Aim(bool still);
    lg::Rect PillRect(size_t i) const;            // 当前（动画中）药丸
    lg::Rect TileRect(size_t i) const;
    float TilesHeight() const;
    float PillsHeight() const;
    lg::Rect Stage() const;
    int HitItem(lg::Point abs) const;
    int Next(int offset) const;
    void Step(int offset);
    void PaintPills(lg::Painter& painter, const lg::Theme& theme, bool prepare);
    void PaintTiles(lg::Painter& painter, const lg::Theme& theme, bool prepare);
    void PaintGlassRect(lg::Painter& painter, const lg::Rect& r, float top_r, float bottom_r, bool dark,
                        lg::Color surface, const Entry& e);
    static void LightUp(Entry& e, float height);
    void SyncControls();
    void Changed();

    AccordionVariant variant_ = AccordionVariant::Pills;
    std::vector<Entry> items_;
    float stage_h_ = 0.0f, max_w_ = 0.0f;
    bool bounce_ = true, quick_ = false, multiple_ = false, collapsible_ = true;
    UnderFn under_;
    std::vector<GlassOverlay> under_buf_;
    std::function<void(int)> on_change_;
    Button* prev_ = nullptr;
    Button* next_ = nullptr;
    Button* close_ = nullptr;
    Fade ctl_op_, ctl_scale_;
    int hot_ = -1, down_ = -1, focus_ = 0;
    bool started_ = false;
};

}  // namespace lg
