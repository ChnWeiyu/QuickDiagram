#include "document.h"
#include <algorithm>
#include <climits>
#include <cmath>

int Document::allocateId() {
    // Files may use sparse IDs up to INT_MAX-1.
    if (nextId==INT_MAX) nextId=1;
    while (box(nextId) || line(nextId)) ++nextId;
    return nextId++;
}

Box* Document::box(int id) {
    for (auto& b : boxes) if (b.id == id) return &b;
    return nullptr;
}

Line* Document::line(int id) {
    for (auto& l : lines) if (l.id == id) return &l;
    return nullptr;
}

Point Document::resolve(End e) const {
    if (e.box) {
        for (auto& b : boxes)
            if (b.id == e.box) return {b.x + b.w * e.u, b.y + b.h * e.v};
    }
    return {e.u, e.v};
}

End Document::snap(Point p, float radius) const {
    // Project to the nearest side of the topmost box under the pointer.
    for (auto it = boxes.rbegin(); it != boxes.rend(); ++it) {
        const Box& b = *it;
        float x = p.x - b.x, y = p.y - b.y;
        float u = std::clamp(x / b.w, 0.f, 1.f);
        float v = std::clamp(y / b.h, 0.f, 1.f);
        if (x >= 0 && x <= b.w && y >= 0 && y <= b.h) {
            float d = std::min({x, y, b.w - x, b.h - y});
            if (d > radius) break;
            if (d == x) u = 0;
            else if (d == b.w - x) u = 1;
            else if (d == y) v = 0;
            else v = 1;
        }
        if (std::hypot(u * b.w - x, v * b.h - y) <= radius)
            return {b.id, u, v};
    }
    return {0, p.x, p.y};
}

void Document::erase(int id) {
    boxes.erase(std::remove_if(boxes.begin(), boxes.end(),
        [=](const Box& b) { return b.id == id; }), boxes.end());
    lines.erase(std::remove_if(lines.begin(), lines.end(), [=](const Line& l) {
        return l.id == id || l.a.box == id || l.b.box == id;
    }), lines.end());
}
