// gather_effect.cpp —— 页面聚拢 / 波纹自定义效果 + gatherPage 时间线（glass-gather.ts）。
// 结构同 glass_effect.cpp：单 DrawTransform 节点、blob 常量。
#include "engine/gather_effect.h"
#include <d2d1effectauthor.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <new>
#include "lg_gather_ps.h"   // 构建期 fxc 生成（g_lg_gather_ps）

namespace lg::engine {
namespace {

// {3E8C51D2-94A7-4B0F-B6E3-1F2A7C9D0E48}
constexpr CLSID kGatherEffectClsid{0x3e8c51d2, 0x94a7, 0x4b0f, {0xb6, 0xe3, 0x1f, 0x2a, 0x7c, 0x9d, 0x0e, 0x48}};
// {A1F04B6C-2D85-4E93-9C17-6B3E8D52F0A9}
constexpr GUID kGatherShaderGuid{0xa1f04b6c, 0x2d85, 0x4e93, {0x9c, 0x17, 0x6b, 0x3e, 0x8d, 0x52, 0xf0, 0xa9}};

constexpr UINT32 kInputs = 4;

constexpr wchar_t kEffectXml[] =
    L"<?xml version='1.0'?>"
    L"<Effect>"
    L"<Property name='DisplayName' type='string' value='Liquid Glass Gather'/>"
    L"<Property name='Author' type='string' value='LiquidGlassUI'/>"
    L"<Property name='Category' type='string' value='Stylize'/>"
    L"<Property name='Description' type='string' value='Page gather and ripple (glass-gather)'/>"
    L"<Inputs>"
    L"<Input name='Page'/>"
    L"<Input name='Soft1'/>"
    L"<Input name='Soft2'/>"
    L"<Input name='Soft3'/>"
    L"</Inputs>"
    L"<Property name='Constants' type='blob'>"
    L"<Property name='DisplayName' type='string' value='Constants'/>"
    L"</Property>"
    L"</Effect>";

class GatherEffectImpl final : public ID2D1EffectImpl, public ID2D1DrawTransform {
public:
    static HRESULT CALLBACK Create(IUnknown** out) {
        if (!out) return E_POINTER;
        auto* impl = new (std::nothrow) GatherEffectImpl();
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
        HRESULT hr = context->LoadPixelShader(kGatherShaderGuid, g_lg_gather_ps,
                                              static_cast<UINT32>(sizeof(g_lg_gather_ps)));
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
        D2D1_INPUT_DESCRIPTION desc{};
        desc.filter = D2D1_FILTER_MIN_MAG_MIP_LINEAR;
        desc.levelOfDetailCount = 0;
        for (UINT32 i = 0; i < kInputs; ++i) {
            const HRESULT hr = draw_info_->SetInputDescription(i, desc);
            if (FAILED(hr)) return hr;
        }
        draw_info_->SetInstructionCountHint(2048);
        return draw_info_->SetPixelShader(kGatherShaderGuid);
    }

