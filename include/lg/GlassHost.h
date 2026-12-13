// lg/GlassHost.h —— 玻璃宿主：提供被折射的背景画面，子树中的玻璃控件都从这里采样。
// 背景源三选一：纯色、程序化着色器（MeshGradient 等）、图片（文件或内存数据，cover 铺满）。
// 宿主本身是纵向 StackPanel，可直接 Add 子控件；通常 Grow(1) 铺满窗口。
#pragma once
#include "Material.h"
#include "Control.h"
#include "Shader.h"
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace lg {

class IconImage;
namespace engine {
struct HostState;
}

enum class BackdropKind : uint8_t { Color, Shader, Image };

// 页面聚拢（glass-gather.ts 的 GatherOptions）：span = 场区的量度（页面在 0.45 × span 处收得最多，
// 1.15 × span 之外不动），haze = 点周围那圈模糊的宽度（CSS px；通知用 40）。
struct GatherOptions {
    float span = 420.0f;
    float haze = 16.0f;
};

// 整页换页（glass-sweep.ts 的 sweepPage + sweepFrom）：波从哪来。
// Top / Bottom / Left / Right 从屏幕那一边过来（页面收向那一边、与控件对齐的点）；
// Center 从控件下面开出一圈（页面收向控件中心）。
enum class SweepFrom : uint8_t { Top, Bottom, Left, Right, Center };

struct SweepOptions {
    lg::Rect control{};               // 按下的控件（窗口 DIP）：点由它与 from 定；不进旧页图
    SweepFrom from = SweepFrom::Top;
    std::vector<lg::Color> colors;    // 波的四色，从后到前：deep、vivid、light、pale；空 = 套件自己的
};
// 工作结束时调一次：true 换页（波出发），false 放开页面、不换。
using SweepDone = std::function<void(bool ok)>;

// 顶层（网站 UI SDK 的 top layer：Select / Dropdown 的弹出面）：宿主画完所有子控件后再画它，
// 所以弹出面盖在页面上任何东西之上；它说要截获的点，宿主把指针转交给它（坐标一律窗口 DIP）。
class TopLayer {
public:
    virtual ~TopLayer() = default;
    // Prepare 与 Draw 须一致（文字在 Prepare 里排版）。
    virtual void PrepareTop(lg::Painter& painter, const lg::Theme& theme) {
        (void)painter;
        (void)theme;
    }
    virtual void DrawTop(lg::Painter& painter, const lg::Theme& theme) = 0;
    virtual bool CapturesTop(lg::Point p) const {
        (void)p;
        return false;
    }
    virtual void TopMouseDown(lg::Point p, uint32_t buttons) {
        (void)p;
        (void)buttons;
    }
    virtual void TopMouseMove(lg::Point p, uint32_t buttons) {
        (void)p;
        (void)buttons;
    }
    virtual void TopMouseUp(lg::Point p, uint32_t buttons) {
        (void)p;
        (void)buttons;
    }
    virtual void TopMouseLeave() {}
    virtual bool TopWheel(lg::Point, float) { return false; }
    virtual lg::CursorShape TopCursor(lg::Point p) const {
        (void)p;
        return lg::CursorShape::Arrow;
    }
    // 宿主销毁：之后不要再 DetachTop。
    virtual void TopDetached() {}
};

class GlassHost : public lg::StackPanel {
public:
    GlassHost();
    ~GlassHost() override;
    GlassHost(GlassHost&& other) noexcept;
    GlassHost& operator=(GlassHost&& other) noexcept;

    // 纯色背景（网站页面底色 #dedfe2；玻璃弯折的是 overlays 与下方内容）。
    GlassHost& BackdropColor(lg::Color color);
    // 程序化背景。默认 MeshGradient + Aurora 调色板。
    GlassHost& BackdropShader(const lg::ShaderParams& params);
    // 图片背景（PNG/JPG 等 WIC 可解码格式），cover 铺满；加载失败回退纯色。
    GlassHost& BackdropImage(std::wstring_view path);
    // 图片背景（内存中的编码数据，如资源里的 JPG/PNG）；数据由宿主共享持有，设备丢失后据此重新解码。
    // 两种图片源都把长边缩到 4096 像素以内再上 GPU（大照片不占满显存）。
    GlassHost& BackdropImageData(std::shared_ptr<const std::vector<uint8_t>> encoded);
    // 已解码图片（IconImage::FromMemory）。共享像素，窗口各自上传，适用于长边不超过 4096 的内置图。
    GlassHost& BackdropBitmap(const IconImage& image);
    // 图片背景解码失败（文件不存在 / 格式不支持）：此时画面回退为 BackdropColor 的颜色。首帧前为 false。
    bool BackdropImageFailed() const noexcept;
    // 图片背景的明暗面纱：叠在图片上的半透明纯色（a = 0 关闭）。浅色界面配暗图时给一层白、深色配亮图时给一层墨，
    // 让直接落在背景上的文字（标题栏、侧轨标签）仍有对比；玻璃折射 / 磨砂采样的是叠过面纱的画面。
    GlassHost& BackdropVeil(lg::Color veil);
    // 程序化背景是否随时间流动（每帧整宿主重绘，默认关闭）。
    GlassHost& BackdropMotion(bool enabled);
    // 程序化背景跟随指针：指针在宿主内移动时，center 以弹簧追到指针（光跟着走），并按移动速度起一阵“风”
    // （推进 time，越快风越大，约 1 秒衰减）；指针停下、弹簧落定即停止重绘——静止零开销。
    // 覆盖 params.center；与 BackdropMotion 可同时开（持续流动 + 指针阵风）。
    GlassHost& BackdropPointer(bool enabled);
    // 子树默认材质（控件未单独设置时使用）。
    GlassHost& Material(const lg::Material& material);
    GlassHost& Material(MaterialKind kind) { return Material(lg::Material::Of(kind)); }

    // 页面明暗（文档站 light / dark）：子树玻璃据此选文字色与页面色。默认跟随 LUMEN 主题。
    GlassHost& Scheme(lg::Scheme scheme);
    lg::Scheme PageScheme() const noexcept { return scheme_; }

    const lg::Material& DefaultMaterial() const noexcept { return material_; }
    BackdropKind Kind() const noexcept { return kind_; }
    // 玻璃路径是否可用（首帧前或设备不支持时为 false）。
    bool GlassAvailable() const noexcept;

    // 库内部：PaintGlass 通过它取背景并绘制。
    engine::HostState* State() const noexcept { return state_.get(); }

    // 页面聚拢 / 波纹（gatherPage）：页面先收向 point（窗口 DIP）360 ms，松开后一道波纹向外跑 1.1 s。
    // 一次一个，新的从上一个的深度接着来。关闭动效或设备不支持时不启动，返回 false。
    // 聚拢场画在页面之上、所有顶层之下，每帧取页面此刻的样子（顶层不在图里）。
    bool CanGather() const noexcept;
    bool Gather(lg::Point point, const GatherOptions& options = {});
    void EndGather();
    bool Gathering() const noexcept;

    // 整页换页（sweepPage）：工作在跑时页面收向点（至少 1.5 s，深到 1.35），返回的 done(true) 之后
    // 一击收到 1.8，change 被调用（新页面须在它返回时就在），一道彩色的波从 from 越过整个屏幕：
    // 旧页沿波前被切开、新页在后面。一次一个；正在换、关闭动效或设备不支持时返回空 done，
    // 调用方自己在工作结束后调 change。
    bool CanSweep() const noexcept;
    SweepDone Sweep(const SweepOptions& options, std::function<void()> change);
    bool Sweeping() const noexcept;

    // 顶层：重复 Attach 无效果；Detach 未挂上的层无效果。
    void AttachTop(TopLayer& layer);
    void DetachTop(TopLayer& layer);
    // 模态内容仍可打开 Select 等子弹层，下层菜单不能越过遮罩接收输入。
    bool CapturesAbove(const TopLayer& layer, lg::Point p) const {
        for (auto it = tops_.rbegin(); it != tops_.rend() && *it != &layer; ++it)
            if (*it == grab_ || (*it)->CapturesTop(p)) return true;
        return false;
    }
    // 顶层内容变了：重画整个宿主（顶层可以画在任何子控件之上）。
    void RepaintTop() { Invalidate(); }

protected:
    void Draw(lg::Painter& painter, const lg::Theme& theme) override;
    void Prepare(lg::Painter& painter, const lg::Theme& theme) override;
    void DrawOverlay(lg::Painter& painter, const lg::Theme& theme) override;
    bool CapturesOverlay(lg::Point p) const override;
    void OnMouseDown(lg::Point local, uint32_t buttons) override;
    void OnMouseMove(lg::Point local, uint32_t buttons) override;
    void OnMouseUp(lg::Point local, uint32_t buttons) override;
    void OnMouseLeave() override;
    bool OnWheelAt(lg::Point window_dip, float delta) override;
    lg::CursorShape CursorAt(lg::Point local) const override;
    bool OnAnimate(float dt_seconds) override;

private:
    std::unique_ptr<engine::HostState> state_;
    lg::Material material_ = lg::Material::Clear();
    lg::Scheme scheme_ = lg::Scheme::Theme;
    BackdropKind kind_ = BackdropKind::Shader;
    lg::Color color_{0.05f, 0.06f, 0.09f, 1.0f};
    lg::ShaderParams shader_{};
    std::wstring image_path_;
    std::shared_ptr<const std::vector<uint8_t>> image_data_;
    lg::Color veil_{0.0f, 0.0f, 0.0f, 0.0f};
    bool motion_ = false;
    float time_ = 0.0f;
    bool pointer_ = false;
    lg::Point ptr_{0.5f, 0.5f}, ptr_vel_{}, ptr_target_{0.5f, 0.5f}, ptr_seen_{-1.0f, -1.0f};
    float gust_ = 0.0f;
    void NotePointer();
    bool AnimatePointer(float dt);
    std::vector<TopLayer*> tops_;
    TopLayer* grab_ = nullptr;   // 按下时截获指针的层（松开前一直归它）
    TopLayer* TopAt(lg::Point p) const;
    void DrawGather(lg::Painter& painter);
    void DrawSweepUnder(lg::Painter& painter);
    void DrawSweepOver(lg::Painter& painter);
    void AnimateSweep();
    void EndSweep();
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
};

} // namespace lg
