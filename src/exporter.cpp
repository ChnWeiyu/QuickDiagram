#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "exporter.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <cwchar>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

constexpr float StrokeWidth = 1.7f;
constexpr float BoxTextPad = 4.0f;
constexpr float LabelPadX = 4.0f;
constexpr float LabelPadY = 2.0f;
constexpr float ArrowLength = 8.0f;
constexpr float ArrowHalfWidthRatio = 0.42f;
constexpr double ExportMargin = 24.0;
constexpr int MaxExportSide = 16384;
constexpr long long MaxExportPixels = 64LL * 1024LL * 1024LL;

Gdiplus::Font makeDocumentFont() {
    Gdiplus::FontFamily yaHei(L"Microsoft YaHei");
    if (yaHei.GetLastStatus() == Gdiplus::Ok && yaHei.IsAvailable()) {
        return Gdiplus::Font(L"Microsoft YaHei", FontSize, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    }
    return Gdiplus::Font(Gdiplus::FontFamily::GenericSansSerif(), FontSize,
                         Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
}

Gdiplus::RectF measureLine(Gdiplus::Graphics& g, const Gdiplus::Font& font,
                           const std::wstring& text) {
    if (text.empty()) return Gdiplus::RectF(0.0f, 0.0f, 0.0f, 0.0f);
    Gdiplus::StringFormat format(Gdiplus::StringFormat::GenericTypographic());
    format.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap | Gdiplus::StringFormatFlagsNoClip);
    format.SetAlignment(Gdiplus::StringAlignmentNear);
    format.SetLineAlignment(Gdiplus::StringAlignmentNear);
    Gdiplus::RectF bounds(0.0f, 0.0f, 0.0f, 0.0f);
    if (g.MeasureString(text.c_str(), static_cast<INT>(text.size()), &font,
                        Gdiplus::PointF(0.0f, 0.0f), &format, &bounds) != Gdiplus::Ok) {
        return Gdiplus::RectF(0.0f, 0.0f, 0.0f, 0.0f);
    }
    return bounds;
}

void drawTextLine(Gdiplus::Graphics& g, const Gdiplus::Font& font, const Gdiplus::Brush& brush,
                  const std::wstring& text, float x, float y) {
    if (text.empty()) return;
    Gdiplus::StringFormat format(Gdiplus::StringFormat::GenericTypographic());
    format.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap | Gdiplus::StringFormatFlagsNoClip);
    format.SetAlignment(Gdiplus::StringAlignmentNear);
    format.SetLineAlignment(Gdiplus::StringAlignmentNear);
    g.DrawString(text.c_str(), static_cast<INT>(text.size()), &font,
                 Gdiplus::PointF(x, y), &format, &brush);
}

std::vector<std::wstring> splitTextLines(const std::wstring& text) {
    std::vector<std::wstring> lines;
    std::wstring current;
    for (size_t i = 0; i < text.size(); ++i) {
        const wchar_t ch = text[i];
        if (ch == L'\r' || ch == L'\n') {
            if (ch == L'\r' && i + 1 < text.size() && text[i + 1] == L'\n') ++i;
            lines.push_back(current);
            current.clear();
        } else {
            current.push_back(ch);
        }
    }
    lines.push_back(current);
    return lines;
}

bool isSpaceChar(wchar_t ch) {
    return ch == L' ' || ch == L'\t' || ch == 0x3000;
}

bool isCjkChar(wchar_t ch) {
    return (ch >= 0x2E80 && ch <= 0x9FFF) ||
           (ch >= 0xAC00 && ch <= 0xD7AF) ||
           (ch >= 0xF900 && ch <= 0xFAFF) ||
           (ch >= 0xFE30 && ch <= 0xFE4F) ||
           (ch >= 0xFF00 && ch <= 0xFFEF) ||
           (ch >= 0xD800 && ch <= 0xDFFF);
}

struct TextToken {
    std::wstring text;
    bool isSpace;
};

