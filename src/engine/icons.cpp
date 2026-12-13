// icons.cpp —— SVG 路径解析（M L H V C S Q T A Z，含相对形式）与图标绘制。
#include "icons.h"
#include "runtime/hosted.h"
#include <wrl/client.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <vector>

namespace lg::engine {

using Microsoft::WRL::ComPtr;

namespace {

struct IconDef {
    const char* d;
    float stroke;
};

constexpr IconDef kIcons[] = {
#include "icons_data.inc"
};
static_assert(sizeof(kIcons) / sizeof(kIcons[0]) == static_cast<size_t>(Icon::Count),
              "icons_data.inc 与 lg::Icon 不一致");

struct Cache {
    ID2D1Factory* factory = nullptr;
    ComPtr<ID2D1PathGeometry> geo[static_cast<size_t>(Icon::Count)];
    bool failed[static_cast<size_t>(Icon::Count)] = {};
    ComPtr<ID2D1StrokeStyle> stroke;
};

Cache& TheCache(ID2D1Factory* factory) {
    static rt::detail::UiCache<Cache> storage;
    auto& cache = storage.Get();
    if (cache.factory != factory) {
        for (auto& g : cache.geo) g.Reset();
        for (auto& f : cache.failed) f = false;
        cache.stroke.Reset();
        cache.factory = factory;
    }
    return cache;
}

// 数字扫描在 ParsePath::Reader::Num 中手写完成（SVG 允许 "1.4-1.4"、".5.5" 的紧凑写法），
// 这里只把扫描出的片段转成浮点。
float ParseSpan(const char* start, const char* end) {
    char buf[48];
    const size_t n = std::min<size_t>(static_cast<size_t>(end - start), sizeof(buf) - 1);
    for (size_t i = 0; i < n; ++i) buf[i] = start[i];
    buf[n] = 0;
    return static_cast<float>(std::strtod(buf, nullptr));
}

class Builder {
public:
    explicit Builder(ID2D1GeometrySink* sink) : sink_(sink) {}

