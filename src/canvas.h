#pragma once
#include "renderer.h"
#include <deque>
#include <optional>

class Canvas {
public:
    HWND hwnd = nullptr;
    Document doc;
    View view;
    int selected = 0;

    bool create(HWND parent, HINSTANCE instance);
    void replace(Document next, bool fit);
    void finishEdit();
    void dpiChanged(float ratio);
    bool dirty() const { return revision != saved; }
    void markSaved() { saved = revision; }

private:
    std::optional<Renderer> renderer;
    struct Snapshot { Document doc; int selection; unsigned long long revision; };
    std::deque<Snapshot> undo, redo;
    unsigned long long serial=0, revision=0, saved=0;
    Snapshot capture() const { return {doc, selected, revision}; }
    void commit(Snapshot previous);
    void history(bool forward);

    HWND boxEdit = nullptr, lineEdit = nullptr, edit = nullptr;
    HFONT font = nullptr;
    int editFontSize = 0;
    HBRUSH editBackground = nullptr;
    int editing = 0;
    void beginEdit();
    void layoutEdit();
    void layoutLineEdit(const Line& line, const std::wstring& text);
    void updateEditBackground(HDC back);
    std::wstring* label(int id);

    enum class Action { Idle, Create, Move, Resize, Connect, Pan, Pick };
    Action action = Action::Idle;
    Point down{};
    View originalView;
    Snapshot before{};
    bool dragging = false;
    unsigned edges = 0;
    int boxAt(Point p, unsigned& sides) const;
    int lineAt(Point p) const;
    int endAt(Point p, bool& first) const;
    void press(UINT msg, Point screen);
    void motion(Point screen);
    void release(UINT msg, Point screen);
    void cancel();
    void key(WPARAM vk);
    void zoom(Point screen, int delta);
    void paint(HDC dc);
    void redraw() { InvalidateRect(hwnd, nullptr, FALSE); }
    float dpi() const { return GetDpiForWindow(hwnd) / 96.f; }
    static LRESULT CALLBACK dispatch(HWND, UINT, WPARAM, LPARAM);
    LRESULT handle(UINT msg, WPARAM wp, LPARAM lp);
};
