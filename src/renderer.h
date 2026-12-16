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

struct LineLabel {
    static Point direction(Point a, Point b);
    Point center;
    Point axis{1,0};  // Unit vector along the text baseline.
    Gdiplus::RectF local;  // Centered at the origin before rotation.
    Gdiplus::RectF bounds() const;
    bool contains(Point p) const;
};

// A layout borrows the document only for the current paint or export.
struct PlacedLine {
    const Line& line;
    Point a, b;
    LineLabel label;
};
struct DiagramLayout {
    const std::vector<Box>& boxes;
    std::vector<PlacedLine> lines;
    Gdiplus::RectF bounds;
};

class Renderer {
public:
    Renderer();
    LineLabel lineLabel(Point a, Point b, const std::wstring& text) const;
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
