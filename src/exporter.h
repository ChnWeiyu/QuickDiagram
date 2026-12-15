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
Gdiplus::RectF labelRect(const Document& doc, const Line& line);
Gdiplus::RectF contentBounds(const Document& doc);
void drawDocument(Gdiplus::Graphics& g, const Document& doc, View view, int editingId=0);
bool exportPng(const std::wstring& path, const Document& doc);
bool copyImage(HWND owner, const Document& doc);
