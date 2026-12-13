// lg/Popup.h —— 液态玻璃弹出面（网站 GlassPopup，glass-popup.tsx）：Select、DropdownMenu、Popover 共用。
// 弹出面和打开它的控件是同一块液态玻璃，两种开法（数值照抄 engine.ts，不要随手调）：
//   Stretch（GOOEY）：列表从整个按钮里鼓出来，中间连着一道颈，颈变细、断开，两半各自回弹；
//     选项依次到达；关上把开法倒着放。（Select、DropdownMenu 默认）
//   Morph（MORPH）：按钮被按下的力量甩开、弹回，随后自己展开成弹出面——一路保持圆润，略冲过头再落定；
//     按钮的文字先离开，内容随玻璃一起放大并聚焦；关上是一段更平静的动作：内容先走，
//     玻璃滑回按钮、落地减速，按钮的文字一个字一个字回来。（Popover、DropdownMenu.Over）
// 收着时触发器就是按钮：悬停 1.04 + 错相膨胀，按住 1.08 并被指针拖着走，在按钮上松开才打开。
// 弹出面画在 GlassHost 的顶层（TopLayer），盖在页面上任何东西之上；打开时外面按一下就关。
// Keys: Enter / Space / ↑ / ↓ 打开；打开后 ↑ ↓ Home End 移动高亮，Enter / Space 选中，Esc / Tab 关闭
#pragma once
#include "Draw.h"
#include "Glass.h"
#include "GlassHost.h"
#include <functional>
#include <string>
#include <vector>

namespace lg {

// Grow（MENU）：控件的玻璃就是菜单——轮廓朝菜单所在的一边先流过去，另一边跟着，文字淡出，
//   玻璃盖过的地方内容显出来；关上沿同一条路回去，半路掉头从原处接着走。（Menu）
enum class PopupOpening : uint8_t { Stretch, Morph, Grow };
// 弹出面在控件的哪里（Morph）：Center = 围着控件、控件在正中（OVER_CENTER）；
// Edge = 从控件自己的边起、朝外长（OVER_EDGE，下方放不下翻到上方）。
enum class PopupOver : uint8_t { Center, Edge };

enum class PopupItemKind : uint8_t {
    Option,      // 选项（Select）：选中加粗
    Action,      // 动作（DropdownMenu Item）：图标 + 文字，可 destructive
    Separator,   // 细线
    Title,       // 标题（Popover Title：16/600）
    Text,        // 说明（Popover Description：14px、0.7，自动换行）
    Close,       // 关闭按钮（Popover Close：h-10 圆角，quiet / solid）
    Check,       // 勾选项（Menu CheckboxItem：右侧勾，选中不关菜单）
    Radio,       // 单选项（Menu RadioItem：同 group 互斥，右侧圆点，选中不关菜单）
    Label,       // 组标题（Menu Label：12px 500，0.55）
    Sub,         // 子菜单行（Menu Sub：右侧 ›，指向 / → / Enter 打开 sub 里的项）
};

// 面板在触发器的哪一边（放不下且对面放得下时翻过去）与沿那条边的对齐。
enum class PopupSide : uint8_t { Bottom, Top, Left, Right };
enum class PopupAlign : int8_t { Auto = -1, Start, Center, End };

struct PopupItem {
    PopupItemKind kind = PopupItemKind::Action;
    std::wstring value;
    std::wstring label;
    Icon icon = Icon::None;
    bool disabled = false;      // 变淡（0.4），指针与键盘都跳过
    bool keep_open = false;     // closeOnSelect={false}：选中后菜单不关
    bool destructive = false;   // Action：红色（red-600 / 暗 red-400）
    bool solid = false;         // Close：主操作（实心）
    bool checked = false;       // Check / Radio
    int group = 0;              // Radio：互斥组
    std::wstring shortcut;      // Action：右侧快捷键（13px，0.5）
    std::function<void()> on_select;
    std::function<void(bool)> on_check;   // Check / Radio：新的选中状态
    std::vector<PopupItem> sub;           // Sub：子菜单的项（Action / Check / Radio / Label / Separator）
};

class Popup : public GlassOf<Popup>, private TopLayer {
public:
    ~Popup() override;
    bool IsOpen() const noexcept { return open_; }
    // 透镜下方的页面内容（例如网格线）：每帧按玻璃所在区域取，合成进折射源。
    Popup& Under(UnderFn fn) {
        under_ = std::move(fn);
        return *this;
    }
    // 网站 tempo="quick"：同一动作放快（Stretch 开 2.12 / 关 1.12 倍；Morph 开 3.4 / 关 2.08 倍）。
    Popup& Quick(bool quick) {
        quick_ = quick;
        return *this;
    }
    void Close() { SetOpen(false, false); }

protected:
    Popup() = default;

