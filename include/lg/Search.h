// lg/Search.h —— 玻璃搜索框（网站 GlassSearch，glass-search.tsx + glass-layer.tsx 的 BUD）：一次在几个“层”里找
// （应用、文件、人……），并长成它的结果，自始至终是一整块液态玻璃。
//   空着、被等着   [ Search          ] (A) (F) (P)   层从末端一颗颗芽出来，成为液滴
//   打字           [ no|tes — Apps              ]    液滴融回去；最佳结果补全文字
//   结果           [ notes                      ]    输入框向下长成列表，回答了的层排成一行小胶囊
//                  | Apps  Files  People        |
//                  | Notes                      |
// 打字在每一层里找并排序（标签开头 5 > 词开头 4 > 包含 3 > 关键词 2；不分大小写和重音）；带 search 的层异步回答，
//   回来时结果并进列表。按液滴或小胶囊只在那一层里找（显示在框里，空框里退格放开）。Tab 或 → 接受补全，
//   ↑↓ 移动高亮，Enter 运行高亮的结果，Esc 清空。动作完成后框清空。
// 空框在焦点或指针下等 LayersAfter 秒（默认 2）后，最多 4 层芽出来（留给打字的本体至少 120）：本体先缩回，
//   0.117 s 后第一颗在它的位置鼓起、掐断，其余从第一颗的远侧以一小串出来、边走边长大到位（BUD）；
//   图标随液滴走，液滴到 70%→99% 时从 7px 模糊、0.4 倍里清晰起来。回去是一个快动作（budIn）。
// 高度弹簧：打开 mass 7 / k 586 / c 132，关上 mass 4 / k 307 / c 132（Quick：545/47、841/58，质量 1）；
//   关上时结果留在玻璃里被边缘切掉，不淡出。占位符放不下时以 44 px/s 循环流过（两份相隔 40）。
// 玻璃与 Input 相同（Search 的输入框玻璃）；高 48，圆角 24，文字 16 px medium。
// Events: OnAction(item, layer)、OnQueryChange、OnLayerChange
#pragma once
#include "Draw.h"
#include "GlassHost.h"
#include "GlassPaint.h"
#include "TextBox.h"
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace lg {

struct SearchItem {
    std::wstring value;
    std::wstring label;
    std::wstring description;              // 标签下方更淡的一行
    lg::Icon icon = lg::Icon::None;        // None = 所在层的图标
    std::vector<std::wstring> keywords;    // 打字也匹配这些词
    bool disabled = false;
};

struct SearchLayer {
    std::wstring value;
    std::wstring label;
    lg::Icon icon = lg::Icon::None;
    std::vector<SearchItem> items;         // 事先知道的结果（打字排序）
    // 要等一会儿的结果：以输入调用，reply 可在之后（UI 线程上）调用；输入变了旧的回答被丢弃。
    // 回来的结果不再过滤，只排序。
    std::function<void(const std::wstring& query, std::function<void(std::vector<SearchItem>)> reply)> search;
};

class Search : public lg::TextBox, private TopLayer {
public:
    Search();
    explicit Search(std::wstring_view placeholder);
    ~Search() override;

    Search& Layers(std::vector<SearchLayer> layers);
    Search& Layer(SearchLayer layer);
    Search& Placeholder(std::wstring_view text);
    Search& Label(std::wstring_view text) {
        AccessibleName(text);
        return *this;
    }
    // 宽度（DIP，默认 320 = w-80）；它决定能芽出几颗液滴。
    Search& Width(float w);
    Search& LayersAfter(float seconds) {
        layers_after_ = seconds;
        return *this;
    }
    Search& Empty(std::wstring_view text);
    Search& Limit(int n) {
        limit_ = n < 1 ? 1 : n;
        Refresh();
        return *this;
    }
    // 只在这一层里找（value；空 = 每一层）。
    Search& ChooseLayer(std::wstring_view value);
    const std::wstring& ChosenLayer() const noexcept { return chosen_; }
    // 网站 tempo="quick"：250 ms 长成结果，200 ms 关上。
    Search& Quick(bool quick) {
        quick_ = quick;
        return *this;
    }
    Search& Under(UnderFn fn) {
        under_ = std::move(fn);
        return *this;
    }
    Search& OnAction(std::function<void(const SearchItem&, const SearchLayer&)> fn) {
        action_ = std::move(fn);
        return *this;
    }
    Search& OnQueryChange(std::function<void(const std::wstring&)> fn) {
        query_changed_ = std::move(fn);
        return *this;
    }
    Search& OnLayerChange(std::function<void(const std::wstring&)> fn) {
        layer_changed_ = std::move(fn);
        return *this;
    }
    bool IsOpen() const noexcept { return open_; }

protected:
    lg::Size Measure(lg::Size available, const lg::Theme& theme) override;
    void Prepare(lg::Painter& painter, const lg::Theme& theme) override;
    void Draw(lg::Painter& painter, const lg::Theme& theme) override;
    bool OnAnimate(float dt) override;
    bool OnKey(uint32_t vk) override;
    void OnFocusChanged(bool focused) override;
    void OnMouseDown(lg::Point local, uint32_t buttons) override;
    void OnMouseMove(lg::Point local, uint32_t buttons) override;
    void OnMouseUp(lg::Point local, uint32_t buttons) override;
    void OnMouseEnter() override;
    void OnMouseLeave() override;
    lg::CursorShape CursorAt(lg::Point local) const override;
    float PadLeft() const override;
    float PadRight() const override;
    bool PaintChrome() const noexcept override { return false; }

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
    void TopDetached() override { host_ = nullptr; attached_ = false; }

    struct Row {
        int layer = -1;
        SearchItem item;
        int score = 0;
    };
    struct RowView {
        TextRun label, desc, layer;
        float y = 0.0f, h = 44.0f;
    };
    struct ChipView {
        int layer = -1;
        TextRun text;
        float x = 0.0f, w = 0.0f;
    };
    // 一帧的几何（局部坐标，相对 absolute_ 左上角）
    struct Frame {
        float w = 0.0f, h = 48.0f;        // 宽、当前高（含结果）
        float body_w = 0.0f;              // 本体宽（液滴芽出时缩回）
        int n = 0;                        // 液滴数
        float dx[4]{}, dr[4]{}, dk[4]{}, dout[4]{}, dsize[4]{};   // 液滴中心 x、半径、融合半径、出来的程度、大小
        float body_k = 0.0f;
    };

    void Typed();
    void Refresh();          // 重新算结果（输入 / 层 / 远端回答变了）
    void Ask();              // 向带 search 的层发问
    void Pick(int layer);    // -1 = 每一层
    void Run(int row);
    void SetQuery(std::wstring_view text);
    void Restyle();
    void Prime();
    void Attach();
    void Detach();
    void Repaint();
    int DropCount() const noexcept;
    bool Active() const noexcept { return !Text().empty() || chosen_index_ >= 0; }
    Frame Geometry() const;
    float BodyHeight() const noexcept;
    std::wstring Completion() const;
    float Room() const noexcept;
    int DropAt(lg::Point local) const noexcept;
    bool InChosenChip(lg::Point local) const noexcept;
    // any = true：不管框此刻是否开着（按下之后焦点被页面拿走、框开始收起时，松手仍算数）。
    int RowAt(lg::Point window, bool any = false) const noexcept;
    int ChipAt(lg::Point window, bool any = false) const noexcept;
    void Paint(lg::Painter& painter, const lg::Theme& theme, bool prepare);
    void PaintGlassBody(lg::Painter& painter, const lg::Theme& theme, const Frame& f, bool dark);

    std::vector<SearchLayer> layers_;
    std::wstring chosen_;
    int chosen_index_ = -1;
    std::wstring placeholder_text_, empty_text_ = L"No results";
    float width_ = 320.0f;
    float layers_after_ = 2.0f;
    int limit_ = 50;
    bool quick_ = false;
    UnderFn under_;
    std::vector<GlassOverlay> under_buf_;
    std::function<void(const SearchItem&, const SearchLayer&)> action_;
    std::function<void(const std::wstring&)> query_changed_, layer_changed_;

    // 结果
    std::vector<Row> rows_, shown_rows_;
    std::vector<int> chips_, shown_chips_;
    bool shown_root_ = true;
    std::map<std::wstring, std::vector<SearchItem>> remote_;
    int waiting_ = 0;
    int ask_id_ = 0;
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
    bool open_ = false, leaving_ = false;
    int highlight_ = 0;
    int pressed_row_ = -1, pressed_chip_ = -1, pressed_drop_ = -1;
    bool pressed_chosen_ = false;

    // 视图
    std::vector<RowView> row_views_;
    std::vector<ChipView> chip_views_;
    TextRun placeholder_run_, empty_run_, chosen_run_, completion_run_, tail_run_, query_run_, probe_;
    float flow_t_ = 0.0f;

    // 动画
    kit::Spring tall_{48.0f, 0.0f};
    kit::Spring drop_{};
    kit::Spring buds_[4]{};
    float bud_clock_ = 0.0f;
    float closing_ = 1.0f;
    float rest_ = 0.0f;
    bool rested_ = false, apart_ = false, was_apart_ = false;
    float melting_ = 0.0f;
    float pad_from_ = 14.0f, pad_to_ = 14.0f, pad_t_ = 1.0f, pad_time_ = 0.5f;
    kit::Spring light_{};
    lg::Point light_at_{};
    bool holding_ = false;
    float aim_mix_ = 0.0f;
    lg::Point pointer_{};
    bool hover_ = false, focus_ = false;

    GlassHost* host_ = nullptr;
    bool attached_ = false;
    int dark_ = -1;
    float laid_pad_top_ = -1.0f;
};

}  // namespace lg
