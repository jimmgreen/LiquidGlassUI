// lg/ColorPicker.h —— 液态玻璃取色器（网站没有，按套件的语言设计）。
//   收着时是一颗着色玻璃珠（网站 tinted 按钮的玻璃，颜色就是当前值；悬停 1.04 + 错相膨胀，按住 1.08）。
//   按下后，面板从珠子里流出来：远边领先、近边跟着，两块玻璃按 COHESION 融成一滴，离开珠子时颈部拉细、断开；
//   面板是盖在页面上的面玻璃（Dialog / Toast 的 PANE：60% 白 / 黑，10.25px 磨砂，0.3px 细线）。
//   关上：内容先走，玻璃再沿原路流回珠子。
//   面板里：
//     · 饱和度 / 明度平面（r14）——上面的拨块是一颗清透透镜（放大镜）：静止时小，拖动时鼓起，
//       弯折并放大它下面的颜色，所以“正在选的颜色”就在透镜里；
//     · 色相条、透明度条（棋盘格底）——拨块同样是透镜，拖动时鼓起，按速度沿条拉长；
//     · Hex 输入（#RRGGBB / #RRGGBBAA，直接打字、Enter 提交、Esc 取消）与透明度百分比；
//     · 预设色点：按一下，各个拨块像液体一样滑到新位置（弹簧，不是跳过去）。
//   面板画在 GlassHost 的顶层；打开时外面按一下就关。
// Events: OnChange(lg::Color)（拖动 / 键盘 / 预设 / Hex 每次改变都发）
// Keys: 收着：Enter / Space / ↓ 打开。打开：Tab 在 平面 → 色相 → 透明度 → Hex 之间走；
//   ← → ↑ ↓ 调当前部分（平面：←→ 饱和度、↑↓ 明度；Shift ×10）；0-9 a-f 直接进 Hex；Enter 提交 / 关；Esc 关
#pragma once
#include "Draw.h"
#include "Glass.h"
#include "GlassHost.h"
#include <functional>
#include <string>
#include <vector>

namespace lg {

enum class ColorPickerSide : uint8_t { Bottom, Top };

class ColorPicker : public GlassOf<ColorPicker>, private TopLayer {
public:
    ColorPicker();
    explicit ColorPicker(lg::Color color);
    ~ColorPicker() override;

    lg::Color Value() const noexcept;
    // 设值（不发 OnChange）。打开时拨块滑过去，收着时直接到位。
    ColorPicker& Value(lg::Color color);
    // 透明度条与百分比（默认显示）。关掉后值的 a 固定为 1。
    ColorPicker& Alpha(bool show);
    // 预设色（默认 8 个系统色；空 = 不显示这一排）。
    ColorPicker& Presets(std::vector<lg::Color> colors);
    // 面板在珠子的哪一边（放不下且对面放得下时翻过去）。
    ColorPicker& Side(ColorPickerSide side);
    // 珠子直径（默认 36）。
    ColorPicker& Diameter(float d);
    ColorPicker& OnChange(std::function<void(lg::Color)> handler) {
        change_ = std::move(handler);
        return *this;
    }

    void Open();
    void Close();
    bool IsOpen() const noexcept { return open_; }
    // "#RRGGBB"（a < 1 时 "#RRGGBBAA"）。
    std::wstring Hex() const;

protected:
    lg::Size Measure(lg::Size available, const lg::Theme& theme) override;
    void Draw(lg::Painter& painter, const lg::Theme& theme) override;
    void OnMouseDown(lg::Point local, uint32_t buttons) override;
    void OnMouseUp(lg::Point local, uint32_t buttons) override;
    void OnMouseMove(lg::Point local, uint32_t buttons) override;
    bool OnKey(uint32_t vk) override;
    bool OnChar(wchar_t ch) override;
    bool TickMotion(float dt) override;
    bool Focusable() const noexcept override { return true; }
    lg::CursorShape CursorAt(lg::Point) const override { return lg::CursorShape::Hand; }
    lg::AutomationControlType AutomationType() const noexcept override {
        return lg::AutomationControlType::Button;
    }
    uint32_t AutomationPatterns() const noexcept override { return lg::rt::kPatternExpand; }
    int AutomationExpandState() const noexcept override { return IsOpen() ? 1 : 0; }
    bool AutomationExpand() override {
        if (!Enabled()) return false;
        Open();
        return IsOpen();
    }
    bool AutomationCollapse() override {
        if (!Enabled()) return false;
        Close();
        return !IsOpen();
    }
    std::wstring AutomationName() const override {
        return AccessibleName().empty() ? L"Color " + Hex() : AccessibleName() + L" " + Hex();
    }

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