    // ID2D1Transform：输入 = 整个场区（采样可远到 reach × pull），输出 = 这一帧可能显示的范围。
    IFACEMETHODIMP MapOutputRectToInputRects(const D2D1_RECT_L*, D2D1_RECT_L* inputs,
                                             UINT32 count) const override {
        if (!inputs || count != kInputs) return E_INVALIDARG;
        const D2D1_RECT_L r{0, 0, static_cast<LONG>(constants_.e[1]), static_cast<LONG>(constants_.e[2])};
        for (UINT32 i = 0; i < kInputs; ++i) inputs[i] = r;
        return S_OK;
    }
    IFACEMETHODIMP MapInputRectsToOutputRect(const D2D1_RECT_L*, const D2D1_RECT_L*, UINT32 count,
                                             D2D1_RECT_L* output,
                                             D2D1_RECT_L* opaque) override {
        if (count != kInputs || !output || !opaque) return E_INVALIDARG;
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
    IFACEMETHODIMP_(UINT32) GetInputCount() const override { return kInputs; }

private:
    GatherEffectImpl() = default;
    ~GatherEffectImpl() {
        if (draw_info_) draw_info_->Release();
    }

    static GatherEffectImpl* FromUnknown(IUnknown* unknown) {
        return static_cast<GatherEffectImpl*>(reinterpret_cast<ID2D1EffectImpl*>(unknown));
    }

    D2D1_RECT_L OutputRect() const {
        const auto& b = constants_.out;
        return D2D1_RECT_L{static_cast<LONG>(std::floor(b[0])), static_cast<LONG>(std::floor(b[1])),
                           static_cast<LONG>(std::ceil(b[2])), static_cast<LONG>(std::ceil(b[3]))};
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
    GatherConstants constants_{};
};

bool RegisterGatherEffect(ID2D1DeviceContext* dc) {
    ID2D1Factory* factory = nullptr;
    dc->GetFactory(&factory);
    if (!factory) return false;
    ID2D1Factory1* factory1 = nullptr;
    const HRESULT qi = factory->QueryInterface(__uuidof(ID2D1Factory1),
                                               reinterpret_cast<void**>(&factory1));
    factory->Release();
    if (FAILED(qi) || !factory1) return false;
    const D2D1_PROPERTY_BINDING bindings[] = {
        {L"Constants", &GatherEffectImpl::SetConstantsBinding, &GatherEffectImpl::GetConstantsBinding},
    };
    const HRESULT hr = factory1->RegisterEffectFromString(kGatherEffectClsid, kEffectXml, bindings, 1,
                                                          &GatherEffectImpl::Create);
    factory1->Release();
    return SUCCEEDED(hr);
}

float Clamp01(float v) noexcept { return std::clamp(v, 0.0f, 1.0f); }
float Ease(float t) noexcept { return t * t * (3.0f - 2.0f * t); }

} // namespace

bool GatherAt(float t, float from, float reach, float& top0, GatherFrame& out) noexcept {
    const GatherTune& g = kGather;
    if (t < g.in) {
        const float pull = std::max(0.0f, t) / g.in;
        top0 = from + (1.0f - from) * Ease(pull) * pull;
        out = {top0, top0, 0.0f, 0.0f};
        return true;
    }
    const float since = t - g.in;
    const float k = Clamp01(since / g.run);
    if (k >= 1.0f) return false;
    const float rel = std::max(0.0f, 1.0f - since / g.release);
    out.gather = top0 * rel * rel;
    out.haze = out.gather;
    out.front = (g.peek + (1.0f - g.peek) * (1.0f - std::pow(1.0f - k, 2.4f))) * reach;
    out.ring = std::pow(1.0f - k, 1.2f) * Ease(Clamp01(since / g.ramp)) * Ease(Clamp01(since / g.ring_in));
    return true;
}

float GatherShownWithin(float a, float b, float l, float reach) noexcept {
    constexpr float kShows = 0.19f;
    auto most = [&](float dist) { return dist * a * std::exp(-dist / l) + b * std::exp(-2.0f * dist / l); };
    if (a * l / 2.718281828f + b * std::exp(-96.0f / l) < kShows) return 0.0f;
    if (most(reach) >= kShows) return reach;
    float lo = std::min(l, reach);
    if (most(lo) < kShows) return lo;
    float hi = reach;
    for (int i = 0; i < 24; ++i) {
        const float mid = (lo + hi) * 0.5f;
        if (most(mid) >= kShows) lo = mid;
        else hi = mid;
    }
    return hi;
}

ID2D1Effect* CreateGatherEffect(ID2D1DeviceContext* dc) {
    if (!dc) return nullptr;
    ID2D1Effect* effect = nullptr;
    if (FAILED(dc->CreateEffect(kGatherEffectClsid, &effect)) || !effect) {
        effect = nullptr;
        if (!RegisterGatherEffect(dc)) return nullptr;
        if (FAILED(dc->CreateEffect(kGatherEffectClsid, &effect)) || !effect) return nullptr;
    }
    return effect;
}

bool SetGatherConstants(ID2D1Effect* effect, const GatherConstants& constants) {
    if (!effect) return false;
    return SUCCEEDED(effect->SetValue(0, D2D1_PROPERTY_TYPE_BLOB,
                                      reinterpret_cast<const BYTE*>(&constants),
                                      static_cast<UINT32>(sizeof(constants))));
}

} // namespace lg::engine