    void MoveTo(D2D1_POINT_2F p) {
        Close(false);
        sink_->BeginFigure(p, D2D1_FIGURE_BEGIN_FILLED);
        open_ = true;
        cur_ = start_ = p;
    }
    void LineTo(D2D1_POINT_2F p) {
        Ensure();
        sink_->AddLine(p);
        cur_ = p;
    }
    void CubicTo(D2D1_POINT_2F a, D2D1_POINT_2F b, D2D1_POINT_2F p) {
        Ensure();
        sink_->AddBezier(D2D1::BezierSegment(a, b, p));
        cur_ = p;
    }
    void QuadTo(D2D1_POINT_2F a, D2D1_POINT_2F p) {
        Ensure();
        sink_->AddQuadraticBezier(D2D1::QuadraticBezierSegment(a, p));
        cur_ = p;
    }
    void ArcTo(float rx, float ry, float rot, bool large, bool sweep, D2D1_POINT_2F p) {
        Ensure();
        if (rx <= 0.0f || ry <= 0.0f) {
            sink_->AddLine(p);
        } else {
            sink_->AddArc(D2D1::ArcSegment(p, D2D1::SizeF(rx, ry), rot,
                                           sweep ? D2D1_SWEEP_DIRECTION_CLOCKWISE
                                                 : D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE,
                                           large ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL));
        }
        cur_ = p;
    }
    void Close(bool closed) {
        if (!open_) return;
        sink_->EndFigure(closed ? D2D1_FIGURE_END_CLOSED : D2D1_FIGURE_END_OPEN);
        open_ = false;
        if (closed) cur_ = start_;
    }
    D2D1_POINT_2F Cur() const noexcept { return cur_; }

private:
    void Ensure() {
        if (!open_) {
            sink_->BeginFigure(cur_, D2D1_FIGURE_BEGIN_FILLED);
            open_ = true;
            start_ = cur_;
        }
    }
    ID2D1GeometrySink* sink_;
    bool open_ = false;
    D2D1_POINT_2F cur_{0.0f, 0.0f};
    D2D1_POINT_2F start_{0.0f, 0.0f};
};

// 解析整条路径。返回 false 表示语法错误（几何作废）。
bool ParsePath(const char* d, ID2D1GeometrySink* sink) {
    struct Reader {
        const char* p;
        void Skip() {
            while (*p && (std::isspace(static_cast<unsigned char>(*p)) || *p == ',')) ++p;
        }
        float Num() {
            Skip();
            const char* s = p;
            if (*p == '-' || *p == '+') ++p;
            bool dot = false;
            while (*p) {
                if (*p >= '0' && *p <= '9') ++p;
                else if (*p == '.' && !dot) {
                    dot = true;
                    ++p;
                } else break;
            }
            if (*p == 'e' || *p == 'E') {
                ++p;
                if (*p == '-' || *p == '+') ++p;
                while (*p >= '0' && *p <= '9') ++p;
            }
            return ParseSpan(s, p);
        }
        bool Flag() {
            Skip();
            if (*p == '0' || *p == '1') return *p++ == '1';
            return Num() != 0.0f;
        }
    } r{d};

    Builder b(sink);
    char cmd = 0;
    D2D1_POINT_2F last_ctrl{0, 0};
    char last_cmd = 0;
    int guard = 0;
    while (true) {
        r.Skip();
        if (!*r.p) break;
        if (++guard > 4000) return false;
        if (std::isalpha(static_cast<unsigned char>(*r.p))) {
            cmd = *r.p++;
        } else if (!cmd) {
            return false;
        }
        const bool rel = std::islower(static_cast<unsigned char>(cmd)) != 0;
        const D2D1_POINT_2F c = b.Cur();
        auto P = [&](float x, float y) { return rel ? D2D1::Point2F(c.x + x, c.y + y) : D2D1::Point2F(x, y); };
        switch (std::toupper(static_cast<unsigned char>(cmd))) {
        case 'M': {
            const float x = r.Num(), y = r.Num();
            b.MoveTo(P(x, y));
            cmd = rel ? 'l' : 'L';   // 后续坐标对按 L 处理
            break;
        }
        case 'L': {
            const float x = r.Num(), y = r.Num();
            b.LineTo(P(x, y));
            break;
        }
        case 'H': {
            const float x = r.Num();
            b.LineTo(D2D1::Point2F(rel ? c.x + x : x, c.y));
            break;
        }
        case 'V': {
            const float y = r.Num();
            b.LineTo(D2D1::Point2F(c.x, rel ? c.y + y : y));
            break;
        }
        case 'C': {
            const float x1 = r.Num(), y1 = r.Num(), x2 = r.Num(), y2 = r.Num(), x = r.Num(), y = r.Num();
            const D2D1_POINT_2F a = P(x1, y1), q = P(x2, y2), e = P(x, y);
            b.CubicTo(a, q, e);
            last_ctrl = q;
            break;
        }
        case 'S': {
            const float x2 = r.Num(), y2 = r.Num(), x = r.Num(), y = r.Num();
            const char lc = static_cast<char>(std::toupper(static_cast<unsigned char>(last_cmd)));
            const D2D1_POINT_2F a = (lc == 'C' || lc == 'S') ? D2D1::Point2F(2 * c.x - last_ctrl.x, 2 * c.y - last_ctrl.y) : c;
            const D2D1_POINT_2F q = P(x2, y2), e = P(x, y);
            b.CubicTo(a, q, e);
            last_ctrl = q;
            break;
        }
        case 'Q': {
            const float x1 = r.Num(), y1 = r.Num(), x = r.Num(), y = r.Num();
            const D2D1_POINT_2F a = P(x1, y1), e = P(x, y);
            b.QuadTo(a, e);
            last_ctrl = a;
            break;
        }
        case 'T': {
            const float x = r.Num(), y = r.Num();
            const char lc = static_cast<char>(std::toupper(static_cast<unsigned char>(last_cmd)));
            const D2D1_POINT_2F a = (lc == 'Q' || lc == 'T') ? D2D1::Point2F(2 * c.x - last_ctrl.x, 2 * c.y - last_ctrl.y) : c;
            const D2D1_POINT_2F e = P(x, y);
            b.QuadTo(a, e);
            last_ctrl = a;
            break;
        }
        case 'A': {
            const float rx = r.Num(), ry = r.Num(), rot = r.Num();
            const bool large = r.Flag(), sweep = r.Flag();
            const float x = r.Num(), y = r.Num();
            b.ArcTo(std::fabs(rx), std::fabs(ry), rot, large, sweep, P(x, y));
            break;
        }
        case 'Z': {
            b.Close(true);
            break;
        }
        default:
            return false;
        }
        last_cmd = cmd;
        // Z 之后没有坐标；其他命令若后面紧跟数字则重复同一命令。
        if (std::toupper(static_cast<unsigned char>(cmd)) == 'Z') {
            r.Skip();
            if (*r.p && !std::isalpha(static_cast<unsigned char>(*r.p))) return false;
        }
    }
    b.Close(false);
    return true;
}

} // namespace

ID2D1PathGeometry* IconGeometry(ID2D1Factory* factory, Icon icon) {
    const size_t i = static_cast<size_t>(icon);
    if (!factory || i == 0 || i >= static_cast<size_t>(Icon::Count) || !kIcons[i].d) return nullptr;
    Cache& cache = TheCache(factory);
    if (cache.geo[i]) return cache.geo[i].Get();
    if (cache.failed[i]) return nullptr;
    ComPtr<ID2D1PathGeometry> geo;
    ComPtr<ID2D1GeometrySink> sink;
    if (FAILED(factory->CreatePathGeometry(&geo)) || FAILED(geo->Open(&sink))) {
        cache.failed[i] = true;
        return nullptr;
    }
    sink->SetFillMode(D2D1_FILL_MODE_WINDING);
    const bool ok = ParsePath(kIcons[i].d, sink.Get());
    const HRESULT hr = sink->Close();
    if (!ok || FAILED(hr)) {
        cache.failed[i] = true;
        return nullptr;
    }
    cache.geo[i] = geo;
    return geo.Get();
}

float IconStroke(Icon icon) noexcept {
    const size_t i = static_cast<size_t>(icon);
    return i < static_cast<size_t>(Icon::Count) ? kIcons[i].stroke : 1.5f;
}

ID2D1StrokeStyle* IconStrokeStyle(ID2D1Factory* factory) {
    if (!factory) return nullptr;
    Cache& cache = TheCache(factory);
    if (!cache.stroke) {
        const D2D1_STROKE_STYLE_PROPERTIES sp = D2D1::StrokeStyleProperties(
            D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND);
        factory->CreateStrokeStyle(sp, nullptr, 0, &cache.stroke);
    }
    return cache.stroke.Get();
}

void DrawIconOn(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* brush, Icon icon, D2D1_RECT_F box, float stroke,
                bool fill) {
    if (!dc || !brush || icon == Icon::None) return;
    ComPtr<ID2D1Factory> factory;
    dc->GetFactory(&factory);
    ID2D1PathGeometry* geo = IconGeometry(factory.Get(), icon);
    if (!geo) return;
    const float w = box.right - box.left, h = box.bottom - box.top;
    const float side = std::min(w, h);
    if (side <= 0.5f) return;
    const float k = side / 24.0f;
    D2D1_MATRIX_3X2_F old{};
    dc->GetTransform(&old);
    const D2D1_MATRIX_3X2_F local = D2D1::Matrix3x2F::Scale(k, k) *
                                    D2D1::Matrix3x2F::Translation(box.left + (w - side) * 0.5f, box.top + (h - side) * 0.5f);
    dc->SetTransform(local * old);
    if (fill) dc->FillGeometry(geo, brush);
    dc->DrawGeometry(geo, brush, stroke > 0.0f ? stroke : IconStroke(icon), IconStrokeStyle(factory.Get()));
    dc->SetTransform(old);
}

} // namespace lg::engine