std::vector<TextToken> tokenizeText(const std::wstring& paragraph) {
    std::vector<TextToken> tokens;
    size_t i = 0;
    while (i < paragraph.size()) {
        const wchar_t ch = paragraph[i];
        if (isSpaceChar(ch)) {
            while (i < paragraph.size() && isSpaceChar(paragraph[i])) ++i;
            tokens.push_back(TextToken{L" ", true});
            continue;
        }
        if (isCjkChar(ch)) {
            std::wstring unit(1, ch);
            ++i;
            if (ch >= 0xD800 && ch <= 0xDBFF && i < paragraph.size() &&
                paragraph[i] >= 0xDC00 && paragraph[i] <= 0xDFFF) {
                unit.push_back(paragraph[i]);
                ++i;
            }
            tokens.push_back(TextToken{std::move(unit), false});
            continue;
        }
        std::wstring word;
        while (i < paragraph.size() && !isSpaceChar(paragraph[i]) &&
               !isCjkChar(paragraph[i])) {
            word.push_back(paragraph[i]);
            ++i;
        }
        tokens.push_back(TextToken{std::move(word), false});
    }
    return tokens;
}

void wrapParagraph(Gdiplus::Graphics& measureG, const Gdiplus::Font& font,
                   const std::wstring& paragraph, float maxWidth,
                   std::vector<std::wstring>& out) {
    const float limit = std::max(maxWidth, 1.0f);
    const std::vector<TextToken> tokens = tokenizeText(paragraph);
    const size_t lineStart = out.size();
    std::wstring current;
    bool pendingSpace = false;

    auto fits = [&](const std::wstring& text) -> bool {
        return measureLine(measureG, font, text).Width <= limit + 0.01f;
    };

    for (const TextToken& token : tokens) {
        if (token.isSpace) {
            if (!current.empty()) pendingSpace = true;
            continue;
        }
        if (!current.empty()) {
            std::wstring candidate = current;
            if (pendingSpace) candidate.push_back(L' ');
            candidate += token.text;
            if (fits(candidate)) {
                current.swap(candidate);
                pendingSpace = false;
                continue;
            }
            out.push_back(current);
            current.clear();
            pendingSpace = false;
        }
        if (fits(token.text)) {
            current = token.text;
            continue;
        }
        for (size_t j = 0; j < token.text.size();) {
            size_t unitLength = 1;
            if (token.text[j] >= 0xD800 && token.text[j] <= 0xDBFF &&
                j + 1 < token.text.size() &&
                token.text[j + 1] >= 0xDC00 && token.text[j + 1] <= 0xDFFF) {
                unitLength = 2;
            }
            const std::wstring unit = token.text.substr(j, unitLength);
            j += unitLength;
            if (current.empty()) {
                current = unit;
            } else {
                std::wstring candidate = current + unit;
                if (fits(candidate)) {
                    current.swap(candidate);
                } else {
                    out.push_back(current);
                    current = unit;
                }
            }
        }
    }

    if (!current.empty() || out.size() == lineStart) {
        out.push_back(current);
    }
}

std::vector<std::wstring> wrapText(Gdiplus::Graphics& measureG, const Gdiplus::Font& font,
                                   const std::wstring& text, float maxWidth) {
    std::vector<std::wstring> lines;
    const std::vector<std::wstring> paragraphs = splitTextLines(text);
    for (const std::wstring& paragraph : paragraphs) {
        wrapParagraph(measureG, font, paragraph, maxWidth, lines);
    }
    return lines;
}

Gdiplus::RectF normalizedBoxRect(const Box& box) {
    const float x0 = std::min(box.x, box.x + box.w);
    const float y0 = std::min(box.y, box.y + box.h);
    const float x1 = std::max(box.x, box.x + box.w);
    const float y1 = std::max(box.y, box.y + box.h);
    return Gdiplus::RectF(x0, y0, x1 - x0, y1 - y0);
}