    enum class Part : int8_t { None = -1, Plane, Hue, Alpha, Field, Preset };

    // 面板布局（相对面板左上角，DIP）。
    struct Layout {
        lg::Rect plane{}, hue{}, alpha{}, field{}, percent{};
        std::vector<lg::Rect> presets;
        float w = 0.0f, h = 0.0f;
    };
    // 一帧的几何。
    struct Frame {
        lg::Rect bead{};       // 珠子的玻璃（含悬停 / 按压缩放）
        lg::Rect rest{};       // 珠子静止位置
        lg::Rect panel{};      // 面板最终位置（绝对）
        lg::Rect blob{};       // 面板玻璃此刻的形状
        float blob_r = 0.0f;
        float dir = 1.0f;         // 1 = 面板在下方
        float k = 0.0f;           // 融合半径
        float neck_x = 0.0f, neck_w = 0.0f;
        float out = 0.0f;         // 面板伸出的程度（投影）
    };

    Layout MakeLayout() const;
    Frame Geometry() const;
    lg::Rect BeadRect() const;
    lg::Rect PanelRect(const lg::Rect& rest, float& dir) const;
    lg::Rect Abs(const lg::Rect& panel, const lg::Rect& local, float dy = 0.0f) const {
        return {panel.x + local.x, panel.y + local.y + dy, local.w, local.h};
    }
    Part PartAt(lg::Point p, int* preset = nullptr) const;
    void DragTo(lg::Point p);
    void Attach();
    void Detach();
    void Repaint();
    void SetHsva(float h, float s, float v, float a, bool glide, bool notify);
    void FromColor(lg::Color c, float& h, float& s, float& v, float& a) const;
    void Notify();
    void BeginEdit(std::wstring seed);
    void CommitEdit();
    bool ParseHex(const std::wstring& text, lg::Color& out) const;
    void PaintBead(lg::Painter& painter, const lg::Theme& theme, const Frame& f, bool fused);
    void PaintPanel(lg::Painter& painter, const lg::Theme& theme, const Frame& f, bool prepare);
    void PaintKnob(lg::Painter& painter, const lg::Theme& theme, Part part, const lg::Rect& track,
                   lg::Point center, float press, float stretch, float alpha);

    // 值（目标）与显示值（弹簧）
    float h_ = 0.58f, s_ = 0.75f, v_ = 1.0f, a_ = 1.0f;
    kit::Spring dh_{}, ds_{}, dv_{}, da_{};
    bool glide_ = false;   // true：预设 / 设值时用较慢的滑动弹簧

    bool show_alpha_ = true;
    std::vector<lg::Color> presets_;
    ColorPickerSide side_ = ColorPickerSide::Bottom;
    float diameter_ = 36.0f;
    std::function<void(lg::Color)> change_;

    GlassHost* host_ = nullptr;
    bool attached_ = false;
    bool open_ = false;
    kit::Spring lead_{}, follow_{};   // 面板远边 / 近边

    Part drag_ = Part::None;
    Part active_ = Part::Plane;       // 键盘作用的部分
    bool keyboard_ = false;           // 最近一次是键盘操作（显示焦点环）
    int hot_preset_ = -1;
    Part hot_ = Part::None;
    kit::Spring press_plane_{}, press_hue_{}, press_alpha_{};
    float stretch_hue_ = 0.0f, stretch_alpha_ = 0.0f;

    bool editing_ = false;
    bool replace_ = false;   // 刚进 Hex：下一个字替换全部（全选）
    std::wstring edit_;
    TextRun hex_run_, pct_run_;
    std::wstring hex_text_, pct_text_;
    lg::Color alpha_stops_[2]{};
};

}  // namespace lg
