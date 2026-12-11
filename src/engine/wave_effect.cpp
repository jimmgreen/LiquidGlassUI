// wave_effect.cpp —— Sweep 的波自定义效果（glass-wave-renderer.ts 的主通道，lg_wave.hlsl）。
// 结构同 gather_effect.cpp：单 DrawTransform 节点、blob 常量；六个输入（旧页 / 新页 × 锐利、近、远模糊）。
#include "engine/wave_effect.h"
#include <d2d1effectauthor.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <new>
#include "lg_wave_ps.h"   // 构建期 fxc 生成（g_lg_wave_ps）

namespace lg::engine {
namespace {

// {7B21C9E4-5A3D-4F86-A0D2-93E1B4C7F615}
constexpr CLSID kWaveEffectClsid{0x7b21c9e4, 0x5a3d, 0x4f86, {0xa0, 0xd2, 0x93, 0xe1, 0xb4, 0xc7, 0xf6, 0x15}};
// {C4E6A812-0B9F-4D37-8E5A-2F71D3B90C48}
constexpr GUID kWaveShaderGuid{0xc4e6a812, 0x0b9f, 0x4d37, {0x8e, 0x5a, 0x2f, 0x71, 0xd3, 0xb9, 0x0c, 0x48}};

constexpr UINT32 kInputs = 6;

constexpr wchar_t kEffectXml[] =
    L"<?xml version='1.0'?>"
    L"<Effect>"
    L"<Property name='DisplayName' type='string' value='Liquid Glass Wave'/>"
    L"<Property name='Author' type='string' value='LiquidGlassUI'/>"
    L"<Property name='Category' type='string' value='Stylize'/>"
    L"<Property name='Description' type='string' value='Sweep wave (distortion waves)'/>"
    L"<Inputs>"
    L"<Input name='C0'/>"
    L"<Input name='C1'/>"
    L"<Input name='C2'/>"
    L"<Input name='R0'/>"
    L"<Input name='R1'/>"
    L"<Input name='R2'/>"
    L"</Inputs>"
    L"<Property name='Constants' type='blob'>"
    L"<Property name='DisplayName' type='string' value='Constants'/>"
    L"</Property>"
    L"</Effect>";

class WaveEffectImpl final : public ID2D1EffectImpl, public ID2D1DrawTransform {
public:
    static HRESULT CALLBACK Create(IUnknown** out) {
        if (!out) return E_POINTER;
        auto* impl = new (std::nothrow) WaveEffectImpl();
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
        HRESULT hr = context->LoadPixelShader(kWaveShaderGuid, g_lg_wave_ps,
                                              static_cast<UINT32>(sizeof(g_lg_wave_ps)));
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
        return draw_info_->SetPixelShader(kWaveShaderGuid);
    }

    // ID2D1Transform：输入 = 整个宿主区域，输出 = 宿主区域（out）。
    IFACEMETHODIMP MapOutputRectToInputRects(const D2D1_RECT_L*, D2D1_RECT_L* inputs,
                                             UINT32 count) const override {
        if (!inputs || count != kInputs) return E_INVALIDARG;
        const D2D1_RECT_L r{0, 0, static_cast<LONG>(constants_.flip[2]), static_cast<LONG>(constants_.flip[3])};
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
    WaveEffectImpl() = default;
    ~WaveEffectImpl() {
        if (draw_info_) draw_info_->Release();
    }

    static WaveEffectImpl* FromUnknown(IUnknown* unknown) {
        return static_cast<WaveEffectImpl*>(reinterpret_cast<ID2D1EffectImpl*>(unknown));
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
    WaveConstants constants_{};
};

bool RegisterWaveEffect(ID2D1DeviceContext* dc) {
    ID2D1Factory* factory = nullptr;
    dc->GetFactory(&factory);
    if (!factory) return false;
    ID2D1Factory1* factory1 = nullptr;
    const HRESULT qi = factory->QueryInterface(__uuidof(ID2D1Factory1),
                                               reinterpret_cast<void**>(&factory1));
    factory->Release();
    if (FAILED(qi) || !factory1) return false;
    const D2D1_PROPERTY_BINDING bindings[] = {
        {L"Constants", &WaveEffectImpl::SetConstantsBinding, &WaveEffectImpl::GetConstantsBinding},
    };
    const HRESULT hr = factory1->RegisterEffectFromString(kWaveEffectClsid, kEffectXml, bindings, 1,
                                                          &WaveEffectImpl::Create);
    factory1->Release();
    return SUCCEEDED(hr);
}

} // namespace

ID2D1Effect* CreateWaveEffect(ID2D1DeviceContext* dc) {
    if (!dc) return nullptr;
    ID2D1Effect* effect = nullptr;
    if (FAILED(dc->CreateEffect(kWaveEffectClsid, &effect)) || !effect) {
        effect = nullptr;
        if (!RegisterWaveEffect(dc)) return nullptr;
        if (FAILED(dc->CreateEffect(kWaveEffectClsid, &effect)) || !effect) return nullptr;
    }
    return effect;
}

bool SetWaveConstants(ID2D1Effect* effect, const WaveConstants& constants) {
    if (!effect) return false;
    return SUCCEEDED(effect->SetValue(0, D2D1_PROPERTY_TYPE_BLOB,
                                      reinterpret_cast<const BYTE*>(&constants),
                                      static_cast<UINT32>(sizeof(constants))));
}

} // namespace lg::engine
