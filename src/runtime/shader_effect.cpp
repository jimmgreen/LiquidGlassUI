// shader_effect.cpp —— 程序化背景着色器的 D2D 零输入自定义效果（自 LUMENUI src/core/shader_effect.cpp 迁入）。
#include "shader_effect.h"
#include "lg/runtime/Shader.h"
#include <d2d1effectauthor.h>
#include <atomic>
#include <cmath>
#include <cstring>
#include <new>
#include <algorithm>
#include "lg_backdrop_ps.h"   // 构建期 fxc 生成（g_lg_backdrop_ps）

namespace lg::rt {
namespace {

// 效果类 / 像素着色器 GUID：与 LUMEN 的不同（第 5 阶段前两者可能注册在同一个 D2D 工厂上）。
// {3B7A9E21-6C4D-4F18-B2A5-91D0E7C35F62}
constexpr CLSID kShaderEffectClsid{0x3b7a9e21, 0x6c4d, 0x4f18, {0xb2, 0xa5, 0x91, 0xd0, 0xe7, 0xc3, 0x5f, 0x62}};
// {A4E05C93-17B2-4D6E-8F31-5C9A2B7D0E84}
constexpr GUID kShaderGuid{0xa4e05c93, 0x17b2, 0x4d6e, {0x8f, 0x31, 0x5c, 0x9a, 0x2b, 0x7d, 0x0e, 0x84}};

constexpr wchar_t kEffectXml[] =
    L"<?xml version='1.0'?>"
    L"<Effect>"
    L"<Property name='DisplayName' type='string' value='LiquidGlass Backdrop'/>"
    L"<Property name='Author' type='string' value='LiquidGlass'/>"
    L"<Property name='Category' type='string' value='Source'/>"
    L"<Property name='Description' type='string' value='Procedural backdrop light'/>"
    L"<Inputs/>"
    L"<Property name='Constants' type='blob'>"
    L"<Property name='DisplayName' type='string' value='Constants'/>"
    L"</Property>"
    L"</Effect>";

class ShaderEffectImpl final : public ID2D1EffectImpl, public ID2D1DrawTransform {
public:
    static HRESULT CALLBACK Create(IUnknown** out) {
        if (!out) return E_POINTER;
        auto* impl = new (std::nothrow) ShaderEffectImpl();
        *out = impl ? static_cast<ID2D1EffectImpl*>(impl) : nullptr;
        return impl ? S_OK : E_OUTOFMEMORY;
    }

    static HRESULT CALLBACK SetConstantsBinding(IUnknown* effect, const BYTE* data, UINT32 size) {
        return FromUnknown(effect)->SetConstants(data, size);
    }
    static HRESULT CALLBACK GetConstantsBinding(const IUnknown* effect, BYTE* data, UINT32 size,
                                                UINT32* actual) {
        return FromUnknown(const_cast<IUnknown*>(effect))->GetConstants(data, size, actual);
    }

    // IUnknown
    IFACEMETHODIMP QueryInterface(REFIID riid, void** out) override {
        if (!out) return E_POINTER;
        if (riid == __uuidof(ID2D1EffectImpl) || riid == __uuidof(IUnknown)) {
            *out = static_cast<ID2D1EffectImpl*>(this);
        } else if (riid == __uuidof(ID2D1DrawTransform) || riid == __uuidof(ID2D1Transform) ||
                   riid == __uuidof(ID2D1TransformNode)) {
            *out = static_cast<ID2D1DrawTransform*>(this);
        } else {
            *out = nullptr;
            return E_NOINTERFACE;
        }
        AddRef();
        return S_OK;
    }
    IFACEMETHODIMP_(ULONG) AddRef() override { return ++refs_; }
    IFACEMETHODIMP_(ULONG) Release() override {
        const ULONG left = --refs_;
        if (left == 0) delete this;
        return left;
    }

