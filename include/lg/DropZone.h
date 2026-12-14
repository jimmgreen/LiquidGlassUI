// lg/DropZone.h —— 液态玻璃拖放区：把文件拖进来，或点一下从系统对话框选。
//   静止   一块浅凹的玻璃盆（上沿暗、下沿亮），虚线描边；中间一颗清透玻璃珠托着上传图标，下面标题 + 说明
//   拖进   强调色液体从盆底涌上来（波浪液面，面上一道沿波走的光），虚线收成实线强调色描边，
//          玻璃珠浮起、略鼓，标题换成 “Release to add”
//   不收   拖来的文件都不在 Accept 里：液体与描边换成危险色，珠子里是警示图标，标题说明只收哪些类型；
//          松手时整块左右一抖，触发 OnReject
//   放下   液体一下涌满再退下去，珠子凝成强调色并换成对勾，标题显示文件名 / “3 files added”，约 1.6 s 后复原；
//          涌上来时液面下叠着四层错相的波（Sweep 的四色：pale 在最上、light、强调色、deep 压底），
//          像一道彩色的浪从盆底翻上来再落回去（约 0.8 s，只在收下文件时；减少动态时不放）
// Events: OnDrop(paths)、OnReject(paths)
// Keys: Tab 聚焦，Enter / Space 打开文件对话框（Browse 关掉时不收）；无障碍为 Button（Invoke = 选文件）
// 尺寸：宽 = Width 或可用宽（无界时 480），高默认 200（至少 120）；静止零开销。
#pragma once
#include "Draw.h"
#include "Glass.h"
#include <functional>
#include <string>
#include <vector>

namespace lg {

class DropZone : public GlassOf<DropZone> {
public:
    DropZone();
    DropZone& Title(std::wstring_view text);          // 默认 “Drop files here”
    DropZone& Hint(std::wstring_view text);           // 默认 “or click to browse”（有 Accept 时自动带上类型）
    DropZone& Accept(std::wstring_view extensions);   // “pdf, png, jpg”；空 = 什么都收
    DropZone& Multiple(bool on);                      // false：只收第一个合格文件（默认 true）
    DropZone& CompleteWave(bool on) {                 // 收下文件时放一遍四色浪（默认开）
        wave_ = on;
        return *this;
    }
    bool Waving() const noexcept { return crest_ >= 0.0f; }
    DropZone& Browse(bool on);                        // 点击 / Enter 打开文件对话框（默认 true）
    DropZone& Width(float width);
    DropZone& Height(float height);
    DropZone& AccentColor(lg::Color color);
    DropZone& OnDrop(std::function<void(const std::vector<std::wstring>&)> fn) { drop_ = std::move(fn); return *this; }
    DropZone& OnReject(std::function<void(const std::vector<std::wstring>&)> fn) { reject_ = std::move(fn); return *this; }

    bool Accepts(std::wstring_view path) const;       // 按 Accept 判断一个路径
    bool DragOver() const noexcept { return over_; }
    bool DragRejected() const noexcept { return over_ && refuse_; }
    // 直接交给拖放区（测试、或应用从别处拿到路径时）：与松手同一条路径。
    void Deliver(std::vector<std::wstring> paths);

protected:
    lg::Size Measure(lg::Size available, const lg::Theme& theme) override;
    void Prepare(lg::Painter& painter, const lg::Theme& theme) override;
    void Draw(lg::Painter& painter, const lg::Theme& theme) override;
    bool TickMotion(float dt) override;
    void OnMouseDown(lg::Point local, uint32_t buttons) override;
    void OnMouseUp(lg::Point local, uint32_t buttons) override;
    bool OnKey(uint32_t vk) override;
    bool Focusable() const noexcept override { return browse_; }
    lg::CursorShape CursorAt(lg::Point) const override { return browse_ ? lg::CursorShape::Hand : lg::CursorShape::Arrow; }
    bool AcceptsFileDrop() const noexcept override { return true; }
    std::vector<std::wstring> FilterFileDrop(std::vector<std::wstring> paths) const override;
    void OnFileDrag(bool over) override;
    void OnFileDrop(std::vector<std::wstring> paths) override;
    lg::AutomationControlType AutomationType() const noexcept override { return lg::AutomationControlType::Button; }
    uint32_t AutomationPatterns() const noexcept override { return browse_ ? lg::kPatternInvoke : 0u; }
    bool AutomationInvoke() override;
    std::wstring AutomationName() const override;

private:
    std::vector<std::wstring> Matching(const std::vector<std::wstring>& paths) const;
    std::wstring AcceptText() const;                  // “PDF, PNG”
    void PaintText(lg::Painter& painter, const lg::Theme& theme, bool prepare);
    lg::Rect BeadRect() const noexcept;
    void Pick();

    std::wstring title_, hint_, result_;
    std::vector<std::wstring> exts_;                  // 小写、不带点
    bool multiple_ = true, browse_ = true;
    bool over_ = false;
    mutable bool refuse_ = false;                     // 最近一次 FilterFileDrop：拖来的都不合格
    float width_ = 0.0f, height_ = 200.0f;
    lg::Color accent_{0.0f, 0.0f, 0.0f, 0.0f};
    kit::Spring level_{}, lift_{}, rim_{}, tone_{}, done_{}, shake_{};
    float phase_ = 0.0f;          // 液面波相位
    float hold_ = 0.0f;           // 放下后的成功态还剩多久
    float bad_ = 0.0f;            // 拒收态还剩多久
    float surge_ = 0.0f;          // 放下后液体涌满的时长
    bool wave_ = true;
    float crest_ = -1.0f;         // 收下文件时的四色浪 0..1（< 0 = 没在放）
    int skipped_ = 0;             // 上次放下时被类型过滤掉的个数
    TextRun title_run_, hint_run_;
    std::function<void(const std::vector<std::wstring>&)> drop_, reject_;
};

}  // namespace lg
