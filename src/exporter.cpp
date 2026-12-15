#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "exporter.h"
#include "renderer.h"

#include <cmath>
#include <cstddef>
#include <cstring>
#include <cwchar>
#include <limits>
#include <memory>
#include <string>
#include <vector>

namespace {

constexpr double ExportMargin = 24.0;
constexpr int MaxExportSide = 16384;
constexpr long long MaxExportPixels = 64LL * 1024LL * 1024LL;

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
    Renderer renderer;
    const auto layout = renderer.layout(doc);
    const auto& bounds = layout.bounds;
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
        renderer.drawDocument(g, layout, view);
        g.Flush(Gdiplus::FlushIntentionSync);
        if (g.GetLastStatus() != Gdiplus::Ok) return nullptr;
    }

    width = w;
    height = h;
    return bitmap;
}

} // namespace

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