    // 外观与布局（派生类在构造时设好）。
    struct Look {
        PopupOpening opening = PopupOpening::Stretch;
        float way = 1.0f;            // Morph：1 = 从上方落下（按钮被甩向下）；-1 = 从下方升起
        PopupOver over = PopupOver::Center;
        bool align_start = false;    // Stretch / Grow：面板左边对齐触发器（align="start"），否则居中
        bool match_width = false;    // 面板宽同触发器（Select）
        float panel_width = 0.0f;    // 固定面板宽（Popover w-72）；0 = 按内容，至少 min_width
        float min_width = 176.0f;    // min-w-44
        float radius = 24.0f;        // rounded-3xl
        float pad = 6.0f;            // p-1.5
        bool list = true;            // true：行列表（h-10）；false：自由内容（Popover，gap-3）
        float max_list = 0.0f;       // 列表最高（Select max-h-72 = 288）；0 = 不限
        float row_height = 40.0f;
        bool panel_only = false;     // ComboBox 的触发器由可编辑的 Input 绘制、命中。
        float side_offset = 12.0f;   // Stretch：面板与触发器的间距
        PopupSide side = PopupSide::Bottom;   // Stretch / Grow
        PopupAlign align = PopupAlign::Auto;  // Auto：按 align_start
        // 触发器
        float width = 0.0f;          // 固定宽（Select w-64）；0 = 按内容
        float height = 48.0f;
        float pad_l = 20.0f, pad_r = 20.0f, gap = 8.0f;
        float font = 15.0f;
        uint16_t weight = 500;
        bool spread = false;         // 文字靠左、chevron 靠右（Select）；否则内容成一行
        bool chevron = false;
        Icon lead = Icon::None;      // 文字前的图标
        bool icon_only = false;      // 方形图标按钮（h × h）
        // 列表高亮：true = black/8（暗 white/12，Select）；false = current/10（DropdownMenu）
        bool soft_highlight = true;
    };
    Look look_;
    std::vector<PopupItem> items_;
    std::wstring label_text_;   // 触发器上方的标签（Select）
    std::wstring trigger_text_;

    // 选中一项（指针或键盘）。默认：运行 on_select 并关闭。
    virtual void Picked(int index, bool by_key);
    virtual void FocusPanelOwner() { Focus(); }
    // 尚未选值或正在输入时，长列表可跳过整表查找。
    virtual bool MayHaveSelection() const { return true; }
    // 选项是否为当前值（Option 加粗）。
    virtual bool Selected(int index) const {
        (void)index;
        return false;
    }
    virtual std::wstring TriggerText() const { return trigger_text_; }
    void ItemsChanged();

    lg::Size Measure(lg::Size available, const lg::Theme& theme) override;
    void Prepare(lg::Painter& painter, const lg::Theme& theme) override;
    void Draw(lg::Painter& painter, const lg::Theme& theme) override;
    void OnMouseDown(lg::Point local, uint32_t buttons) override;
    void OnMouseUp(lg::Point local, uint32_t buttons) override;
    void OnMouseMove(lg::Point local, uint32_t buttons) override;
    bool TickMotion(float dt) override;
    bool OnKey(uint32_t vk) override;
    bool HandlesEscape() const noexcept override { return IsOpen(); }
    bool OnChar(wchar_t ch) override;
    bool Focusable() const noexcept override { return true; }
    lg::CursorShape CursorAt(lg::Point) const override { return lg::CursorShape::Hand; }
    // 派生类（ContextMenu）用：面板是否在顶层（打开或开关动画中）、不经按下直接打开。
    bool InTop() const noexcept { return attached_; }
    void OpenNow(bool by_key) { SetOpen(true, by_key); }
    int Highlighted() const noexcept { return highlight_; }

private:
    // ---- TopLayer ----
    void PrepareTop(lg::Painter& painter, const lg::Theme& theme) override;
    void DrawTop(lg::Painter& painter, const lg::Theme& theme) override;
    bool CapturesTop(lg::Point p) const override;
    void TopMouseDown(lg::Point p, uint32_t buttons) override;
    void TopMouseMove(lg::Point p, uint32_t buttons) override;
    void TopMouseUp(lg::Point p, uint32_t buttons) override;
    void TopMouseLeave() override;
    bool TopWheel(lg::Point p, float delta) override;
    lg::CursorShape TopCursor(lg::Point p) const override;
    void TopDetached() override { host_ = nullptr; }

