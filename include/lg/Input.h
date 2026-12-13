// lg/Input.h —— 玻璃文本框（网站 GlassInput，glass-input.tsx + glass-layer.tsx 的 droplet）：
//   空着     [ Email                      ]        一整块
//   有字     [ hollis@exam|        ]  ( × )        清除钮从输入框的末端掐出来，成为一颗玻璃液滴
//   清空     [ Email                      ]        字没了，液滴再融回去
// 玻璃是 Search 的输入框玻璃（磨砂、外缘一道 13% 黑细线、Card 的投影、饱和度 2）；输入框是“表面”：
//   不随指针膨胀、按下不变形，只在按点亮一束白光（LIGHT）。液滴走 SPRINGS.dropletOut / dropletIn，
//   与本体之间隔 0.25h，融合桥随液滴离开打开、断开后合上；文字区在 0.3 s 内跟着让出 1.25h − pad/2。
//   叉从模糊里出来（等 0.15 s，0.3 s，scale .4→1，opacity →0.7，blur 6→0），收回 0.15 s。
// 校验失败（Check() 返回错误）时整个字段左右抖一下（Lué Studio：x 0,−2,2,−2,2,0，0.2 s，每段 easeIn），
//   错误提示是字段下方的一颗胶囊：弹簧（bounce 0.2，visualDuration 0.2）从下方 20px、0.9 倍、4px 模糊升起，
//   2 s 后向上 20px、放大到 1.4 倍、12px 模糊淡出（0.3 s easeOut）；每次失败都重新来一颗。
// 尺寸：Small h32 pad12 13px 图标14；Medium h40 pad16 14px 图标16；Large h48 pad18 16px 图标18；宽默认 288（w-72）。
// 文字 font-medium，占位符 400、50% 不透明；Start / End 是框内文字前后的 60% 图标或文字（如 https://、.com）。
// 变体：液滴不止能清空——
//   Password(true)  液滴里是一只眼睛：点一下显示 / 遮住明文（图标从模糊里翻过来），清空钮让位
//   Number(min, max, step, decimals)  液滴一直在，上半 ▲ 下半 ▼ 各加减一步（按下时箭头往外顶 1.5 DIP）；
//                   只收数字、小数点、负号；↑ ↓ 步进；Enter / 失焦时夹紧并按小数位格式化，非法输入抖一下回到上一个值
// Events: OnTextChanged（TextBox）、OnSubmit（Enter）、OnShownChange（错误胶囊出现 / 开始离开）、OnValue（Number）
// Keys: TextBox 的全部编辑键；Esc 不清空（与网站一致）；Number 另有 ↑ ↓
#pragma once
#include "Draw.h"
#include "GlassPaint.h"
#include "TextBox.h"
#include <functional>
#include <string>
#include <vector>

namespace lg {

enum class InputSize : uint8_t { Small, Medium, Large };

class Input : public lg::TextBox {
public:
    Input();
    explicit Input(std::wstring_view placeholder, InputSize size = InputSize::Medium);
    ~Input() override;

    Input& SizeClass(InputSize size);
    InputSize SizeClass() const noexcept { return size_; }
    Input& Placeholder(std::wstring_view text);
    // 字段上方的标签（网站 FieldLabel：text-sm 500，左缩进 16，离框 8）。
    // 有标签或校验器时控件上下各留 64 DIP（标签与错误胶囊画在里面），框在中间，与同一行的按钮居中对齐。
    Input& Label(std::wstring_view text);
    Input& Start(std::wstring_view text);
    Input& StartIcon(lg::Icon icon);
    Input& End(std::wstring_view text);
    Input& EndIcon(lg::Icon icon);
    Input& Clearable(bool value);
    Input& ClearLabel(std::wstring_view text) {
        clear_label_ = std::wstring(text);
        return *this;
    }
    Input& Shakes(bool value) {
        shakes_ = value;
        return *this;
    }
    // 宽度（DIP，默认 288）；配合 Grow() 时为最小宽度。
    Input& Width(float w);
    Input& Material(const lg::Material& m) {
        material_ = m;
        own_material_ = true;
        Invalidate();
        return *this;
    }
    // 透镜下方的页面内容（网格线等）。
    Input& Under(UnderFn fn) {
        under_ = std::move(fn);
        return *this;
    }
    // 校验：返回空串 = 通过，否则为错误提示。
    Input& Validator(std::function<std::wstring(const std::wstring&)> fn) {
        validator_ = std::move(fn);
        RelayoutParent();
        return *this;
    }
    // 跑一次校验：失败时抖动并升起错误胶囊，返回 false。
    bool Check();
    // 抖一下（网站 INPUT_SHAKE）。
    void Shake();
    // 升起一颗错误胶囊（hide_after 秒后离开，0 = 不自动离开）；空串 = 让当前胶囊离开。
    void Error(std::wstring_view message, float hide_after = 2.0f);
    bool ErrorShown() const noexcept;
    Input& OnShownChange(std::function<void(bool)> fn) {
        shown_changed_ = std::move(fn);
        return *this;
    }
    // 清空（网站 clear-press：触发 OnTextChanged，光标回到框里）。
    void Clear();

