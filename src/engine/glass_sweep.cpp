// glass_sweep.cpp —— GlassHost::Sweep：整页换页（glass-sweep.ts 的 turnBehindWave，逐段对照）。
// 时间线（毫秒，墙钟）：
//   waiting  工作在跑：页面收向点，gather = hold · ease(pull) · pull（pull 走 1500 ms）；
//   snap     工作完成（且至少过了 1500 ms）：一击收到 strike 1.8，用 snap 700 ms × (1 − 起点/1.8)，
//            模糊圈同时出来；到底时拍下旧页（顶层之前、聚拢场之前的页面）；
//   turn     下一拍（OnAnimate，不在绘制中途）调用 change，再下一帧拍下新页；
//   run      波前跑完全程（duration(style) 秒）：页面在 letGo 240 ms 里弹回，旧页裁在波前前方，
//            波读两张页面图（各带近 / 远模糊）画出鼓起、渐进模糊、颜色与四边，光点白色。
#include "lg/GlassHost.h"
#include "engine/host_state.h"
#include "engine/wave_effect.h"
#include "engine/wave_model.h"
#include "lg/Core.h"
#include "lg/Window.h"
#include <d2d1effects.h>
#include <algorithm>
#include <chrono>
#include <cmath>

namespace lg {

namespace engine {
bool CopyTarget(lg::Painter& painter, ID2D1Bitmap1* bmp, const D2D1_RECT_U& src, const lg::Rect& clip) {
    ID2D1DeviceContext2* dc = painter.DeviceContext();
    if (!dc || !bmp) return false;
    const D2D1_POINT_2U dst{0, 0};
    HRESULT hr = bmp->CopyFromRenderTarget(&dst, dc, &src);
    if (hr == D2DERR_RENDER_TARGET_HAS_LAYER_OR_CLIPRECT && painter.ClipDepth() == 1) {
        // 宿主每帧整块失效：这一层脏区裁剪就是宿主自己的矩形（硬裁）。
        painter.PopClip();
        hr = bmp->CopyFromRenderTarget(&dst, dc, &src);
        painter.PushClip(clip, false);
    }
    return SUCCEEDED(hr);
}
}  // namespace engine

namespace {

using engine::HostState;
namespace wave = engine::wave;

// SWEEP（glass-sweep.ts）里换页用到的数。
constexpr float kLetGo = 240.0f, kGatherMs = 1500.0f, kHold = 1.35f, kStrike = 1.8f, kBeat = 0.0f, kSnap = 700.0f;
constexpr float kPhone = 393.0f * 852.0f;
constexpr float kNear = 7.0f;   // 近模糊（点），渲染器的 NEAR
// SWEEP.palette：套件自己的余弦调色板。
constexpr float kPalA[3] = {0.3868f, 0.4775f, 0.9051f}, kPalB[3] = {0.3987f, 0.2431f, 0.0931f},
                kPalC[3] = {0.5f, 0.5f, 0.5f}, kPalD[3] = {0.4333f, 0.0268f, 0.7671f};

double NowMs() {
    using namespace std::chrono;
    return duration<double, std::milli>(steady_clock::now().time_since_epoch()).count();
}
float Clamp01(float v) { return std::clamp(v, 0.0f, 1.0f); }
float Ease(float t) { return t * t * (3.0f - 2.0f * t); }
float Land(float t) { return 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t); }

wave::Rgb Blend(const wave::Rgb& a, const wave::Rgb& b, float t) {
    return {a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t};
}
wave::Rgb Rgb255(const lg::Color& c) { return {c.r * 255.0f, c.g * 255.0f, c.b * 255.0f}; }

// paletteOf：四色按 deep、vivid、light、pale 读，pale 走在波前前面、deep 拖在后面；没给就读套件调色板七处。
wave::Palette PaletteOf(const std::vector<lg::Color>& colors) {
    wave::Palette p;
    if (!colors.empty()) {
        const size_t n = colors.size();
        const wave::Rgb deep = Rgb255(colors[0 % n]), vivid = Rgb255(colors[1 % n]), light = Rgb255(colors[2 % n]),
                        pale = Rgb255(colors[3 % n]);
        p.colors = {vivid, light, deep, pale, vivid, Blend(light, pale, 0.5f), Blend(vivid, deep, 0.5f)};
        p.ahead = pale;
        p.behind = deep;
        return p;
    }
    auto at = [](float t) {
        wave::Rgb c{};
        for (int i = 0; i < 3; ++i) {
            c[i] = Clamp01(kPalA[i] + kPalB[i] * std::cos(2.0f * 3.14159265f * (kPalC[i] * t + kPalD[i]))) * 255.0f;
        }
        return c;
    };
    for (int i = 0; i < 7; ++i) p.colors.push_back(at(i / 7.0f));
    p.ahead = Blend(at(0.2f), {255, 255, 255}, 0.45f);
    p.behind = Blend(at(0.7f), {0, 0, 0}, 0.3f);
    return p;
}

bool AxisAlignedM(const D2D1_MATRIX_3X2_F& m) { return m._12 == 0.0f && m._21 == 0.0f && m._11 > 0.0f && m._22 > 0.0f; }

}  // namespace