    // 面板内容的一格（相对面板内容区左上角，DIP）。
    struct Slot {
        int item = -1;
        lg::Rect r{};
        std::vector<std::wstring> lines;   // Text：换好的行
    };
    // 一帧的几何（glass-popup.tsx measure()），Prepare / Draw / 步进共用。
    struct Frame {
        lg::Rect a{};           // 触发器（静止，绝对 DIP）
        lg::Rect c{};           // 面板（最终位置）
        bool has_panel = false;
        float dir = 1.0f;          // 1 = 面板在下方
        float sc = 1.0f;           // 触发器整体缩放（悬停 / 按下）
        float cx = 0, cy = 0, hx = 0, hy = 0;               // 触发器玻璃
        float bx = 0, by = 0, bhx = 0, bhy = 0, br = 0;     // 面板玻璃（blob）
        float k = 0.0f, neck_x = 0.0f, neck_w = 0.0f;
        float t = 0.0f, out = 0.0f, card = 0.0f;
        bool joined = false, parted = true, blob = false;
        float sway_y = 0.0f, sway_sx = 1.0f, sway_sy = 1.0f;
        float pull_x = 0.0f, pull_y = 0.0f;
        // Morph：内容随玻璃放大（kx, ky）并移到 (rx, ry)
        float kx = 1.0f, ky = 1.0f, rx = 0.0f, ry = 0.0f;
        float label = 1.0f;        // 触发器文字的不透明度
        // 光（GLOW）
        float lit_x = 0, lit_y = 0, lit_r = 0, lit_amount = 0;
        bool lit_blob = false;
    };
    Frame Geometry() const;
    bool Morphs() const noexcept { return look_.opening == PopupOpening::Morph; }
    bool Grows() const noexcept { return look_.opening == PopupOpening::Grow; }
    bool Stretches() const noexcept { return look_.opening == PopupOpening::Stretch; }
    lg::Rect TriggerRect() const;
    lg::Rect PanelRect(const lg::Rect& a) const;
    lg::Rect SlotRect(const lg::Rect& c, int slot) const;
    int SlotAt(lg::Point p) const;   // 可按的格（Option / Action / Close）
    bool Pickable(int slot) const;
    bool Active() const noexcept { return attached_; }
    void Layout();
    float NaturalPanelWidth();

    void PaintTrigger(lg::Painter& painter, const lg::Theme& theme, const Frame& f, bool prepare);
    void PaintPanel(lg::Painter& painter, const lg::Theme& theme, const Frame& f, bool prepare);
    void PaintGlasses(lg::Painter& painter, const lg::Theme& theme, const Frame& f);

    // ---- 子菜单：子卡从它那一行里流出来（行的形状 → 卡片，远边领先），与菜单卡片按 COHESION 融合，
    //      离开后颈部拉细断开；收回沿原路流回那一行。 ----
    struct SubGeo {
        bool on = false;
        lg::Rect row{}, card{}, glass{};
        float radius = 0.0f, k = 0.0f, p = 0.0f, content = 0.0f;
    };
    SubGeo SubGeometry(const Frame& f) const;
    void LayoutSub();
    void OpenSub(int slot, bool by_key);
    void CloseSub();
    int SubRowAt(lg::Point p) const;
    bool SubPickable(int row) const;
    int SubFirst(int from, int step) const;
    void PickSub(int row, bool by_key);
    void PaintSubGlass(lg::Painter& painter, const lg::Theme& theme, const Frame& f, const SubGeo& g);
    void PaintSub(lg::Painter& painter, const lg::Theme& theme, const SubGeo& g, bool prepare);
    bool StepSub(float dt, bool still);
    int sub_want_ = -1, sub_shown_ = -1;   // 想打开的 / 正画着的子菜单行（slot）
    bool sub_focus_ = false;              // 键盘在子菜单里
    int sub_hi_ = -1, sub_press_ = -1;
    kit::Spring sub_s_{};
    float sub_w_ = 0.0f, sub_h_ = 0.0f;
    int sub_laid_ = -1;
    std::vector<lg::Rect> sub_rows_;
    std::vector<TextRun> sub_runs_, sub_side_;
    std::vector<GlassOverlay> sub_under_buf_;
    // typeahead：按字母跳到以它开头的项（连打 1 s 内累积成前缀）
    std::wstring typed_;
    uint64_t typed_at_ = 0;

