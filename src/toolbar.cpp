#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "toolbar.h"

#include <algorithm>
#include <cstddef>
#include <cwchar>
#include <new>

using std::max;
using std::min;

#include <gdiplus.h>

#pragma comment(lib, "gdiplus.lib")

#ifndef WM_DPICHANGED_AFTERPARENT
#define WM_DPICHANGED_AFTERPARENT 0x02E3
#endif

namespace {

constexpr int kButtonCount = 5;
const wchar_t kToolbarClass[] = L"QuickDraw.Toolbar";

const Command kCommands[kButtonCount] = { NewFile, OpenProject, SaveFile, ExportFile, CopyPicture };
const wchar_t* const kLabels[kButtonCount] = { L"新建", L"打开", L"保存", L"导出 PNG", L"复制图片" };

const Gdiplus::Color kWhite(255, 255, 255, 255);
const Gdiplus::Color kText(255, 51, 65, 85);
const Gdiplus::Color kHover(255, 234, 243, 252);
const Gdiplus::Color kPressed(255, 213, 230, 248);
const Gdiplus::Color kLine(255, 231, 235, 240);
const Gdiplus::Color kDivider(255, 221, 227, 234);

struct ToolbarState {
    HWND hwnd = nullptr;
    HFONT font = nullptr;
    int dpi = 96;
    int hot = -1;
    int pressed = -1;
    bool trackingMouse = false;
    RECT buttons[kButtonCount] = {};
    RECT divider = {};
    int lineWidth = 1;
    int buttonPad = 12;
    int iconSize = 18;
    int iconGap = 7;
};

struct CreatePayload {
    ToolbarState* state;
    bool attached;
};

template <typename T, std::size_t N>
constexpr int CountOf(const T (&)[N]) {
    return static_cast<int>(N);
}

static ToolbarState* StateOf(HWND hwnd) {
    return reinterpret_cast<ToolbarState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
}

static int Px(int dpi, int dip) {
    return MulDiv(dip, dpi, 96);
}

static int WindowDpi(HWND hwnd) {
    const UINT dpi = GetDpiForWindow(hwnd);
    return dpi != 0 ? static_cast<int>(dpi) : 96;
}

static int MouseX(LPARAM lParam) {
    return static_cast<int>(static_cast<short>(LOWORD(lParam)));
}

static int MouseY(LPARAM lParam) {
    return static_cast<int>(static_cast<short>(HIWORD(lParam)));
}

static void RecreateFont(ToolbarState* s) {
    if (!s) return;
    HFONT font = CreateFontW(
        -Px(s->dpi, 14), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei");
    if (!font) return;
    if (s->font) DeleteObject(s->font);
    s->font = font;
}

static void SyncDpi(ToolbarState* s) {
    if (!s || !s->hwnd) return;
    const int dpi = WindowDpi(s->hwnd);
    if (dpi != s->dpi) {
        s->dpi = dpi;
        RecreateFont(s);
    }
}

static int HitTest(const ToolbarState* s, int x, int y) {
    if (!s) return -1;
    for (int i = 0; i < kButtonCount; ++i) {
        const RECT& r = s->buttons[i];
        if (x >= r.left && x < r.right && y >= r.top && y < r.bottom) return i;
    }
    return -1;
}

static void AddRoundRect(Gdiplus::GraphicsPath& path, float x, float y, float w, float h, float radius) {
    if (w <= 0.0f || h <= 0.0f) return;
    const float r = min(radius, min(w, h) * 0.5f);
    if (r <= 0.0f) {
        path.AddRectangle(Gdiplus::RectF(x, y, w, h));
        return;
    }
    const float d = r * 2.0f;
    path.AddArc(x, y, d, d, 180.0f, 90.0f);
    path.AddArc(x + w - d, y, d, d, 270.0f, 90.0f);
    path.AddArc(x + w - d, y + h - d, d, d, 0.0f, 90.0f);
    path.AddArc(x, y + h - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
}

static void DrawNewIcon(Gdiplus::Graphics& g, const Gdiplus::Pen& pen) {
    const Gdiplus::PointF page[] = {
        {4.5f, 2.5f}, {10.6f, 2.5f}, {13.5f, 5.4f}, {13.5f, 15.5f}, {4.5f, 15.5f}
    };
    g.DrawPolygon(&pen, page, CountOf(page));
    const Gdiplus::PointF fold[] = { {10.6f, 2.5f}, {10.6f, 5.4f}, {13.5f, 5.4f} };
    g.DrawLines(&pen, fold, CountOf(fold));
    g.DrawLine(&pen, 6.8f, 10.5f, 11.2f, 10.5f);
    g.DrawLine(&pen, 9.0f, 8.3f, 9.0f, 12.7f);
}

static void DrawOpenIcon(Gdiplus::Graphics& g, const Gdiplus::Pen& pen) {
    const Gdiplus::PointF folder[] = {
        {2.5f, 14.0f}, {2.5f, 4.0f}, {6.6f, 4.0f},
        {8.1f, 5.5f}, {15.5f, 5.5f}, {15.5f, 14.0f}
    };
    g.DrawPolygon(&pen, folder, CountOf(folder));
}

static void DrawSaveIcon(Gdiplus::Graphics& g, const Gdiplus::Pen& pen) {
    const Gdiplus::PointF body[] = {
        {3.5f, 3.0f}, {11.8f, 3.0f}, {14.5f, 5.7f}, {14.5f, 15.0f}, {3.5f, 15.0f}
    };
    g.DrawPolygon(&pen, body, CountOf(body));
    const Gdiplus::PointF shutter[] = {
        {6.2f, 3.0f}, {6.2f, 6.8f}, {11.0f, 6.8f}, {11.0f, 3.0f}
    };
    g.DrawLines(&pen, shutter, CountOf(shutter));
    const Gdiplus::PointF label[] = {
        {6.2f, 15.0f}, {6.2f, 10.6f}, {11.8f, 10.6f}, {11.8f, 15.0f}
    };
    g.DrawLines(&pen, label, CountOf(label));
}

static void DrawExportIcon(Gdiplus::Graphics& g, const Gdiplus::Pen& pen) {
    const Gdiplus::PointF frame[] = {
        {3.0f, 3.5f}, {15.0f, 3.5f}, {15.0f, 14.5f}, {3.0f, 14.5f}
    };
    g.DrawPolygon(&pen, frame, CountOf(frame));
    const Gdiplus::PointF ridge[] = {
        {3.6f, 13.2f}, {7.0f, 9.5f}, {9.5f, 12.0f}, {11.4f, 10.1f}, {14.4f, 13.2f}
    };
    g.DrawLines(&pen, ridge, CountOf(ridge));
    g.DrawEllipse(&pen, 10.4f, 5.5f, 2.1f, 2.1f);
}

static void DrawCopyIcon(Gdiplus::Graphics& g, const Gdiplus::Pen& pen) {
    const Gdiplus::PointF back[] = {
        {6.6f, 6.2f}, {6.6f, 3.0f}, {15.0f, 3.0f}, {15.0f, 11.8f}, {11.8f, 11.8f}
    };
    g.DrawLines(&pen, back, CountOf(back));
    const Gdiplus::PointF front[] = {
        {3.0f, 6.2f}, {11.8f, 6.2f}, {11.8f, 15.0f}, {3.0f, 15.0f}
    };
    g.DrawPolygon(&pen, front, CountOf(front));
}

static void DrawIcon(Gdiplus::Graphics& g, int index, float x, float y, float size) {
    Gdiplus::Pen pen(kText, 1.5f);
    pen.SetStartCap(Gdiplus::LineCapRound);
    pen.SetEndCap(Gdiplus::LineCapRound);
    pen.SetDashCap(Gdiplus::DashCapRound);
    pen.SetLineJoin(Gdiplus::LineJoinRound);

    const Gdiplus::GraphicsState state = g.Save();
    g.TranslateTransform(x, y);
    g.ScaleTransform(size / 18.0f, size / 18.0f);
    switch (index) {
    case 0: DrawNewIcon(g, pen); break;
    case 1: DrawOpenIcon(g, pen); break;
    case 2: DrawSaveIcon(g, pen); break;
    case 3: DrawExportIcon(g, pen); break;
    case 4: DrawCopyIcon(g, pen); break;
    default: break;
    }
    g.Restore(state);
}

static void LayoutToolbar(ToolbarState* s) {
    if (!s || !s->hwnd) return;
    RECT rc{};
    if (!GetClientRect(s->hwnd, &rc)) return;

    const int height = rc.bottom - rc.top;
    const int dpi = s->dpi;
    const int line = max(1, Px(dpi, 1));

    int textW[kButtonCount] = {};
    HDC dc = GetDC(s->hwnd);
    if (dc) {
        HFONT font = s->font ? s->font : static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
        HGDIOBJ old = SelectObject(dc, font);
        for (int i = 0; i < kButtonCount; ++i) {
            SIZE extent{};
            if (GetTextExtentPoint32W(dc, kLabels[i], static_cast<int>(std::wcslen(kLabels[i])), &extent)) {
                textW[i] = extent.cx;
            }
        }
        if (old && old != HGDI_ERROR) SelectObject(dc, old);
        ReleaseDC(s->hwnd, dc);
    }
    for (int i = 0; i < kButtonCount; ++i) {
        if (textW[i] <= 0) {
            textW[i] = static_cast<int>(std::wcslen(kLabels[i])) * Px(dpi, 14);
        }
    }

    const int left = Px(dpi, 12);
    const int icon = Px(dpi, 18);
    const int iconGap = Px(dpi, 7);
    int gap = max(1, Px(dpi, 4));
    int divMargin = max(1, Px(dpi, 8));
    int pad = Px(dpi, 12);
    const int minPad = max(1, Px(dpi, 6));
    const int budget = Px(dpi, 510);

    auto totalWidth = [&](int padding) {
        int total = left;
        for (int i = 0; i < kButtonCount; ++i) {
            total += padding * 2 + icon + iconGap + textW[i];
            if (i != kButtonCount - 1) {
                total += (i == 2) ? (divMargin * 2 + line) : gap;
            }
        }
        return total;
    };

    while (pad > minPad && totalWidth(pad) > budget) --pad;
    while (totalWidth(pad) > budget && divMargin > 1) --divMargin;
    while (totalWidth(pad) > budget && gap > 1) --gap;

    int contentH = height - line;
    if (contentH < 0) contentH = 0;
    int buttonH = Px(dpi, 36);
    if (buttonH > contentH) buttonH = contentH;
    if (buttonH < 0) buttonH = 0;
    const int top = (contentH - buttonH) / 2;

    int divH = Px(dpi, 20);
    if (divH > buttonH) divH = buttonH;
    if (divH < 0) divH = 0;
    const int divTop = top + (buttonH - divH) / 2;

    s->lineWidth = line;
    s->buttonPad = pad;
    s->iconSize = icon;
    s->iconGap = iconGap;

    int x = left;
    for (int i = 0; i < kButtonCount; ++i) {
        if (i > 0) {
            if (i == 3) {
                x += divMargin;
                s->divider = RECT{ x, divTop, x + line, divTop + divH };
                x += line + divMargin;
            } else {
                x += gap;
            }
        }
        const int buttonW = pad * 2 + icon + iconGap + textW[i];
        s->buttons[i] = RECT{ x, top, x + buttonW, top + buttonH };
        x += buttonW;
    }
}

static void PaintToolbar(ToolbarState* s, HDC hdc) {
    if (!s || !s->hwnd || !hdc) return;
    RECT rc{};
    if (!GetClientRect(s->hwnd, &rc)) return;
    const int w = rc.right - rc.left;
    const int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) return;

    HDC mem = CreateCompatibleDC(hdc);
    if (!mem) return;
    HBITMAP bmp = CreateCompatibleBitmap(hdc, w, h);
    if (!bmp) {
        DeleteDC(mem);
        return;
    }
    HGDIOBJ oldBmp = SelectObject(mem, bmp);
    if (!oldBmp || oldBmp == HGDI_ERROR) {
        DeleteObject(bmp);
        DeleteDC(mem);
        return;
    }

    {
        Gdiplus::Graphics g(mem);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
        g.Clear(kWhite);

        Gdiplus::SolidBrush hoverBrush(kHover);
        Gdiplus::SolidBrush pressedBrush(kPressed);
        for (int i = 0; i < kButtonCount; ++i) {
            const RECT& r = s->buttons[i];
            const int rw = r.right - r.left;
            const int rh = r.bottom - r.top;
            if (rw <= 0 || rh <= 0) continue;
            const bool down = (s->pressed == i && s->hot == i);
            const bool over = (s->hot == i);
            if (!down && !over) continue;
            Gdiplus::GraphicsPath bg;
            AddRoundRect(bg, static_cast<float>(r.left), static_cast<float>(r.top),
                static_cast<float>(rw), static_cast<float>(rh),
                static_cast<float>(Px(s->dpi, 7)));
            g.FillPath(down ? &pressedBrush : &hoverBrush, &bg);
        }

        Gdiplus::SolidBrush lineBrush(kLine);
        const int bottomLine = min(s->lineWidth, h);
        g.FillRectangle(&lineBrush, 0, h - bottomLine, w, bottomLine);

        Gdiplus::SolidBrush dividerBrush(kDivider);
        const int divW = s->divider.right - s->divider.left;
        const int divH = s->divider.bottom - s->divider.top;
        if (divW > 0 && divH > 0) {
            g.FillRectangle(&dividerBrush, s->divider.left, s->divider.top, divW, divH);
        }

        Gdiplus::SolidBrush textBrush(kText);
        Gdiplus::Font font(L"Microsoft YaHei", static_cast<Gdiplus::REAL>(Px(s->dpi, 14)),
            Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::StringFormat format(Gdiplus::StringFormat::GenericTypographic());
        format.SetAlignment(Gdiplus::StringAlignmentNear);
        format.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        format.SetTrimming(Gdiplus::StringTrimmingNone);
        format.SetFormatFlags(format.GetFormatFlags() | Gdiplus::StringFormatFlagsNoWrap);

        for (int i = 0; i < kButtonCount; ++i) {
            const RECT& r = s->buttons[i];
            const int rh = r.bottom - r.top;
            if (rh <= 0) continue;
            const float iconY = static_cast<float>(r.top + (rh - s->iconSize) / 2);
            DrawIcon(g, i, static_cast<float>(r.left + s->buttonPad), iconY,
                static_cast<float>(s->iconSize));
            const int textLeft = r.left + s->buttonPad + s->iconSize + s->iconGap;
            const int textRight = r.right - s->buttonPad;
            if (textRight > textLeft) {
                const Gdiplus::RectF textRect(
                    static_cast<Gdiplus::REAL>(textLeft),
                    static_cast<Gdiplus::REAL>(r.top),
                    static_cast<Gdiplus::REAL>(textRight - textLeft),
                    static_cast<Gdiplus::REAL>(rh));
                g.DrawString(kLabels[i], static_cast<INT>(std::wcslen(kLabels[i])), &font,
                    textRect, &format, &textBrush);
            }
        }
    }

    BitBlt(hdc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
    SelectObject(mem, oldBmp);
    DeleteObject(bmp);
    DeleteDC(mem);
}

static void RefreshDpi(ToolbarState* s) {
    if (!s || !s->hwnd) return;
    s->dpi = WindowDpi(s->hwnd);
    RecreateFont(s);
    const HWND parent = GetParent(s->hwnd);
    RECT prc{};
    if (parent && GetClientRect(parent, &prc)) {
        const int w = prc.right - prc.left;
        const int h = Px(s->dpi, 52);
        if (w > 0 && h > 0) {
            SetWindowPos(s->hwnd, nullptr, 0, 0, w, h,
                SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
        }
    }
    LayoutToolbar(s);
    InvalidateRect(s->hwnd, nullptr, FALSE);
}

static LRESULT CALLBACK ToolbarWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        auto* payload = cs ? static_cast<CreatePayload*>(cs->lpCreateParams) : nullptr;
        if (!payload || !payload->state) return FALSE;
        payload->attached = true;
        payload->state->hwnd = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(payload->state));
        return TRUE;
    }

    ToolbarState* s = StateOf(hwnd);
    switch (msg) {
    case WM_CREATE:
        if (!s) return -1;
        s->dpi = WindowDpi(hwnd);
        RecreateFont(s);
        LayoutToolbar(s);
        return 0;

    case WM_SIZE:
        if (s && wParam != SIZE_MINIMIZED) {
            SyncDpi(s);
            LayoutToolbar(s);
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;

    case WM_DPICHANGED_AFTERPARENT:
        if (s) RefreshDpi(s);
        return 0;

    case WM_ERASEBKGND:
        return 1;

    case WM_PRINTCLIENT:
        PaintToolbar(s, reinterpret_cast<HDC>(wParam));
        return 0;

    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        if (hdc && s) PaintToolbar(s, hdc);
        EndPaint(hwnd, &ps);
        return 0;
    }

    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;

    case WM_MOUSEMOVE:
        if (s) {
            if (!s->trackingMouse) {
                TRACKMOUSEEVENT tme{};
                tme.cbSize = sizeof(tme);
                tme.dwFlags = TME_LEAVE;
                tme.hwndTrack = hwnd;
                s->trackingMouse = TrackMouseEvent(&tme) != FALSE;
            }
            const int hit = HitTest(s, MouseX(lParam), MouseY(lParam));
            if (hit != s->hot) {
                s->hot = hit;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
        }
        return 0;

    case WM_MOUSELEAVE:
        if (s) {
            s->trackingMouse = false;
            if (s->hot != -1) {
                s->hot = -1;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
        }
        return 0;

    case WM_LBUTTONDOWN:
        if (s) {
            const int hit = HitTest(s, MouseX(lParam), MouseY(lParam));
            if (hit >= 0) {
                s->pressed = hit;
                s->hot = hit;
                if (GetCapture() != hwnd) SetCapture(hwnd);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
        }
        return 0;

    case WM_LBUTTONUP:
        if (s) {
            const int hit = HitTest(s, MouseX(lParam), MouseY(lParam));
            const int pressed = s->pressed;
            if (pressed >= 0) {
                s->pressed = -1;
                s->hot = hit;
                if (GetCapture() == hwnd) ReleaseCapture();
                InvalidateRect(hwnd, nullptr, FALSE);
                if (hit == pressed) {
                    const HWND parent = GetParent(hwnd);
                    if (parent) {
                        SendMessageW(parent, WM_COMMAND, MAKEWPARAM(kCommands[pressed], 0),
                            reinterpret_cast<LPARAM>(hwnd));
                    }
                }
            }
        }
        return 0;

    case WM_CAPTURECHANGED:
        if (s && s->pressed >= 0) {
            s->pressed = -1;
            s->hot = -1;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;

    case WM_CANCELMODE:
        if (s && s->pressed >= 0) {
            s->pressed = -1;
            s->hot = -1;
            if (GetCapture() == hwnd) ReleaseCapture();
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;

    case WM_NCDESTROY:
        if (s) {
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            if (s->font) DeleteObject(s->font);
            delete s;
            s = nullptr;
        }
        return DefWindowProcW(hwnd, msg, wParam, lParam);

    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

static bool EnsureToolbarClass(HINSTANCE instance) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = ToolbarWndProc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kToolbarClass;
    if (RegisterClassExW(&wc) != 0) return true;
    return GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
}

} // namespace

HWND createToolbar(HWND parent, HINSTANCE instance) {
    if (!parent || !IsWindow(parent)) return nullptr;
    if (!instance) instance = GetModuleHandleW(nullptr);
    if (!instance || !EnsureToolbarClass(instance)) return nullptr;

    RECT parentRect{};
    if (!GetClientRect(parent, &parentRect)) return nullptr;
    int width = parentRect.right - parentRect.left;
    if (width < 1) width = 1;
    const int height = toolbarHeight(parent);
    if (height <= 0) return nullptr;

    auto* state = new (std::nothrow) ToolbarState{};
    if (!state) return nullptr;

    CreatePayload payload{ state, false };
    HWND hwnd = CreateWindowExW(
        WS_EX_NOACTIVATE | WS_EX_NOPARENTNOTIFY,
        kToolbarClass, L"",
        WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
        0, 0, width, height,
        parent, nullptr, instance, &payload);
    if (!hwnd) {
        if (!payload.attached) delete state;
        return nullptr;
    }
    return hwnd;
}