bool GlassHost::CanSweep() const noexcept {
    return state_ && !state_->sweep.failed && !state_->gather.failed && MotionScale() > 0.0f &&
           state_->sweep.phase == HostState::Sweep::Idle;
}

bool GlassHost::Sweeping() const noexcept { return state_ && state_->sweep.phase != HostState::Sweep::Idle; }

SweepDone GlassHost::Sweep(const SweepOptions& options, std::function<void()> change) {
    if (!CanSweep()) return {};
    const lg::Rect& a = AbsoluteBounds();
    const float W = a.w, H = a.h;
    if (W < 16.0f || H < 16.0f) return {};
    // sweepFrom：点在控件与那一边对齐处；Center 是控件中心。
    const lg::Rect& c = options.control;
    const bool has_control = c.w > 0.0f && c.h > 0.0f;
    const lg::Point middle = has_control ? lg::Point{c.x + c.w * 0.5f, c.y + c.h * 0.5f}
                                            : lg::Point{a.x + W * 0.5f, a.y + H * 0.5f};
    lg::Point at = middle;
    switch (options.from) {
        case SweepFrom::Top: at = {middle.x, a.y}; break;
        case SweepFrom::Bottom: at = {middle.x, a.y + H}; break;
        case SweepFrom::Left: at = {a.x, middle.y}; break;
        case SweepFrom::Right: at = {a.x + W, middle.y}; break;
        case SweepFrom::Center: break;
    }
    // 页面收拢：span = 屏幕的短边。
    if (!Gather(at, GatherOptions{std::min(W, H), 16.0f})) return {};
    auto& g = state_->gather;
    g.driven = true;
    g.drive_gather = 0.0f;
    g.drive_haze = 0.0f;

    auto& s = state_->sweep;
    s.phase = HostState::Sweep::Waiting;
    ++s.id;
    s.began = NowMs();
    s.ready_at = -1.0;
    s.lean_from = 0.0f;
    s.gather = 0.0f;
    s.haze = 0.0f;
    s.change_due = false;
    s.changed = false;
    s.change = std::move(change);
    s.sx = a.x;
    s.sy = a.y;
    s.sw = W;
    s.sh = H;
    if (has_control) {
        s.kx = c.x;
        s.ky = c.y;
        s.kw = c.w;
        s.kh = c.h;
    } else {
        s.kw = s.kh = 0.0f;
    }

    // 这一次的波：从下或从左；从上 / 从右是它的镜像。
    const bool ring = options.from == SweepFrom::Center;
    const wave::WaveType type = ring ? wave::WaveType::Center
                                     : (options.from == SweepFrom::Left || options.from == SweepFrom::Right)
                                           ? wave::WaveType::Horizontal
                                           : wave::WaveType::Vertical;
    s.flip_x = options.from == SweepFrom::Right;
    s.flip_y = options.from == SweepFrom::Top;
    s.k = std::clamp(std::sqrt(W * H / kPhone), 0.6f, 2.2f);
    s.vw = W / s.k;
    s.vh = H / s.k;
    s.style = wave::DefaultStyle(type);
    // AT_ONCE：页面已经收过、击过了，波立刻出发。
    s.style.anticipation = 0.0f;
    s.style.pull = 0.0f;
    s.style.inhale = 0.0f;
    s.style.gather_glow = 0.0f;
    s.style.gather_dots = 0.0f;
    s.style.palette = PaletteOf(options.colors);
    s.style.corner_radius = 0.0f;
    // 发丝线与光点随缩放的平方根长：屏幕大一倍，线要更实，不要粗一倍。
    s.style.hairline_width /= std::sqrt(s.k);
    s.style.particle_size /= std::sqrt(s.k);
    s.total = wave::Duration(s.style);
    s.particles = wave::MakeParticles(s.style);
    s.front = wave::Front{};
    const float k = s.k;
    const float px = s.flip_x ? W - (at.x - a.x) : at.x - a.x;
    const float py = s.flip_y ? H - (at.y - a.y) : at.y - a.y;
    wave::Rect css;
    if (ring) {
        if (has_control) css = {c.x - a.x, c.y - a.y, c.w, c.h};
        else css = {px - 29.0f * k, py - 29.0f * k, 58.0f * k, 58.0f * k};
    } else if (type == wave::WaveType::Horizontal) {
        const float long_ = std::min(H * 0.5f, 240.0f * k);
        css = {-20.0f * k, py - long_ / 2.0f, 40.0f * k, long_};
    } else {
        const float long_ = std::min(W - 48.0f * k, 345.0f * k);
        css = {px - long_ / 2.0f, H - 20.0f * k, long_, 40.0f * k};
    }
    s.src = {css.x / k, css.y / k, css.w / k, css.h / k};
    // 画布在波前后面多远放开新页的图（页面本身已经是新页）：越过旧页被切开的地方。
    s.release = wave::kCoverZone + s.style.swell + 12.0f;

    // 波在跑时，一次按下、一次滚动或一个键立刻收尾（网站：a press, a scroll or a key ends the turn at once）：
    // 新页面已经就位，直接撤掉旧页与波，这次输入照常交给新页面。只订阅一次，宿主没了就不管。
    if (!s.cut_hooked) {
        if (auto* w = WindowOf()) {
            s.cut_hooked = true;
            std::weak_ptr<bool> guard = alive_;
            w->OnNativeMessage([this, guard](uint32_t msg, std::uintptr_t, std::intptr_t) {
                switch (msg) {
                    case 0x0100: case 0x0104:                              // WM_KEYDOWN / WM_SYSKEYDOWN
                    case 0x0201: case 0x0204: case 0x0207: case 0x020B:    // 左 / 右 / 中 / X 键按下
                    case 0x020A: case 0x020E:                              // 滚轮 / 横向滚轮
                    case 0x0246:                                           // WM_POINTERDOWN（触摸 / 笔）
                        break;
                    default:
                        return;
                }
                const auto live = guard.lock();
                if (!live || !*live || !state_) return;
                if (state_->sweep.phase == HostState::Sweep::Run) EndSweep();
            });
        }
    }

    if (!AnimationListed()) Animate();
    Invalidate();
    std::weak_ptr<bool> alive = alive_;
    const uint64_t id = s.id;
    return [this, alive, id](bool ok) {
        const auto live = alive.lock();
        if (!live || !*live || !state_) return;
        auto& sw = state_->sweep;
        if (sw.id != id || sw.phase != HostState::Sweep::Waiting || sw.ready_at >= 0.0) return;
        if (!ok) {
            // 工作失败：页面放开，什么都不换。
            EndSweep();
            return;
        }
        // 页面至少给它收拢的时间（SWEEP.gather），再等一拍（beat）。
        sw.ready_at = std::max(NowMs(), sw.began + kGatherMs) + kBeat;
        if (!AnimationListed()) Animate();
        Invalidate();
    };
}

