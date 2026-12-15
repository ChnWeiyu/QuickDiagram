#pragma once
#include <string>
#include <vector>

struct Point { float x=0, y=0; };
struct Box {
    int id;
    float x, y, w, h;
    std::wstring text;
};
// box == 0: absolute world coordinates. Otherwise u,v are fractions on a box edge.
struct End { int box=0; float u=0, v=0; };
struct Line {
    int id;
    End a, b;
    bool arrowA=false, arrowB=true, dashed=false;
    std::wstring text;
};
struct Document {
    std::vector<Box> boxes;
    std::vector<Line> lines;
    int nextId=1;
    int allocateId();
    Point resolve(End e) const;
    End snap(Point p, float radius) const;
    Box* box(int id);
    Line* line(int id);
    void erase(int id);
};

bool loadJson(const std::wstring& path, Document& doc);
bool saveJson(const std::wstring& path, const Document& doc);