    // ID2D1EffectImpl
    IFACEMETHODIMP Initialize(ID2D1EffectContext* context, ID2D1TransformGraph* graph) override {
        if (!context || !graph) return E_INVALIDARG;
        HRESULT hr = context->LoadPixelShader(kShaderGuid, g_lg_backdrop_ps,
                                              static_cast<UINT32>(sizeof(g_lg_backdrop_ps)));
        if (FAILED(hr)) return hr;
        return graph->SetSingleTransformNode(static_cast<ID2D1DrawTransform*>(this));
    }
    IFACEMETHODIMP PrepareForRender(D2D1_CHANGE_TYPE) override {
        if (!draw_info_) return E_FAIL;
        return draw_info_->SetPixelShaderConstantBuffer(reinterpret_cast<const BYTE*>(&constants_),
                                                        static_cast<UINT32>(sizeof(constants_)));
    }
    IFACEMETHODIMP SetGraph(ID2D1TransformGraph*) override { return E_NOTIMPL; }

    // ID2D1DrawTransform
    IFACEMETHODIMP SetDrawInfo(ID2D1DrawInfo* info) override {
        if (!info) return E_INVALIDARG;
        if (draw_info_) draw_info_->Release();
        draw_info_ = info;
        draw_info_->AddRef();
        return draw_info_->SetPixelShader(kShaderGuid);
    }

    // ID2D1Transform -- a generator: no inputs, output is exactly size[] pixels.
    IFACEMETHODIMP MapOutputRectToInputRects(const D2D1_RECT_L*, D2D1_RECT_L*,
                                             UINT32 count) const override {
        return count == 0 ? S_OK : E_INVALIDARG;
    }
    IFACEMETHODIMP MapInputRectsToOutputRect(const D2D1_RECT_L*, const D2D1_RECT_L*, UINT32 count,
                                             D2D1_RECT_L* output,
                                             D2D1_RECT_L* opaque) override {
        if (count != 0 || !output || !opaque) return E_INVALIDARG;
        *output = OutputRect();
        *opaque = D2D1_RECT_L{0, 0, 0, 0};
        return S_OK;
    }
    IFACEMETHODIMP MapInvalidRect(UINT32, D2D1_RECT_L, D2D1_RECT_L* invalid) const override {
        if (!invalid) return E_INVALIDARG;
        *invalid = OutputRect();
        return S_OK;
    }

    // ID2D1TransformNode
    IFACEMETHODIMP_(UINT32) GetInputCount() const override { return 0; }

private:
    ShaderEffectImpl() = default;
    ~ShaderEffectImpl() {
        if (draw_info_) draw_info_->Release();
    }

    static ShaderEffectImpl* FromUnknown(IUnknown* unknown) {
        // Create hands D2D the ID2D1EffectImpl sub-object; bindings receive that pointer back.
        return static_cast<ShaderEffectImpl*>(reinterpret_cast<ID2D1EffectImpl*>(unknown));
    }

    D2D1_RECT_L OutputRect() const {
        const LONG w = static_cast<LONG>(std::ceil(constants_.size[0] > 0.0f ? constants_.size[0] : 0.0f));
        const LONG h = static_cast<LONG>(std::ceil(constants_.size[1] > 0.0f ? constants_.size[1] : 0.0f));
        return D2D1_RECT_L{0, 0, w, h};
    }

    HRESULT SetConstants(const BYTE* data, UINT32 size) {
        if (!data || size != sizeof(constants_)) return E_INVALIDARG;
        std::memcpy(&constants_, data, sizeof(constants_));
        return S_OK;
    }
    HRESULT GetConstants(BYTE* data, UINT32 size, UINT32* actual) const {
        if (actual) *actual = static_cast<UINT32>(sizeof(constants_));
        if (!data) return S_OK;
        if (size < sizeof(constants_)) return E_NOT_SUFFICIENT_BUFFER;
        std::memcpy(data, &constants_, sizeof(constants_));
        return S_OK;
    }