void GlassHost::EndSweep() {
    if (!state_) return;
    auto& s = state_->sweep;
    s.phase = HostState::Sweep::Idle;
    s.change = nullptr;
    s.change_due = s.changed = false;
    for (auto& p : s.pages) p.Reset();
    s.pw = s.ph = 0;
    if (s.fx) {
        for (UINT32 i = 0; i < 6; ++i) s.fx->SetInput(i, nullptr);
    }
    for (auto& e : s.blurred) e.Reset();
    s.particles.clear();
    if (state_->gather.driven) EndGather();
    Invalidate();
}

void GlassHost::AnimateSweep() {
    auto& s = state_->sweep;
    if (s.phase != HostState::Sweep::Turn || !s.change_due || s.changed) return;
    s.changed = true;
    // 新页面须在 change 返回时就在：下一帧拍下它。
    std::function<void()> change = std::move(s.change);
    s.change = nullptr;
    const uint64_t id = s.id;
    if (change) change();
    if (!state_ || s.id != id) return;
    // 旧页没拍成（设备不支持）：页面直接换了，放开。
    if (!s.pages[0]) EndSweep();
}

void GlassHost::DrawSweepUnder(lg::Painter& painter) {
    using namespace engine;
    if (!state_) return;
    auto& s = state_->sweep;
    if (s.phase == HostState::Sweep::Idle) return;
    auto& g = state_->gather;
    const double t = NowMs();
    ID2D1DeviceContext2* dc = painter.DeviceContext();
    D2D1_MATRIX_3X2_F m{};
    if (dc) dc->GetTransform(&m);
    const bool usable = dc && AxisAlignedM(m);
    const float dpr = usable ? m._11 : 1.0f;
    const float ox_px = s.sx * m._11 + m._31, oy_px = s.sy * m._22 + m._32;

    // 屏幕在目标上的像素区（裁到目标）。
    auto region = [&](long& L, long& T, long& R, long& B) {
        const D2D1_SIZE_U tp = dc->GetPixelSize();
        L = std::max(0L, static_cast<long>(std::floor(ox_px)));
        T = std::max(0L, static_cast<long>(std::floor(oy_px)));
        R = std::min(static_cast<long>(tp.width), static_cast<long>(std::ceil(ox_px + s.sw * dpr)));
        B = std::min(static_cast<long>(tp.height), static_cast<long>(std::ceil(oy_px + s.sh * dpr)));
        return R - L >= 8 && B - T >= 8;
    };
    // 拍下页面此刻的样子（顶层、聚拢场都还没画）。
    auto capture = [&](int which) -> bool {
        if (!usable) return false;
        long L, T, R, B;
        if (!region(L, T, R, B)) return false;
        const uint32_t w = static_cast<uint32_t>(R - L), h = static_cast<uint32_t>(B - T);
        if (which == 1 && (w != s.pw || h != s.ph || L != s.L || T != s.T)) return false;
        float dx = 96.0f, dy = 96.0f;
        dc->GetDpi(&dx, &dy);
        D2D1_BITMAP_PROPERTIES1 props{};
        props.pixelFormat = {DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED};
        props.dpiX = dx;
        props.dpiY = dy;
        props.bitmapOptions = D2D1_BITMAP_OPTIONS_NONE;
        ComPtr<ID2D1Bitmap1> bmp;
        if (FAILED(dc->CreateBitmap(D2D1::SizeU(w, h), nullptr, 0, &props, bmp.GetAddressOf())) || !bmp) return false;
        const D2D1_RECT_U src{static_cast<UINT32>(L), static_cast<UINT32>(T), static_cast<UINT32>(R),
                              static_cast<UINT32>(B)};
        if (!CopyTarget(painter, bmp.Get(), src, AbsoluteBounds())) return false;
        s.pages[which] = bmp;
        if (which == 0) {
            s.pw = w;
            s.ph = h;
            s.L = L;
            s.T = T;
        }
        return true;
    };
    // 两张页面图的近 / 远模糊（渲染器的 blurred()：页面边缘按 clamp 延伸），换页时烤一次。
    auto bake = [&]() -> bool {
        ComPtr<ID2D1Device> device;
        dc->GetDevice(&device);
        ComPtr<ID2D1DeviceContext> ctx;
        if (!device || FAILED(device->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &ctx))) return false;
        float dx = 96.0f, dy = 96.0f;
        dc->GetDpi(&dx, &dy);
        ctx->SetDpi(dx, dy);
        ctx->SetUnitMode(dc->GetUnitMode());
        const bool pixels = dc->GetUnitMode() == D2D1_UNIT_MODE_PIXELS;
        const float unit = pixels ? 1.0f : 96.0f / dx;   // 像素 → 上下文单位
        D2D1_BITMAP_PROPERTIES1 props{};
        props.pixelFormat = {DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED};
        props.dpiX = dx;
        props.dpiY = dy;
        props.bitmapOptions = D2D1_BITMAP_OPTIONS_TARGET;
        const float sigma_pt[2] = {kNear, std::max(s.style.blur, kNear)};
        ComPtr<ID2D1Effect> border, blur;
        if (FAILED(ctx->CreateEffect(CLSID_D2D1Border, &border)) || FAILED(ctx->CreateEffect(CLSID_D2D1GaussianBlur, &blur)))
            return false;
        border->SetValue(D2D1_BORDER_PROP_EDGE_MODE_X, D2D1_BORDER_EDGE_MODE_CLAMP);
        border->SetValue(D2D1_BORDER_PROP_EDGE_MODE_Y, D2D1_BORDER_EDGE_MODE_CLAMP);
        blur->SetInputEffect(0, border.Get());
        blur->SetValue(D2D1_GAUSSIANBLUR_PROP_BORDER_MODE, D2D1_BORDER_MODE_SOFT);
        blur->SetValue(D2D1_GAUSSIANBLUR_PROP_OPTIMIZATION, D2D1_GAUSSIANBLUR_OPTIMIZATION_BALANCED);
        const D2D1_RECT_F area = D2D1::RectF(0.0f, 0.0f, s.pw * unit, s.ph * unit);
        for (int page = 0; page < 2; ++page) {
            border->SetInput(0, s.pages[page].Get());
            for (int level = 0; level < 2; ++level) {
                ComPtr<ID2D1Bitmap1> out;
                if (FAILED(ctx->CreateBitmap(D2D1::SizeU(s.pw, s.ph), nullptr, 0, &props, out.GetAddressOf())) || !out)
                    return false;
                blur->SetValue(D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION, sigma_pt[level] * s.k * dpr * unit);
                ctx->SetTarget(out.Get());
                ctx->BeginDraw();
                ctx->SetTransform(D2D1::Matrix3x2F::Identity());
                ctx->Clear(D2D1::ColorF(0, 0, 0, 0));
                ctx->DrawImage(blur.Get(), nullptr, &area, D2D1_INTERPOLATION_MODE_LINEAR, D2D1_COMPOSITE_MODE_SOURCE_COPY);
                const HRESULT hr = ctx->EndDraw();
                ctx->SetTarget(nullptr);
                if (FAILED(hr)) return false;
                s.blurred[page * 2 + level] = out;
            }
        }
        if (!s.fx) {
            ID2D1Effect* fx = CreateWaveEffect(dc);
            if (!fx) {
                s.failed = true;
                return false;
            }
            s.fx.Attach(fx);
        }
        s.fx->SetInput(0, s.pages[0].Get());
        s.fx->SetInput(1, s.blurred[0].Get());
        s.fx->SetInput(2, s.blurred[1].Get());
        s.fx->SetInput(3, s.pages[1].Get());
        s.fx->SetInput(4, s.blurred[2].Get());
        s.fx->SetInput(5, s.blurred[3].Get());
        return true;
    };

    if (s.phase == HostState::Sweep::Waiting || s.phase == HostState::Sweep::Snap) {
        if (s.phase == HostState::Sweep::Waiting && s.ready_at >= 0.0 && t >= s.ready_at) {
            s.phase = HostState::Sweep::Snap;
            s.snap_at = t;
            s.snap_from = s.gather;
        }
        // （等那一拍时也不能停：页面不能在击之前站住。）
        const float pull = Clamp01(static_cast<float>(t - s.began) / (kGatherMs + kBeat));
        // 页面一直收到 hold，越收越快。
        float gather = s.lean_from + std::max(0.0f, kHold - s.lean_from) * Ease(pull) * pull;
        float haze = 0.0f;
        bool blown = false;
        if (s.phase == HostState::Sweep::Snap) {
            // 一击：剩下的路收到 strike，用 snap 的一部分（已经收得越深越短）。
            const float top = std::max(kStrike, s.snap_from);
            const float length = top > 0.0f ? kSnap * (1.0f - s.snap_from / top) : 0.0f;
            const float blow = length > 0.0f ? Clamp01(static_cast<float>(t - s.snap_at) / length) : 1.0f;
            gather = s.snap_from + (top - s.snap_from) * Land(blow);
            haze = Ease(blow);
            blown = blow >= 1.0f;
        }
        s.gather = gather;
        s.haze = haze;
        g.drive_gather = gather;
        g.drive_haze = haze;
        if (blown) {
            // 页面马上要换成另一张：此刻拍下旧页（聚拢场之前）。拍不成就不画波，只换页。
            if (!capture(0)) s.pages[0].Reset();
            s.phase = HostState::Sweep::Turn;
            s.change_due = true;
        }
        return;
    }
    if (s.phase == HostState::Sweep::Turn) {
        if (!s.changed) return;
        // 新页已经画在目标上了：拍下来，烤模糊，波出发。
        if (!s.pages[0] || !capture(1) || !bake()) {
            EndSweep();
            return;
        }
        s.phase = HostState::Sweep::Run;
        s.run_at = t;
        s.break_from = s.gather;
    }
    if (s.phase != HostState::Sweep::Run) return;
    if (!s.pages[0] || !s.pages[1] || !usable) {
        EndSweep();
        return;
    }
    const float since = static_cast<float>(t - s.run_at);
    const float p = Clamp01(since / (s.total * 1000.0f));
    // 波出发、页面放开：击进去的那一下随波前张开弹回来。
    const float go_ = std::max(0.0f, 1.0f - since / std::max(1.0f, kLetGo));
    const float go = go_ * go_;
    s.gather = s.break_from * go;
    s.haze = std::min(1.0f, s.break_from) * go;
    if (p >= 1.0f) {
        EndSweep();
        return;
    }
    if (g.driven) {
        if (go <= 0.0f) EndGather();
        else {
            g.drive_gather = s.gather;
            g.drive_haze = s.haze;
        }
    }
    wave::WaveFrontAt(p, s.src, s.vw, s.vh, s.style, s.front);
    if (s.front.has_cleared) return;   // 旧页已经一点不剩

    // 旧页还在波前前方的部分：屏幕挖掉一个比波前小 COVER_ZONE 的洞（波前自己的形状），
    // 再挖掉按下的控件（它的成功态是新页的，换页时就显示）。
    ComPtr<ID2D1Factory> factory;
    dc->GetFactory(&factory);
    if (!factory) return;
    const wave::Front& f = s.front;
    const float k = s.k;
    const float L = static_cast<float>(s.L), T = static_cast<float>(s.T);
    const float PW = static_cast<float>(s.pw), PH = static_cast<float>(s.ph);
    auto to_px = [&](float x, float y) {
        const float X = s.flip_x ? s.sw - x : x, Y = s.flip_y ? s.sh - y : y;
        return D2D1::Point2F(ox_px + X * dpr, oy_px + Y * dpr);
    };
    ComPtr<ID2D1PathGeometry> ahead;
    const float l = f.radius - wave::kCoverZone;
    if (l > 0.0f) {
        ComPtr<ID2D1GeometrySink> sink;
        if (FAILED(factory->CreatePathGeometry(&ahead)) || FAILED(ahead->Open(&sink))) return;
        sink->SetFillMode(D2D1_FILL_MODE_ALTERNATE);
        const float m0x = L - 0.02f * PW, m0y = T - 0.02f * PH, m1x = L + 1.02f * PW, m1y = T + 1.02f * PH;
        sink->BeginFigure(D2D1::Point2F(m0x, m0y), D2D1_FIGURE_BEGIN_FILLED);
        sink->AddLine(D2D1::Point2F(m1x, m0y));
        sink->AddLine(D2D1::Point2F(m1x, m1y));
        sink->AddLine(D2D1::Point2F(m0x, m1y));
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        const float cs = std::cos(f.tilt), sn = std::sin(f.tilt);
        for (int i = 0; i <= 56; ++i) {
            const float turn = i / 56.0f * 2.0f * 3.14159265f;
            const float qx = ((std::cos(turn) >= 0.0f ? f.spine : -f.spine) + l * std::cos(turn)) / f.squash;
            const float qy = l * std::sin(turn);
            const D2D1_POINT_2F pt = to_px((f.ox + cs * qx - sn * qy) * k, (f.oy + sn * qx + cs * qy) * k);
            if (i == 0) sink->BeginFigure(pt, D2D1_FIGURE_BEGIN_FILLED);
            else sink->AddLine(pt);
        }
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        if (FAILED(sink->Close())) return;
    }
    ComPtr<ID2D1PathGeometry> kept;
    if (s.kw > 0.0f && s.kh > 0.0f) {
        ComPtr<ID2D1GeometrySink> sink;
        if (SUCCEEDED(factory->CreatePathGeometry(&kept)) && SUCCEEDED(kept->Open(&sink))) {
            sink->SetFillMode(D2D1_FILL_MODE_ALTERNATE);
            const float m0x = L - 4.0f, m0y = T - 4.0f, m1x = L + PW + 4.0f, m1y = T + PH + 4.0f;
            sink->BeginFigure(D2D1::Point2F(m0x, m0y), D2D1_FIGURE_BEGIN_FILLED);
            sink->AddLine(D2D1::Point2F(m1x, m0y));
            sink->AddLine(D2D1::Point2F(m1x, m1y));
            sink->AddLine(D2D1::Point2F(m0x, m1y));
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            const float x0 = s.kx * m._11 + m._31, y0 = s.ky * m._22 + m._32;
            const float x1 = (s.kx + s.kw) * m._11 + m._31, y1 = (s.ky + s.kh) * m._22 + m._32;
            sink->BeginFigure(D2D1::Point2F(x0, y0), D2D1_FIGURE_BEGIN_FILLED);
            sink->AddLine(D2D1::Point2F(x1, y0));
            sink->AddLine(D2D1::Point2F(x1, y1));
            sink->AddLine(D2D1::Point2F(x0, y1));
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            if (FAILED(sink->Close())) kept.Reset();
        } else {
            kept.Reset();
        }
    }
    dc->SetTransform(D2D1::Matrix3x2F::Identity());
    if (ahead) dc->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), ahead.Get()), nullptr);
    if (kept) dc->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), kept.Get()), nullptr);
    dc->DrawBitmap(s.pages[0].Get(), D2D1::RectF(L, T, L + PW, T + PH), 1.0f, D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR,
                   nullptr);
    if (kept) dc->PopLayer();
    if (ahead) dc->PopLayer();
    dc->SetTransform(m);
}

