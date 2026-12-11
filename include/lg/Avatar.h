// lg/Avatar.h —— 玻璃头像（网站没有，按“玻璃珠”的语法设计）：
//   Avatar：一枚彩色圆盘（颜色按名字散列到 8 个柔和色之一，也可 Color() 指定），上面盖一颗清透玻璃珠 ——
//     首字母（名字前两个词的首字母，大写，semibold，直径 × 0.38）在珠子下被轻轻放大弯折，边缘有玻璃的高光。
//     没有名字时显示 Users 图标。指针在上时珠子鼓起 6%，按下再鼓（Button 同款弹簧与光）。
//     Status()：右下角一颗小玻璃珠状态点（在线绿 / 忙碌红 / 离开黄），外面一圈页面底色把它和头像分开。
//     尺寸：Small 28 / Medium 36 / Large 48 / XLarge 64。
//   AvatarGroup：一排互相叠住的玻璃珠（叠 30%），相邻两颗按 COHESION 融在一起，像一串挤在一起的水珠；
//     指针进入整组时它们像水珠一样被拨开（间距弹簧到 +6），分开的瞬间颈部被拉细再断开；指针所在那颗鼓起并浮到最上。
//     超过 Max() 的部分折成最后一颗 “+N” 中性玻璃珠。
// Events: 无（纯展示；AvatarGroup 可 OnClick(int) 拿到被点的那颗）
#pragma once
#include "Draw.h"
#include "Glass.h"
#include "Icons.h"
#include <functional>
#include <string>
#include <vector>

namespace lg {

enum class AvatarStatus : uint8_t { None, Online, Busy, Away };

class Avatar : public GlassOf<Avatar> {
public:
    Avatar() = default;
    explicit Avatar(std::wstring_view name);
    Avatar& Name(std::wstring_view name);
    Avatar& Color(lg::Color color);
    Avatar& Status(AvatarStatus status);
    Avatar& SizeClass(GlassSize size);

    // 供 AvatarGroup 共用：名字 → 首字母 / 颜色；直径。
    static std::wstring InitialsOf(std::wstring_view name);
    static lg::Color ColorOf(std::wstring_view name, bool dark) noexcept;
    static float Diameter(GlassSize size) noexcept;

protected:
    lg::Size Measure(lg::Size available, const lg::Theme& theme) override;
    void Prepare(lg::Painter& painter, const lg::Theme& theme) override;
    void Draw(lg::Painter& painter, const lg::Theme& theme) override;
    void OnMouseDown(lg::Point local, uint32_t buttons) override;
    void OnMouseUp(lg::Point local, uint32_t buttons) override;
    void OnMouseEnter() override;
    void OnMouseLeave() override;
    bool TickMotion(float dt) override;
    lg::AutomationControlType AutomationType() const noexcept override {
        return lg::AutomationControlType::Image;
    }
    std::wstring AutomationName() const override { return name_; }

private:
    lg::Rect Disc() const;

    std::wstring name_, initials_;
    bool has_color_ = false;
    lg::Color color_{};
    AvatarStatus status_ = AvatarStatus::None;
    GlassSize size_ = GlassSize::Medium;
    TextRun run_;
    kit::Spring swell_{};
};

class AvatarGroup : public GlassOf<AvatarGroup> {
public:
    AvatarGroup() = default;
    AvatarGroup& Add(std::wstring_view name, AvatarStatus status = AvatarStatus::None);
    AvatarGroup& Max(int n);             // 最多显示几颗（含 +N）；0 = 全部
    AvatarGroup& SizeClass(GlassSize size);
    AvatarGroup& OnClick(std::function<void(int)> fn) {
        click_ = std::move(fn);
        return *this;
    }

protected:
    lg::Size Measure(lg::Size available, const lg::Theme& theme) override;
    void Prepare(lg::Painter& painter, const lg::Theme& theme) override;
    void Draw(lg::Painter& painter, const lg::Theme& theme) override;
    void OnMouseMove(lg::Point local, uint32_t buttons) override;
    void OnMouseDown(lg::Point local, uint32_t buttons) override;
    void OnMouseUp(lg::Point local, uint32_t buttons) override;
    void OnMouseEnter() override;
    void OnMouseLeave() override;
    bool TickMotion(float dt) override;
    lg::CursorShape CursorAt(lg::Point local) const override;
    lg::AutomationControlType AutomationType() const noexcept override {
        return lg::AutomationControlType::Group;
    }

private:
    struct Bead {
        std::wstring name, initials;
        AvatarStatus status = AvatarStatus::None;
        bool more = false;               // “+N”
        int index = -1;                  // 原始序号
        TextRun run;
        kit::Spring swell{};
    };
    void Rebuild();
    int Shown() const noexcept { return static_cast<int>(beads_.size()); }
    float CenterX(int k) const noexcept; // 本地
    int BeadAt(lg::Point local) const;
    void PaintText(lg::Painter& painter, const lg::Theme& theme, bool prepare);

    struct Person {
        std::wstring name;
        AvatarStatus status;
    };
    std::vector<Person> people_;
    std::vector<Bead> beads_;
    int max_ = 0;
    GlassSize size_ = GlassSize::Medium;
    kit::Spring spread_{};               // 0 = 叠住，1 = 拨开
    int hot_ = -1, down_ = -1;
    std::function<void(int)> click_;
};

}  // namespace lg