    std::atomic<ULONG> refs_{1};
    ID2D1DrawInfo* draw_info_ = nullptr;
    ShaderConstants constants_{};
};

bool RegisterShaderEffect(ID2D1DeviceContext* dc) {
    ID2D1Factory* factory = nullptr;
    dc->GetFactory(&factory);
    if (!factory) return false;
    ID2D1Factory1* factory1 = nullptr;
    const HRESULT qi = factory->QueryInterface(__uuidof(ID2D1Factory1),
                                               reinterpret_cast<void**>(&factory1));
    factory->Release();
    if (FAILED(qi) || !factory1) return false;
    const D2D1_PROPERTY_BINDING bindings[] = {
        {L"Constants", &ShaderEffectImpl::SetConstantsBinding, &ShaderEffectImpl::GetConstantsBinding},
    };
    const HRESULT hr = factory1->RegisterEffectFromString(kShaderEffectClsid, kEffectXml, bindings,
                                                          1, &ShaderEffectImpl::Create);
    factory1->Release();
    return SUCCEEDED(hr);
}

} // namespace

ID2D1Effect* CreateShaderEffect(ID2D1DeviceContext* dc) {
    if (!dc) return nullptr;
    ID2D1Effect* effect = nullptr;
    // Registration is per factory; try the fast path first, register once on miss.
    if (FAILED(dc->CreateEffect(kShaderEffectClsid, &effect)) || !effect) {
        effect = nullptr;
        if (!RegisterShaderEffect(dc)) return nullptr;
        if (FAILED(dc->CreateEffect(kShaderEffectClsid, &effect)) || !effect) return nullptr;
    }
    return effect;
}

bool SetShaderConstants(ID2D1Effect* effect, const ShaderConstants& constants) {
    if (!effect) return false;
    return SUCCEEDED(effect->SetValue(0, D2D1_PROPERTY_TYPE_BLOB,
                                      reinterpret_cast<const BYTE*>(&constants),
                                      static_cast<UINT32>(sizeof(constants))));
}

void FillShaderConstants(ShaderConstants& c, const ShaderParams& params, float w, float h, float dpi, float time) {
    c = {};
    c.size[0] = w;
    c.size[1] = h;
    constexpr float kTimeWrap = 3600.0f;
    const float t = std::fmod(time, kTimeWrap);
    c.time = t < 0.0f ? t + kTimeWrap : t;
    c.kind = static_cast<float>(params.kind);
    c.scale = std::max(0.05f, params.scale);
    c.intensity = std::clamp(params.intensity, 0.0f, 1.0f);
    c.grain = std::clamp(params.grain, 0.0f, 1.0f);
    c.seed = params.seed;
    c.center[0] = params.center.x;
    c.center[1] = params.center.y;
    c.dpi = std::max(0.25f, dpi);
    c.tint[0] = params.tint.r;
    c.tint[1] = params.tint.g;
    c.tint[2] = params.tint.b;
    c.tint[3] = params.tint.a;
    const ShaderPalette& pal = params.palette;
    const uint8_t count = std::min<uint8_t>(pal.count, static_cast<uint8_t>(kShaderMaxColors));
    c.color_count = static_cast<float>(count);
    for (uint8_t i = 0; i < count; ++i) {
        c.colors[i][0] = pal.colors[i].r;
        c.colors[i][1] = pal.colors[i].g;
        c.colors[i][2] = pal.colors[i].b;
        c.colors[i][3] = std::clamp(pal.colors[i].a, 0.0f, 1.0f);
    }
    c.back[0] = pal.back.r;
    c.back[1] = pal.back.g;
    c.back[2] = pal.back.b;
    c.back[3] = std::clamp(pal.back.a, 0.0f, 1.0f);
    const ShaderShape& sh = params.shape;
    c.distortion = std::clamp(sh.distortion, 0.0f, 1.0f);
    c.swirl = std::clamp(sh.swirl, 0.0f, 1.0f);
    c.repetition = std::clamp(sh.repetition, 1.0f, 10.0f);
    c.softness = std::clamp(sh.softness, 0.0f, 1.0f);
    c.shift_red = std::clamp(sh.shift_red, -1.0f, 1.0f);
    c.shift_blue = std::clamp(sh.shift_blue, -1.0f, 1.0f);
    c.metal_distortion = std::clamp(sh.metal_distortion, 0.0f, 1.0f);
    c.contour = std::clamp(sh.contour, 0.0f, 1.0f);
    c.angle = sh.angle;
}

}  // namespace lg::rt