void GlassHost::DrawSweepOver(lg::Painter& painter) {
    using namespace engine;
    if (!state_) return;
    auto& s = state_->sweep;
    if (s.phase != HostState::Sweep::Run || !s.fx || !s.pages[0] || !s.pages[1]) return;
    ID2D1DeviceContext2* dc = painter.DeviceContext();
    if (!dc) return;
    D2D1_MATRIX_3X2_F m{};
    dc->GetTransform(&m);
    if (!AxisAlignedM(m)) return;
    const float dpr = m._11;
    const wave::Front& f = s.front;
    const wave::WaveStyle& st = s.style;
    const float p = Clamp01(static_cast<float>(NowMs() - s.run_at) / (s.total * 1000.0f));

    WaveConstants c{};
    c.size[0] = s.vw;
    c.size[1] = s.vh;
    c.size[2] = s.k;
    c.size[3] = dpr;
    c.flip[0] = s.flip_x ? 1.0f : 0.0f;
    c.flip[1] = s.flip_y ? 1.0f : 0.0f;
    c.flip[2] = static_cast<float>(s.pw);
    c.flip[3] = static_cast<float>(s.ph);
    const float energy = f.energy, gravity = f.gravity;
    const float fv[19] = {f.ox,      f.oy,    f.spine,         f.radius, f.squash,         f.time,
                          energy,    f.swell, f.width,         f.height, gravity,          f.glow,
                          f.clear_radius, f.rim, f.tilt,       f.ring ? 1.0f : 0.0f, f.hold, f.launched ? 1.0f : 0.0f,
                          f.hair_clear_radius};
    for (int i = 0; i < 19; ++i) c.f[i] = fv[i];
    const bool acting = energy > 0.0f;
    c.flags[0] = f.has_cleared ? 0.0f : 1.0f;
    c.flags[1] = f.launched ? 1.0f : 0.0f;
    c.flags[2] = (acting || gravity > 0.0f) ? 1.0f : 0.0f;
    c.flags[3] = 0.0f;   // 两张页面
    c.o1[0] = 0.0f;      // floor：只占波改动的地方
    c.o1[1] = s.release;
    c.o1[2] = st.amplitude;
    c.o1[3] = st.lens_width;
    c.o2[0] = st.aberration;
    c.o2[1] = acting ? std::max(st.blur, kNear) : 0.0f;
    c.o2[2] = st.blur_ahead;
    c.o2[3] = st.blur_behind;
    const int colors = std::min<int>(static_cast<int>(st.palette.colors.size()), 9);
    c.o3[0] = kNear;
    c.o3[1] = static_cast<float>(std::max(colors, 1));
    c.o3[2] = st.lead;
    c.o3[3] = st.tail;
    c.o4[0] = st.strength;
    c.o4[1] = st.rim_width;
    c.o4[2] = st.rim_softness;
    c.o4[3] = st.corner_radius;
    c.o5[0] = st.rim_unevenness;
    c.o5[1] = st.rim_pulse;
    c.o5[2] = st.hairline_width;
    c.o5[3] = st.hairline_opacity;
    c.o6[0] = st.hairline_white;
    c.o6[1] = 1.0f;   // round：CSS 的圆角
    for (int i = 0; i < colors; ++i) {
        const auto lab = wave::Oklab(st.palette.colors[i]);
        c.pal[i][0] = lab[0];
        c.pal[i][1] = lab[1];
        c.pal[i][2] = lab[2];
    }
    const auto ah = wave::Oklab(st.palette.ahead), be = wave::Oklab(st.palette.behind);
    for (int i = 0; i < 3; ++i) {
        c.ahead[i] = ah[i];
        c.behind[i] = be[i];
    }
    float lumps[wave::kLumps * 3];
    wave::RimLumps(p * s.total, s.vw, s.vh, 0.0f, st.rim_pulse, lumps);
    for (int i = 0; i < wave::kLumps; ++i) {
        c.lumps[i][0] = lumps[i * 3];
        c.lumps[i][1] = lumps[i * 3 + 1];
        c.lumps[i][2] = lumps[i * 3 + 2];
    }
    c.out[0] = 0.0f;
    c.out[1] = 0.0f;
    c.out[2] = static_cast<float>(s.pw);
    c.out[3] = static_cast<float>(s.ph);
    if (!SetWaveConstants(s.fx.Get(), c)) return;
    dc->SetTransform(D2D1::Matrix3x2F::Identity());
    const D2D1_POINT_2F off{static_cast<float>(s.L), static_cast<float>(s.T)};
    dc->DrawImage(s.fx.Get(), &off, nullptr, D2D1_INTERPOLATION_MODE_LINEAR, D2D1_COMPOSITE_MODE_SOURCE_OVER);

    // 光点：白色小圆，透明度 = 它此刻的亮度（渲染器的点精灵，覆盖率按半径 +0.5 px 抗锯齿）。
    if (!s.dot && FAILED(dc->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 1), &s.dot))) s.dot.Reset();
    if (s.dot) {
        const float ox_px = s.sx * m._11 + m._31, oy_px = s.sy * m._22 + m._32;
        wave::Spot spot;
        for (const wave::Particle& part : s.particles) {
            spot = wave::ParticleAt(part, f, s.src, st);
            if (spot.a <= 0.002f) continue;
            const float size = std::floor(part.size * 10.0f) / 10.0f;
            const float cx = spot.x * s.k, cy = spot.y * s.k;
            const float X = s.flip_x ? s.sw - cx : cx, Y = s.flip_y ? s.sh - cy : cy;
            const float r = std::max(0.5f, size * s.k * dpr * 0.5f);
            s.dot->SetOpacity(std::min(spot.a, 0.999f));
            dc->FillEllipse(D2D1::Ellipse(D2D1::Point2F(ox_px + X * dpr, oy_px + Y * dpr), r, r), s.dot.Get());
        }
    }
    dc->SetTransform(m);
}

}  // namespace lg