    // 密码：遮住文字，液滴变成显示 / 隐藏开关。
    Input& Password(bool on);
    bool Password() const noexcept { return action_ == Action::Reveal; }
    bool Revealed() const noexcept { return revealed_; }
    void Reveal(bool on);
    // 数字：液滴变成 ▲ / ▼ 步进器。
    Input& Number(double min, double max, double step = 1.0, int decimals = 0);
    // 关闭纠正时保留无效原文，提交失败不改 Value，也不触发 OnSubmit。
    Input& AutoCorrect(bool on) { auto_correct_ = on; return *this; }
    Input& CommitOnBlur(bool on) { commit_on_blur_ = on; return *this; }
    Input& ShowStepper(bool on);
    // 只读检查当前草稿，拒绝非十进制、越界及超出小数位数的输入。
    bool TryValue(double& value) const;
    bool Commit();
    double Value() const noexcept { return value_; }
    Input& Value(double v);
    void Step(int dir);
    Input& OnValue(std::function<void(double)> fn) {
        on_value_ = std::move(fn);
        return *this;
    }

protected:
    lg::Size Measure(lg::Size available, const lg::Theme& theme) override;
    void Prepare(lg::Painter& painter, const lg::Theme& theme) override;
    void Draw(lg::Painter& painter, const lg::Theme& theme) override;
    bool OnAnimate(float dt) override;
    void OnMouseDown(lg::Point local, uint32_t buttons) override;
    void OnMouseMove(lg::Point local, uint32_t buttons) override;
    void OnMouseUp(lg::Point local, uint32_t buttons) override;
    void OnMouseEnter() override;
    void OnMouseLeave() override;
    lg::CursorShape CursorAt(lg::Point local) const override;
    bool OnKey(uint32_t vk) override;
    bool OnChar(wchar_t ch) override;
    void OnFocusChanged(bool focused) override;
    float PadLeft() const override;
    float PadRight() const override;
    bool PaintChrome() const noexcept override { return false; }

private:
    struct Metrics {
        float h, pad, font, icon;
    };
    struct Pill {
        std::wstring text;
        TextRun run;
        float age = 0.0f;        // 进场时间（秒）
        float hold = 2.0f;       // 多久后离开（0 = 不离开）
        bool leaving = false;
        float out = 0.0f;        // 离场时间（秒）
        // 离场起点（进场到一半就离开时从当时的样子出发）
        float from_y = 0.0f, from_s = 1.0f, from_b = 0.0f, from_o = 1.0f;
    };
    struct PillLook {
        float y, scale, blur, opacity;
    };

    enum class Action : uint8_t { Clear, Reveal, Step };
    static Metrics MetricsOf(InputSize size) noexcept;
    bool HasDrop() const noexcept { return action_ == Action::Step ? show_stepper_ : action_ != Action::Clear || clearable_; }
    bool ParseNumber(double& value) const;
    void ShowValue();
    int HalfAt(lg::Point local) const noexcept;   // Number：+1 上半 / −1 下半
    float Band() const noexcept { return !label_text_.empty() || validator_ ? 64.0f : 0.0f; }
    void Restyle();
    void Prime();
    bool Out() const noexcept;
    lg::Rect Field() const noexcept;   // 当前（含抖动）的框，绝对 DIP
    float ShakeX() const noexcept;
    lg::Rect DropRect() const noexcept;
    bool InDrop(lg::Point local) const noexcept;
    PillLook LookOf(const Pill& p) const noexcept;
    void TellShown();
    void PaintGlass(lg::Painter& painter, const lg::Theme& theme, const lg::Rect& field, bool dark);
    void PaintExtras(lg::Painter& painter, const lg::Theme& theme, bool prepare);

    InputSize size_ = InputSize::Medium;
    float width_ = 288.0f;
    std::wstring placeholder_text_, label_text_, start_text_, end_text_, clear_label_ = L"Clear";
    lg::Icon start_icon_ = lg::Icon::None, end_icon_ = lg::Icon::None;
    TextRun placeholder_run_, label_run_, start_run_, end_run_, probe_;
    bool clearable_ = true, shakes_ = true;
    Action action_ = Action::Clear;
    bool revealed_ = false;
    float flip_ = 0.0f;          // 眼睛翻面（1 → 0，0.28 s）
    double min_ = 0.0, max_ = 100.0, step_ = 1.0, value_ = 0.0;
    int decimals_ = 0;
    bool auto_correct_ = true, commit_on_blur_ = true, show_stepper_ = true;
    int half_down_ = 0;          // Number：按住的半边
    float nudge_ = 0.0f;         // 按下的箭头外顶（1 → 0）
    std::function<void(double)> on_value_;
    lg::Material material_{};
    bool own_material_ = false;
    UnderFn under_;
    std::vector<GlassOverlay> under_buf_;
    std::function<std::wstring(const std::wstring&)> validator_;
    std::function<void(bool)> shown_changed_;

    // 液滴
    kit::Spring drop_{};
    float closing_ = 1.0f;
    bool out_ = false;
    // 文字区让位（0.3 s cubic-bezier(.2,.8,.2,1)）
    float room_from_ = 0.0f, room_to_ = 0.0f, room_t_ = 1.0f;
    // 叉：0..1（进：等 0.15 s 再 0.3 s；出：0.15 s）
    float cross_from_ = 0.0f, cross_to_ = 0.0f, cross_t_ = 1.0f, cross_wait_ = 0.0f;
    // 抖动
    float shake_t_ = -1.0f;
    // LIGHT 与指针光向
    kit::Spring light_{};
    lg::Point light_at_{};
    float aim_mix_ = 0.0f;
    bool hover_ = false, holding_ = false, drop_down_ = false;
    lg::Point pointer_{};
    // 错误胶囊
    std::vector<Pill> pills_;
    bool told_shown_ = false;
    float shown_tell_at_ = -1.0f;
    // 主题
    int dark_ = -1;
    float laid_pad_top_ = -1.0f;
};

}  // namespace lg