    void SetOpen(bool open, bool by_key);
    void Choose(int slot, bool by_key);
    void Light(lg::Point p, float gain, bool in_list, bool wide, bool center = false);
    kit::GlowSet GlowTune(float* cover_until = nullptr) const;
    bool Advance(float dt, bool still);
    bool AdvanceMorph(float dt, float goal);
    bool AdvanceGrow(float dt, float goal);
    bool StepItems(float goal, float dt, bool still, float fixed = -1.0f);
    bool StepSwell(float dt, bool still);
    void Attach();
    void Detach();
    void Repaint();
    int FirstPickable(int from, int step) const;
    int FirstVisible() const;
    int VisibleCount() const;
    void RevealHighlight();
    lg::Rect Thumb(const lg::Rect& c) const;
    void DragThumb(const lg::Rect& c, float y);
    float ItemIn(int slot) const;

    UnderFn under_;
    bool quick_ = false;

    TextRun label_, value_run_;
    std::vector<TextRun> char_runs_;   // 文字逐字回来时，每个字一段
    std::vector<float> char_x_;
    std::wstring char_text_;
    std::vector<Slot> slots_;
    std::vector<TextRun> slot_runs_;   // 等高长列表只保存视口内的文字，混排内容按 run_base_ 索引
    std::vector<int> run_base_;
    std::vector<TextRun> side_runs_;   // 每格右侧的快捷键
    bool laid_ = false;
    float panel_w_ = 0.0f, panel_h_ = 0.0f;
    float scroll_ = 0.0f, scroll_max_ = 0.0f, list_limit_ = 0.0f;
    float drag_offset_ = -1.0f;
    float content_width_ = -1.0f;
    uint32_t layout_font_generation_ = 0;
    std::vector<GlassOverlay> under_buf_;

    GlassHost* host_ = nullptr;
    bool attached_ = false;
    bool open_ = false, was_open_ = false, by_key_ = false;
    int highlight_ = -1, press_slot_ = -1;
    int selected_hint_ = -1;   // 上次打开时的选中项，选项变更时失效
    bool press_trigger_ = false;

    // 弹簧（glass-popup.tsx createMorph）
    kit::Spring open_s_{}, bridge_{}, recoil_{};
    kit::Spring cross_{}, calm_{}, drop_{};   // Morph
    float waited_ = 0.0f;
    bool rebounding_ = false, landed_ = true;
    kit::Spring sw_press_{}, sw_x_{}, sw_y_{}, sw_scale_{1.0f, 0.0f};
    kit::Spring glow_{}, glow_spread_{};
    kit::PullState pull_{};
    lg::Point down_at_{};
    bool pushed_ = false, snapped_ = false, was_joined_ = false, joined_ = false;
    bool was_shut_ = true;
    float settle_ = 0.0f;
    float letters_ = -1.0f;   // Morph：文字逐字回来的秒数（< 0 = 不在回来）
    lg::Point glow_at_{};
    float glow_level_ = 0.0f, glow_hold_ = 0.0f;
    bool glow_wide_ = false, glow_list_ = false;
    float reveal_ = 0.0f, out_ = 0.0f;
    struct Rec {
        float t, open, bridge, rc, reveal;
        bool snapped;
    };
    std::vector<Rec> rec_;
    float rec_t_ = 0.0f;
    float rewind_ = -1.0f;
};

} // namespace lg
