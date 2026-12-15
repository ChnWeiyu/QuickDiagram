#pragma once
#include "document.h"
#include <windows.h>
#include <gdiplus.h>

struct View {
    float scale=1, dx=0, dy=0;
    Point screen(Point p) const { return {p.x*scale+dx,p.y*scale+dy}; }
    Point world(Point p) const { return {(p.x-dx)/scale,(p.y-dy)/scale}; }
};
constexpr float FontSize=16;

// A layout borrows the document only for the current paint or export.
struct PlacedLine {
    const Line& line;
    Point a, b;
    Gdiplus::RectF label;
};
struct DiagramLayout {
    const std::vector<Box>& boxes;
    std::vector<PlacedLine> lines;
    Gdiplus::RectF bounds;
};

class Renderer {
public:
    Renderer();
    Gdiplus::RectF labelRect(Point a, Point b, const std::wstring& text) const;
    DiagramLayout layout(const Document& doc) const;
    void drawDocument(Gdiplus::Graphics& g, const DiagramLayout& layout, View view, int editingId=0) const;

private:
    // Measure at unit scale, independent of the screen's pan, zoom and DPI.
    Gdiplus::Bitmap surface{1,1,PixelFormat32bppARGB};
    Gdiplus::Graphics metrics{&surface};
    Gdiplus::Font font;
    Gdiplus::StringFormat textFormat{Gdiplus::StringFormat::GenericTypographic()};
    Gdiplus::StringFormat indentFormat{Gdiplus::StringFormat::GenericTypographic()};
    Gdiplus::StringFormat labelFormat{Gdiplus::StringFormat::GenericTypographic()};
    void drawBoxText(Gdiplus::Graphics& g, const Box& box, const Gdiplus::Brush& brush) const;
};