void drawBoxText(Gdiplus::Graphics& g, Gdiplus::Graphics& measureG,
                 const Gdiplus::Font& font, const Gdiplus::Brush& brush,
                 const std::wstring& text, const Gdiplus::RectF& rect) {
    if (text.empty() || !(rect.Width > 0.0f) || !(rect.Height > 0.0f)) return;

    const float wrapWidth = std::max(1.0f, rect.Width - 2.0f * BoxTextPad);
    const std::vector<std::wstring> lines = wrapText(measureG, font, text, wrapWidth);
    if (lines.empty()) return;

    float lineHeight = font.GetHeight(&measureG);
    if (!(lineHeight > 0.0f) || !std::isfinite(lineHeight)) {
        lineHeight = FontSize * 1.3f;
    }
    const float totalHeight = static_cast<float>(lines.size()) * lineHeight;
    const float top = rect.Y + (rect.Height - totalHeight) * 0.5f;

    const Gdiplus::GraphicsState state = g.Save();
    if (state == 0) return;
    g.SetClip(rect, Gdiplus::CombineModeIntersect);

    for (size_t i = 0; i < lines.size(); ++i) {
        if (lines[i].empty()) continue;
        const Gdiplus::RectF size = measureLine(measureG, font, lines[i]);
        const float x = rect.X + (rect.Width - size.Width) * 0.5f;
        const float y = top + static_cast<float>(i) * lineHeight +
                        (lineHeight - size.Height) * 0.5f;
        drawTextLine(g, font, brush, lines[i], x, y);
    }

    g.Restore(state);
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

struct LabelLayout {
    std::vector<std::wstring> lines;
    float lineHeight = 0.0f;
    Gdiplus::RectF rect{0.0f, 0.0f, 0.0f, 0.0f};
};

LabelLayout layoutLineLabel(const Document& doc, const Line& line,
                            const Gdiplus::Font& font, Gdiplus::Graphics& measureG) {
    LabelLayout layout;
    const Point a = doc.resolve(line.a);
    const Point b = doc.resolve(line.b);
    const float midX = (a.x + b.x) * 0.5f;
    const float midY = (a.y + b.y) * 0.5f;
    layout.rect = Gdiplus::RectF(midX, midY, 0.0f, 0.0f);
    if (line.text.empty()) return layout;

    layout.lines = splitTextLines(line.text);
    layout.lineHeight = font.GetHeight(&measureG);
    if (!(layout.lineHeight > 0.0f) || !std::isfinite(layout.lineHeight)) {
        layout.lineHeight = FontSize * 1.3f;
    }

    float maxWidth = 0.0f;
    for (const std::wstring& text : layout.lines) {
        const Gdiplus::RectF size = measureLine(measureG, font, text);
        maxWidth = std::max(maxWidth, size.Width);
    }
    const float width = maxWidth + 2.0f * LabelPadX;
    const float height = static_cast<float>(layout.lines.size()) * layout.lineHeight +
                         2.0f * LabelPadY;
    layout.rect = Gdiplus::RectF(midX - width * 0.5f, midY - height * 0.5f,
                                 width, height);
    return layout;
}

bool findPngEncoder(CLSID& clsid) {
    UINT count = 0;
    UINT size = 0;
    if (Gdiplus::GetImageEncodersSize(&count, &size) != Gdiplus::Ok ||
        count == 0 || size == 0) {
        return false;
    }
    std::vector<BYTE> storage(size);
    Gdiplus::ImageCodecInfo* codecs =
        reinterpret_cast<Gdiplus::ImageCodecInfo*>(storage.data());
    if (Gdiplus::GetImageEncoders(count, size, codecs) != Gdiplus::Ok) {
        return false;
    }
    for (UINT i = 0; i < count; ++i) {
        if (codecs[i].MimeType != nullptr &&
            std::wcscmp(codecs[i].MimeType, L"image/png") == 0) {
            clsid = codecs[i].Clsid;
            return true;
        }
    }
    return false;
}

std::unique_ptr<Gdiplus::Bitmap> renderExportBitmap(const Document& doc,
                                                    int& width, int& height) {
    const Gdiplus::RectF bounds = contentBounds(doc);
    if (!std::isfinite(bounds.X) || !std::isfinite(bounds.Y) ||
        !std::isfinite(bounds.Width) || !std::isfinite(bounds.Height) ||
        bounds.Width < 0.0f || bounds.Height < 0.0f) {
        return nullptr;
    }

    // Keep normal sketches at 1:1. Fit the entire drawing into the bitmap
    // budget for large diagrams, leaving the margin in output pixels.
    auto side = [](float extent, double scale) {
        return std::ceil(extent * scale) + 2 * ExportMargin;
    };
    auto fits = [&](double scale) {
        double w = side(bounds.Width, scale), h = side(bounds.Height, scale);
        return w <= MaxExportSide && h <= MaxExportSide && w*h <= MaxExportPixels;
    };
    double scale = 1;
    if (!fits(scale)) {
        double lo = 0, hi = 1;
        for (int i=0; i<36; ++i) {
            double mid = (lo + hi) * .5;
            if (fits(mid)) lo = mid;
            else hi = mid;
        }
        scale = lo;
    }
    const int w = static_cast<int>(side(bounds.Width, scale));
    const int h = static_cast<int>(side(bounds.Height, scale));

    std::unique_ptr<Gdiplus::Bitmap> bitmap =
        std::make_unique<Gdiplus::Bitmap>(w, h, PixelFormat24bppRGB);
    if (!bitmap || bitmap->GetLastStatus() != Gdiplus::Ok) return nullptr;

    const float offsetX =
        static_cast<float>(ExportMargin - scale * bounds.X);
    const float offsetY =
        static_cast<float>(ExportMargin - scale * bounds.Y);
    if (!std::isfinite(offsetX) || !std::isfinite(offsetY)) return nullptr;

    {
        Gdiplus::Graphics g(bitmap.get());
        if (g.GetLastStatus() != Gdiplus::Ok) return nullptr;
        if (g.Clear(Gdiplus::Color(255, 255, 255, 255)) != Gdiplus::Ok) {
            return nullptr;
        }
        View view;
        view.scale = static_cast<float>(scale);
        view.dx = offsetX;
        view.dy = offsetY;
        drawDocument(g, doc, view, 0);
        g.Flush(Gdiplus::FlushIntentionSync);
        if (g.GetLastStatus() != Gdiplus::Ok) return nullptr;
    }

    width = w;
    height = h;
    return bitmap;
}

} // namespace

