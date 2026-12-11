// glass_effect.cpp —— 液态玻璃自定义效果实现。结构参照 LUMEN shader_effect.cpp，
// 输入/输出矩形映射参照 D:\pulse liquid_glass_effect.cpp。
#include "engine/glass_effect.h"
#include <d2d1effectauthor.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <new>
#include "lg_glass_ps.h"   // 构建期 fxc 生成（g_lg_glass_ps）

namespace lg::engine {
namespace {

// {B7A3E0C4-6F21-4D9B-8E57-3C1A9D24F6B1}
constexpr CLSID kGlassEffectClsid{0xb7a3e0c4, 0x6f21, 0x4d9b, {0x8e, 0x57, 0x3c, 0x1a, 0x9d, 0x24, 0xf6, 0xb1}};
// {5D90C2A8-1B7E-4F36-A4C9-82E6F0B13D57}
constexpr GUID kGlassShaderGuid{0x5d90c2a8, 0x1b7e, 0x4f36, {0xa4, 0xc9, 0x82, 0xe6, 0xf0, 0xb1, 0x3d, 0x57}};

constexpr LONG kMaxInputHalo = 384;   // 折射采样外扩上限（像素）

constexpr wchar_t kEffectXml[] =
    L"<?xml version='1.0'?>"
    L"<Effect>"
    L"<Property name='DisplayName' type='string' value='Liquid Glass'/>"
    L"<Property name='Author' type='string' value='LiquidGlassUI'/>"
    L"<Property name='Category' type='string' value='Stylize'/>"
    L"<Property name='Description' type='string' value='Liquid glass: Pulse optics, Studio, and liquid-glass kit lighting'/>"
    L"<Inputs>"
    L"<Input name='Sharp'/>"
    L"<Input name='Frost'/>"
    L"</Inputs>"
    L"<Property name='Constants' type='blob'>"
    L"<Property name='DisplayName' type='string' value='Constants'/>"
    L"</Property>"
    L"</Effect>";

class GlassEffectImpl final : public ID2D1EffectImpl, public ID2D1DrawTransform {
public:
    static HRESULT CALLBACK Create(IUnknown** out) {
        if (!out) return E_POINTER;
        auto* impl = new (std::nothrow) GlassEffectImpl();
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
        HRESULT hr = context->LoadPixelShader(kGlassShaderGuid, g_lg_glass_ps,
                                              static_cast<UINT32>(sizeof(g_lg_glass_ps)));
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
        HRESULT hr = draw_info_->SetInputDescription(0, desc);
        if (FAILED(hr)) return hr;
        hr = draw_info_->SetInputDescription(1, desc);
        if (FAILED(hr)) return hr;
        draw_info_->SetInstructionCountHint(1024);
        return draw_info_->SetPixelShader(kGlassShaderGuid);
    }

    // ID2D1Transform：输入区 = 输出区按折射位移外扩（有上限），输出区 = 玻璃外接矩形。
    IFACEMETHODIMP MapOutputRectToInputRects(const D2D1_RECT_L* output, D2D1_RECT_L* inputs,
                                             UINT32 count) const override {
        if (!output || !inputs || count != 2) return E_INVALIDARG;
        // 宿主算好的采样外扩（Pulse：Snell 最大位移 × 色散；Kit：弯折 + 色散 + 放大），有上限。
        const LONG pad = std::clamp<LONG>(static_cast<LONG>(std::ceil(std::fabs(constants_.engine[1]))) + 2L,
                                          4L, kMaxInputHalo);
        const D2D1_RECT_L r{output->left - pad, output->top - pad, output->right + pad,
                            output->bottom + pad};
        inputs[0] = r;
        inputs[1] = r;
        return S_OK;
    }
    IFACEMETHODIMP MapInputRectsToOutputRect(const D2D1_RECT_L*, const D2D1_RECT_L*, UINT32 count,
                                             D2D1_RECT_L* output,
                                             D2D1_RECT_L* opaque) override {
        if (count != 2 || !output || !opaque) return E_INVALIDARG;
        *output = OutputRect();
        *opaque = D2D1_RECT_L{0, 0, 0, 0};   // 边缘抗锯齿 + 内部可能直通：没有保证不透明的区域
        return S_OK;
    }
    IFACEMETHODIMP MapInvalidRect(UINT32, D2D1_RECT_L, D2D1_RECT_L* invalid) const override {
        if (!invalid) return E_INVALIDARG;
        *invalid = OutputRect();
        return S_OK;
    }

    // ID2D1TransformNode
    IFACEMETHODIMP_(UINT32) GetInputCount() const override { return 2; }

private:
    GlassEffectImpl() = default;
    ~GlassEffectImpl() {
        if (draw_info_) draw_info_->Release();
    }

    static GlassEffectImpl* FromUnknown(IUnknown* unknown) {
        return static_cast<GlassEffectImpl*>(reinterpret_cast<ID2D1EffectImpl*>(unknown));
    }

    D2D1_RECT_L OutputRect() const {
        const auto& b = constants_.bounds;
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
    GlassConstants constants_{};
};

bool RegisterGlassEffect(ID2D1DeviceContext* dc) {
    ID2D1Factory* factory = nullptr;
    dc->GetFactory(&factory);
    if (!factory) return false;
    ID2D1Factory1* factory1 = nullptr;
    const HRESULT qi = factory->QueryInterface(__uuidof(ID2D1Factory1),
                                               reinterpret_cast<void**>(&factory1));
    factory->Release();
    if (FAILED(qi) || !factory1) return false;
    const D2D1_PROPERTY_BINDING bindings[] = {
        {L"Constants", &GlassEffectImpl::SetConstantsBinding, &GlassEffectImpl::GetConstantsBinding},
    };
    const HRESULT hr = factory1->RegisterEffectFromString(kGlassEffectClsid, kEffectXml, bindings, 1,
                                                          &GlassEffectImpl::Create);
    factory1->Release();
    return SUCCEEDED(hr);
}

} // namespace

ID2D1Effect* CreateGlassEffect(ID2D1DeviceContext* dc) {
    if (!dc) return nullptr;
    ID2D1Effect* effect = nullptr;
    if (FAILED(dc->CreateEffect(kGlassEffectClsid, &effect)) || !effect) {
        effect = nullptr;
        if (!RegisterGlassEffect(dc)) return nullptr;
        if (FAILED(dc->CreateEffect(kGlassEffectClsid, &effect)) || !effect) return nullptr;
    }
    return effect;
}

bool SetGlassConstants(ID2D1Effect* effect, const GlassConstants& constants) {
    if (!effect) return false;
    return SUCCEEDED(effect->SetValue(0, D2D1_PROPERTY_TYPE_BLOB,
                                      reinterpret_cast<const BYTE*>(&constants),
                                      static_cast<UINT32>(sizeof(constants))));
}

} // namespace lg::engine
