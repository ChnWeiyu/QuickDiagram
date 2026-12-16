#include "renderer.h"

#include <algorithm>
#include <cmath>

namespace {
constexpr float StrokeWidth = 1.7f;
constexpr float BoxTextPad = 4.0f;
constexpr float LabelPadX = 4.0f;
constexpr float LabelPadY = 2.0f;
constexpr float LabelGap = 4.0f;
constexpr float ArrowLength = 8.0f;
constexpr float ArrowHalfWidthRatio = 0.42f;

Gdiplus::Font makeDocumentFont() {
    Gdiplus::FontFamily yaHei(L"Microsoft YaHei");
    if (yaHei.GetLastStatus() == Gdiplus::Ok && yaHei.IsAvailable()) {
        return Gdiplus::Font(L"Microsoft YaHei", FontSize, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    }
    return Gdiplus::Font(Gdiplus::FontFamily::GenericSansSerif(), FontSize,
                         Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
}

void fillArrow(Gdiplus::Graphics& g, const Gdiplus::Brush& brush,
               float tipX, float tipY, float dirX, float dirY,
               float length, float halfWidth) {
    const float baseX = tipX - dirX * length;
    const float baseY = tipY - dirY * length;
    const float perpX = -dirY;
    const float perpY = dirX;
    Gdiplus::PointF points[3] = {
        Gdiplus::PointF(tipX, tipY),
        Gdiplus::PointF(baseX + perpX * halfWidth, baseY + perpY * halfWidth),
        Gdiplus::PointF(baseX - perpX * halfWidth, baseY - perpY * halfWidth)
    };
    g.FillPolygon(&brush, points, 3);
}

// When the author indents a line, center the whole block with a shared
// left edge. Ordinary captions keep their per-line centering.
bool hasIndent(const std::wstring& text) {
    bool start = true;
    for (wchar_t c : text) {
        if (start && (c == L' ' || c == L'\t' || c == L'\u3000')) return true;
        start = c == L'\r' || c == L'\n';
    }
    return false;
}
} // namespace

Renderer::Renderer() : font(makeDocumentFont()) {
    using namespace Gdiplus;
    metrics.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    const float tabWidth = 2 * FontSize;
    for (auto* format : {&textFormat, &indentFormat, &labelFormat}) {
        // Counting trailing spaces also gives line breaks width in GDI+.
        format->SetFormatFlags(StringFormatFlagsNoClip);
        format->SetTabStops(0, 1, &tabWidth);
        format->SetTrimming(StringTrimmingNone);
        format->SetLineAlignment(StringAlignmentCenter);
        format->SetAlignment(StringAlignmentCenter);
    }
    indentFormat.SetAlignment(StringAlignmentNear);
    labelFormat.SetFormatFlags(labelFormat.GetFormatFlags() | StringFormatFlagsNoWrap);
}

Gdiplus::RectF LineLabel::bounds() const {
    const float c=std::abs(axis.x), s=std::abs(axis.y);
    const float w=c*local.Width+s*local.Height, h=s*local.Width+c*local.Height;
    return {center.x-w/2,center.y-h/2,w,h};
}

bool LineLabel::contains(Point p) const {
    const float x=p.x-center.x, y=p.y-center.y;
    return local.Contains(x*axis.x+y*axis.y, y*axis.x-x*axis.y);
}

Point LineLabel::direction(Point a, Point b) {
    // Read left to right (top to bottom for verticals) whichever end was drawn first.
    if (a.x>b.x || (a.x==b.x && a.y>b.y)) std::swap(a,b);
    const float dx=b.x-a.x, dy=b.y-a.y, length=std::hypot(dx,dy);
    return length>0 ? Point{dx/length,dy/length} : Point{1,0};
}

LineLabel Renderer::lineLabel(Point a, Point b, const std::wstring& text) const {
    LineLabel label;
    label.center = {(a.x+b.x)/2,(a.y+b.y)/2};
    Gdiplus::RectF size{};
    if (text.empty() || metrics.MeasureString(text.c_str(), int(text.size()), &font,
            Gdiplus::PointF(0,0), &labelFormat, &size) != Gdiplus::Ok)
        return label;
    label.axis=LineLabel::direction(a,b);
    const float w = size.Width + 2*LabelPadX, h = size.Height + 2*LabelPadY;
    // Offset along the upward normal, keeping the entire block clear of the line.
    const float offset=h/2+LabelGap;
    label.center.x+=label.axis.y*offset;
    label.center.y-=label.axis.x*offset;
    label.local={-w/2,-h/2,w,h};
    return label;
}

DiagramLayout Renderer::layout(const Document& doc) const {
    DiagramLayout result{doc.boxes,{},{}};
    result.lines.reserve(doc.lines.size());
    bool first = true;
    auto include = [&](float x, float y) {
        auto& r = result.bounds;
        if (first) {
            r = {x,y,0,0};
            first = false;
            return;
        }
        const float right = std::max(r.GetRight(),x), bottom = std::max(r.GetBottom(),y);
        r.X = std::min(r.X,x);
        r.Y = std::min(r.Y,y);
        r.Width = right-r.X;
        r.Height = bottom-r.Y;
    };
    for (const auto& box : doc.boxes) {
        include(box.x,box.y);
        include(box.x+box.w,box.y+box.h);
    }
    for (const auto& line : doc.lines) {
        Point a=doc.resolve(line.a), b=doc.resolve(line.b);
        include(a.x,a.y);
        include(b.x,b.y);
        auto label = lineLabel(a,b,line.text);
        if (!line.text.empty()) {
            auto bounds=label.bounds();
            include(bounds.X,bounds.Y);
            include(bounds.GetRight(),bounds.GetBottom());
        }
        result.lines.push_back({line,a,b,label});
    }
    return result;
}

void Renderer::drawBoxText(Gdiplus::Graphics& g, const Box& box, const Gdiplus::Brush& brush) const {
    using namespace Gdiplus;
    RectF area(box.x+BoxTextPad,box.y,std::max(1.f,box.w-2*BoxTextPad),box.h);
    const auto& text = box.text;
    const int count = int(text.size());
    // Native word wrapping consumes the original UTF-16 buffer, including spaces.
    const bool indent = hasIndent(text);
    const auto& format = indent ? indentFormat : textFormat;
    if (indent) {
        RectF size{};
        if (metrics.MeasureString(text.c_str(),count,&font,area,&format,&size)==Ok)
            area.X += std::max(0.f,(area.Width-size.Width)/2);
    }
    auto saved=g.Save();
    g.SetClip(RectF(box.x,box.y,box.w,box.h),CombineModeIntersect);
    g.DrawString(text.c_str(),count,&font,area,&format,&brush);
    g.Restore(saved);
}

void Renderer::drawDocument(Gdiplus::Graphics& g, const DiagramLayout& layout, View view,
                            int editingId) const {
    using namespace Gdiplus;
    if (!(view.scale>0) || !std::isfinite(view.scale) ||
        !std::isfinite(view.dx) || !std::isfinite(view.dy)) return;
    const GraphicsState state=g.Save();
    Matrix transform(view.scale,0,0,view.scale,view.dx,view.dy);
    g.SetTransform(&transform);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);

    const Color inkColor(35,52,75);
    SolidBrush white(Color(255,255,255)), ink(inkColor);
    Pen boxPen(inkColor,StrokeWidth), linePen(inkColor,StrokeWidth);
    linePen.SetLineJoin(LineJoinRound);
    linePen.SetStartCap(LineCapRound);
    linePen.SetEndCap(LineCapRound);
    linePen.SetDashCap(DashCapFlat);

    for (const auto& box : layout.boxes) {
        RectF rect(box.x,box.y,box.w,box.h);
        g.FillRectangle(&white,rect);
        g.DrawRectangle(&boxPen,rect);
        if (box.id!=editingId && !box.text.empty()) drawBoxText(g,box,ink);
    }
    for (const auto& item : layout.lines) {
        const auto& line=item.line;
        auto a=item.a, b=item.b;
        linePen.SetDashStyle(line.dashed ? DashStyleDash : DashStyleSolid);
        g.DrawLine(&linePen,a.x,a.y,b.x,b.y);
        if (!line.arrowA && !line.arrowB) continue;
        float dx=b.x-a.x, dy=b.y-a.y;
        float length=std::hypot(dx,dy);
        if (length<=0.0001f) continue;
        float arrow=std::min(ArrowLength,length*(line.arrowA && line.arrowB ? 0.45f : 0.9f));
        float half=arrow*ArrowHalfWidthRatio;
        if (line.arrowB) fillArrow(g,ink,b.x,b.y,dx/length,dy/length,arrow,half);
        if (line.arrowA) fillArrow(g,ink,a.x,a.y,-dx/length,-dy/length,arrow,half);
    }
    // Paint labels last so other connectors cannot cross their text.
    for (const auto& item : layout.lines) {
        const auto& line=item.line;
        const auto& label=item.label;
        if (line.id==editingId || line.text.empty() || label.local.IsEmptyArea()) continue;
        const auto saved=g.Save();
        const auto u=label.axis;
        Matrix placement(u.x,u.y,-u.y,u.x,label.center.x,label.center.y);
        g.MultiplyTransform(&placement);
        g.FillRectangle(&white,label.local);
        // A point origin leaves labels unwrapped. Reuse the measured block width.
        bool indent=hasIndent(line.text);
        PointF origin(indent ? label.local.X+LabelPadX : 0.f,0.f);
        g.DrawString(line.text.c_str(),int(line.text.size()),&font,origin,
                     indent ? &indentFormat : &labelFormat,&ink);
        g.Restore(saved);
    }
    g.Restore(state);
}