Gdiplus::RectF labelRect(const Document& doc, const Line& line) {
    Gdiplus::Bitmap measureBitmap(1, 1, PixelFormat32bppARGB);
    if (measureBitmap.GetLastStatus() != Gdiplus::Ok) {
        const Point a = doc.resolve(line.a);
        const Point b = doc.resolve(line.b);
        return Gdiplus::RectF((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f, 0.0f, 0.0f);
    }
    Gdiplus::Graphics measureG(&measureBitmap);
    if (measureG.GetLastStatus() != Gdiplus::Ok) {
        const Point a = doc.resolve(line.a);
        const Point b = doc.resolve(line.b);
        return Gdiplus::RectF((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f, 0.0f, 0.0f);
    }
    measureG.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    measureG.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
    Gdiplus::Font font = makeDocumentFont();
    return layoutLineLabel(doc, line, font, measureG).rect;
}

Gdiplus::RectF contentBounds(const Document& doc) {
    bool any = false;
    float minX = 0.0f;
    float minY = 0.0f;
    float maxX = 0.0f;
    float maxY = 0.0f;

    auto includePoint = [&](float x, float y) {
        if (!any) {
            minX = maxX = x;
            minY = maxY = y;
            any = true;
            return;
        }
        minX = std::min(minX, x);
        minY = std::min(minY, y);
        maxX = std::max(maxX, x);
        maxY = std::max(maxY, y);
    };

    for (const Box& box : doc.boxes) {
        const Gdiplus::RectF rect = normalizedBoxRect(box);
        includePoint(rect.X, rect.Y);
        includePoint(rect.X + rect.Width, rect.Y + rect.Height);
    }
    for (const Line& line : doc.lines) {
        const Point a = doc.resolve(line.a);
        const Point b = doc.resolve(line.b);
        includePoint(a.x, a.y);
        includePoint(b.x, b.y);
        if (!line.text.empty()) {
            const Gdiplus::RectF rect = labelRect(doc, line);
            includePoint(rect.X, rect.Y);
            includePoint(rect.X + rect.Width, rect.Y + rect.Height);
        }
    }

    if (!any) return Gdiplus::RectF(0.0f, 0.0f, 0.0f, 0.0f);
    return Gdiplus::RectF(minX, minY, maxX - minX, maxY - minY);
}

void drawDocument(Gdiplus::Graphics& g, const Document& doc, View view, int editingId) {
    if (!std::isfinite(view.scale) || !(view.scale > 0.0f) ||
        !std::isfinite(view.dx) || !std::isfinite(view.dy)) {
        return;
    }

    const Gdiplus::GraphicsState state = g.Save();
    if (state == 0) return;

    Gdiplus::Matrix transform(view.scale, 0.0f, 0.0f, view.scale, view.dx, view.dy);
    if (transform.GetLastStatus() == Gdiplus::Ok &&
        g.SetTransform(&transform) == Gdiplus::Ok) {
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);

        const Gdiplus::Color inkColor(255, 35, 52, 75);
        const Gdiplus::Color whiteColor(255, 255, 255, 255);
        Gdiplus::SolidBrush whiteBrush(whiteColor);
        Gdiplus::SolidBrush inkBrush(inkColor);
        Gdiplus::Pen boxPen(inkColor, StrokeWidth);
        boxPen.SetLineJoin(Gdiplus::LineJoinMiter);
        Gdiplus::Pen linePen(inkColor, StrokeWidth);
        linePen.SetLineJoin(Gdiplus::LineJoinRound);
        linePen.SetStartCap(Gdiplus::LineCapRound);
        linePen.SetEndCap(Gdiplus::LineCapRound);
        linePen.SetDashCap(Gdiplus::DashCapFlat);

        Gdiplus::Font font = makeDocumentFont();
        const bool fontOk = font.GetLastStatus() == Gdiplus::Ok;

        Gdiplus::Bitmap measureBitmap(1, 1, PixelFormat32bppARGB);
        Gdiplus::Graphics measureG(&measureBitmap);
        const bool measureOk = measureBitmap.GetLastStatus() == Gdiplus::Ok &&
                               measureG.GetLastStatus() == Gdiplus::Ok;
        if (measureOk) {
            measureG.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            measureG.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
        }
        const bool textOk = fontOk && measureOk;

        for (const Box& box : doc.boxes) {
            const Gdiplus::RectF rect = normalizedBoxRect(box);
            g.FillRectangle(&whiteBrush, rect);
            g.DrawRectangle(&boxPen, rect);
            if (textOk && box.id != editingId && !box.text.empty()) {
                drawBoxText(g, measureG, font, inkBrush, box.text, rect);
            }
        }

        for (const Line& line : doc.lines) {
            const Point pa = doc.resolve(line.a);
            const Point pb = doc.resolve(line.b);
            const Gdiplus::PointF a(pa.x, pa.y);
            const Gdiplus::PointF b(pb.x, pb.y);
            linePen.SetDashStyle(line.dashed ? Gdiplus::DashStyleDash
                                             : Gdiplus::DashStyleSolid);
            g.DrawLine(&linePen, a, b);

            if (line.arrowA || line.arrowB) {
                const float dx = b.X - a.X;
                const float dy = b.Y - a.Y;
                const float length = std::sqrt(dx * dx + dy * dy);
                if (length > 0.0001f && std::isfinite(length)) {
                    const float ux = dx / length;
                    const float uy = dy / length;
                    const bool both = line.arrowA && line.arrowB;
                    const float arrowLength =
                        std::min(ArrowLength, length * (both ? 0.45f : 0.9f));
                    const float halfWidth = arrowLength * ArrowHalfWidthRatio;
                    if (arrowLength > 0.0001f) {
                        if (line.arrowB) {
                            fillArrow(g, inkBrush, b.X, b.Y, ux, uy,
                                      arrowLength, halfWidth);
                        }
                        if (line.arrowA) {
                            fillArrow(g, inkBrush, a.X, a.Y, -ux, -uy,
                                      arrowLength, halfWidth);
                        }
                    }
                }
            }
        }

        if (textOk) {
            for (const Line& line : doc.lines) {
                if (line.id == editingId || line.text.empty()) continue;
                const LabelLayout layout = layoutLineLabel(doc, line, font, measureG);
                if (!(layout.rect.Width > 0.0f) || !(layout.rect.Height > 0.0f)) {
                    continue;
                }
                g.FillRectangle(&whiteBrush, layout.rect);
                const float textTop = layout.rect.Y + LabelPadY;
                for (size_t i = 0; i < layout.lines.size(); ++i) {
                    const std::wstring& text = layout.lines[i];
                    if (text.empty()) continue;
                    const Gdiplus::RectF size = measureLine(measureG, font, text);
                    const float x =
                        layout.rect.X + (layout.rect.Width - size.Width) * 0.5f;
                    const float y = textTop + static_cast<float>(i) * layout.lineHeight +
                                    (layout.lineHeight - size.Height) * 0.5f;
                    drawTextLine(g, font, inkBrush, text, x, y);
                }
            }
        }
    }

    g.Restore(state);
}

bool exportPng(const std::wstring& path, const Document& doc) {
    try {
        if (path.empty()) return false;
        int width = 0;
        int height = 0;
        std::unique_ptr<Gdiplus::Bitmap> bitmap =
            renderExportBitmap(doc, width, height);
        if (!bitmap) return false;
        CLSID encoder;
        if (!findPngEncoder(encoder)) return false;
        return bitmap->Save(path.c_str(), &encoder, nullptr) == Gdiplus::Ok;
    } catch (...) {
        return false;
    }
}

bool copyImage(HWND owner, const Document& doc) {
    try {
        int width = 0;
        int height = 0;
        std::unique_ptr<Gdiplus::Bitmap> bitmap =
            renderExportBitmap(doc, width, height);
        if (!bitmap || width <= 0 || height <= 0) return false;

        const size_t rowBytes = static_cast<size_t>(width) * 3u;
        const size_t stride = (rowBytes + 3u) & ~static_cast<size_t>(3u);
        const size_t pixelBytes = stride * static_cast<size_t>(height);
        if (pixelBytes > static_cast<size_t>((std::numeric_limits<DWORD>::max)()) ||
            pixelBytes > (std::numeric_limits<size_t>::max)() -
                             sizeof(BITMAPINFOHEADER)) {
            return false;
        }
        const size_t totalBytes = sizeof(BITMAPINFOHEADER) + pixelBytes;

        HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, totalBytes);
        if (hMem == nullptr) return false;

        BYTE* base = static_cast<BYTE*>(GlobalLock(hMem));
        if (base == nullptr) {
            GlobalFree(hMem);
            return false;
        }

        BITMAPINFOHEADER header{};
        header.biSize = static_cast<DWORD>(sizeof(BITMAPINFOHEADER));
        header.biWidth = width;
        header.biHeight = height;
        header.biPlanes = 1;
        header.biBitCount = 24;
        header.biCompression = BI_RGB;
        header.biSizeImage = static_cast<DWORD>(pixelBytes);
        std::memcpy(base, &header, sizeof(BITMAPINFOHEADER));

        bool copied = false;
        Gdiplus::Rect lockRect(0, 0, width, height);
        Gdiplus::BitmapData bits{};
        if (bitmap->LockBits(&lockRect, Gdiplus::ImageLockModeRead,
                             PixelFormat24bppRGB, &bits) == Gdiplus::Ok) {
            const BYTE* source = static_cast<const BYTE*>(bits.Scan0);
            if (source != nullptr) {
                BYTE* pixels = base + sizeof(BITMAPINFOHEADER);
                for (int y = 0; y < height; ++y) {
                    const BYTE* srcRow =
                        source + static_cast<std::ptrdiff_t>(y) *
                                     static_cast<std::ptrdiff_t>(bits.Stride);
                    BYTE* dstRow =
                        pixels + static_cast<size_t>(height - 1 - y) * stride;
                    std::memcpy(dstRow, srcRow, rowBytes);
                    if (stride > rowBytes) {
                        std::memset(dstRow + rowBytes, 0, stride - rowBytes);
                    }
                }
                copied = true;
            }
            if (bitmap->UnlockBits(&bits) != Gdiplus::Ok) copied = false;
        }
        GlobalUnlock(hMem);
        if (!copied) {
            GlobalFree(hMem);
            return false;
        }

        if (!OpenClipboard(owner)) {
            GlobalFree(hMem);
            return false;
        }
        if (!EmptyClipboard()) {
            CloseClipboard();
            GlobalFree(hMem);
            return false;
        }
        if (SetClipboardData(CF_DIB, hMem) == nullptr) {
            CloseClipboard();
            GlobalFree(hMem);
            return false;
        }
        CloseClipboard();
        return true;
    } catch (...) {
        return false;
    }
}
