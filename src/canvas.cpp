#include "canvas.h"
#include <windowsx.h>
#include <algorithm>
#include <cmath>
#include <utility>

namespace {
constexpr unsigned Left = 1, Right = 2, Top = 4, Bottom = 8;
float distance(Point a, Point b) { return std::hypot(a.x-b.x, a.y-b.y); }
Point mousePos(LPARAM p) { return {float(GET_X_LPARAM(p)), float(GET_Y_LPARAM(p))}; }
int rounded(float value) { return int(std::lround(value)); }
}

void Canvas::commit(Snapshot previous) {
    if (undo.size() >= 100) undo.pop_front();
    undo.push_back(std::move(previous));
    redo.clear();
    revision = ++serial;
    redraw();
}

void Canvas::history(bool forward) {
    auto& from = forward ? redo : undo;
    auto& to = forward ? undo : redo;
    if (from.empty()) return;
    to.push_back({std::move(doc), selected, revision});
    doc = std::move(from.back().doc);
    selected = from.back().selection;
    revision = from.back().revision;
    from.pop_back();
    redraw();
}

void Canvas::replace(Document next, bool fit) {
    finishEdit();
    cancel();
    doc = std::move(next);
    undo.clear();
    redo.clear();
    selected = 0;
    saved = revision = ++serial;
    view = {dpi(), 0, 0};
    if (fit && (!doc.boxes.empty() || !doc.lines.empty())) {
        RECT rc{};
        GetClientRect(hwnd, &rc);
        auto b = renderer->layout(doc).bounds;
        float w = float(rc.right), h = float(rc.bottom);
        view.scale = std::max(0.001f, std::min({view.scale, w/(b.Width+80), h/(b.Height+80)}));
        view.dx = w/2 - (b.X + b.Width/2)*view.scale;
        view.dy = h/2 - (b.Y + b.Height/2)*view.scale;
    }
    redraw();
}

int Canvas::boxAt(Point p, unsigned& sides) const {
    sides = 0;
    float r = 5*dpi()/view.scale;
    for (auto it=doc.boxes.rbegin(); it!=doc.boxes.rend(); ++it) {
        const Box& b = *it;
        float x=p.x-b.x, y=p.y-b.y;
        if (x < -r || y < -r || x > b.w+r || y > b.h+r) continue;
        if (std::min(x,b.w-x) <= r) sides |= x < b.w/2 ? Left : Right;
        if (std::min(y,b.h-y) <= r) sides |= y < b.h/2 ? Top : Bottom;
        return b.id;
    }
    return 0;
}

int Canvas::lineAt(Point p) const {
    float r = 6*dpi()/view.scale;
    for (auto it=doc.lines.rbegin(); it!=doc.lines.rend(); ++it) {
        const auto& l = *it;
        Point a=doc.resolve(l.a), b=doc.resolve(l.b);
        if (!l.text.empty() && renderer->labelRect(a,b,l.text).Contains(p.x,p.y)) return l.id;
        float x=b.x-a.x, y=b.y-a.y;
        float t=std::clamp(((p.x-a.x)*x+(p.y-a.y)*y)/std::max(1e-9f,x*x+y*y),0.f,1.f);
        if (distance(p,{a.x+t*x,a.y+t*y}) <= r) return l.id;
    }
    return 0;
}

int Canvas::endAt(Point p, bool& first) const {
    int id = 0;
    float best = 9*dpi()/view.scale;
    for (const auto& l : doc.lines) {
        float a=distance(p,doc.resolve(l.a)), b=distance(p,doc.resolve(l.b));
        if (std::min(a,b) <= best) {
            best=std::min(a,b);
            id=l.id;
            first=a<=b;
        }
    }
    return id;
}

void Canvas::press(UINT msg, Point screen) {
    if (action != Action::Idle) return;
    SetFocus(hwnd);
    finishEdit();
    down = screen;
    originalView = view;
    dragging = false;
    Point p = view.world(screen);
    if (msg == WM_MBUTTONDOWN) action = Action::Pan;
    else if (msg == WM_RBUTTONDOWN) action = Action::Connect;
    else {
        int box = boxAt(p,edges);
        int line = lineAt(p);
        selected = edges ? box : (line ? line : box);
        redraw();
        if (msg == WM_LBUTTONDBLCLK && selected) {
            beginEdit();
            return;
        }
        action = !selected ? Action::Create : selected == box ?
                 (edges ? Action::Resize : Action::Move) : Action::Pick;
    }
    SetCapture(hwnd);
}

void Canvas::motion(Point screen) {
    if (action == Action::Idle || action == Action::Pick) return;
    Point p=view.world(screen), start=view.world(down);
    float radius = 10*dpi()/view.scale;
    if (!dragging) {
        if (distance(down,screen) < 4*dpi()) return;
        dragging=true;
        if (action != Action::Pan) before=capture();
        if (action == Action::Create) {
            selected=doc.allocateId();
            doc.boxes.push_back({selected,start.x,start.y,0,0,{}});
        } else if (action == Action::Connect) {
            selected=doc.allocateId();
            doc.lines.push_back({selected,doc.snap(start,radius),{},false,true,false,{}});
        }
    }
    if (action == Action::Pan) {
        view.dx=originalView.dx+screen.x-down.x;
        view.dy=originalView.dy+screen.y-down.y;
    } else if (action == Action::Connect) {
        doc.lines.back().b=doc.snap(p,radius);
    } else if (action == Action::Create) {
        auto& b=doc.boxes.back();
        b.w=std::max(24.f,std::abs(p.x-start.x));
        b.h=std::max(24.f,std::abs(p.y-start.y));
        b.x=p.x<start.x ? start.x-b.w : start.x;
        b.y=p.y<start.y ? start.y-b.h : start.y;
    } else {
        Box& b=*doc.box(selected);
        const Box& old=*before.doc.box(selected);
        float dx=p.x-start.x, dy=p.y-start.y;
        if (action == Action::Move) {
            b.x=old.x+dx;
            b.y=old.y+dy;
        } else {
            if (edges & Left) { b.w=std::max(24.f,old.w-dx); b.x=old.x+old.w-b.w; }
            if (edges & Right) b.w=std::max(24.f,old.w+dx);
            if (edges & Top) { b.h=std::max(24.f,old.h-dy); b.y=old.y+old.h-b.h; }
            if (edges & Bottom) b.h=std::max(24.f,old.h+dy);
        }
    }
    redraw();
}

void Canvas::release(UINT msg, Point screen) {
    if (action == Action::Idle) return;
    UINT expected = action == Action::Pan ? WM_MBUTTONUP :
                    action == Action::Connect ? WM_RBUTTONUP : WM_LBUTTONUP;
    if (msg != expected) return;
    motion(screen);
    auto finished = std::exchange(action,Action::Idle);
    ReleaseCapture();
    if (finished == Action::Pan || finished == Action::Pick) return;
    if (!dragging) {
        if (finished == Action::Connect) {
            bool first=false;
            if (auto* l=doc.line(endAt(view.world(down),first))) {
                Snapshot old=capture();
                selected=l->id;
                bool& flag=first ? l->arrowA : l->arrowB;
                flag=!flag;
                commit(std::move(old));
            }
        }
        return;
    }
    bool changed=true;
    if (finished == Action::Connect) {
        auto& l=doc.lines.back();
        changed=distance(doc.resolve(l.a),doc.resolve(l.b))*view.scale >= 3*dpi();
    } else if (finished == Action::Move || finished == Action::Resize) {
        auto &b=*doc.box(selected), &old=*before.doc.box(selected);
        changed=b.x!=old.x || b.y!=old.y || b.w!=old.w || b.h!=old.h;
    } else changed=distance(down,screen)>=4*dpi();
    if (changed) commit(std::move(before));
    else {
        doc=std::move(before.doc);
        selected=before.selection;
        redraw();
    }
    if (changed && finished==Action::Create) beginEdit();
}

void Canvas::cancel() {
    if (action==Action::Idle) return;
    if (dragging && action!=Action::Pan) {
        doc=std::move(before.doc);
        selected=before.selection;
    }
    action=Action::Idle;
    if (GetCapture()==hwnd) ReleaseCapture();
    redraw();
}

void Canvas::key(WPARAM vk) {
    if (editing || action!=Action::Idle) return;
    if (GetKeyState(VK_CONTROL)<0) {
        if (vk=='Z' || vk=='Y') history(vk=='Y');
    } else if (selected && vk==VK_DELETE) {
        Snapshot old=capture();
        doc.erase(selected);
        selected=0;
        commit(std::move(old));
    } else if (vk==VK_TAB) {
        if (auto* l=doc.line(selected)) {
            Snapshot old=capture();
            l->dashed=!l->dashed;
            commit(std::move(old));
        }
    }
}

void Canvas::zoom(Point screen, int delta) {
    if (action!=Action::Idle) return;
    Point anchor=view.world(screen);
    float factor=std::pow(1.15f,delta/float(WHEEL_DELTA));
    view.scale=std::clamp(view.scale*factor,std::min(view.scale,0.1f*dpi()),8*dpi());
    view.dx=screen.x-anchor.x*view.scale;
    view.dy=screen.y-anchor.y*view.scale;
    layoutEdit();
    redraw();
}

std::wstring* Canvas::label(int id) {
    if (auto* b=doc.box(id)) return &b->text;
    if (auto* l=doc.line(id)) return &l->text;
    return nullptr;
}

void Canvas::beginEdit() {
    auto* text=label(selected);
    if (!text) return;
    editing=selected;
    SetWindowTextW(edit,text->c_str());
    layoutEdit();
    ShowWindow(edit,SW_SHOW);
    SetFocus(edit);
    SendMessageW(edit,EM_SETSEL,0,-1);
    redraw();
}

void Canvas::layoutEdit() {
    if (!editing) return;
    Point center{};
    float width=200*dpi(), height=62*dpi();
    if (auto* b=doc.box(editing)) {
        center=view.screen({b->x+b->w/2,b->y+b->h/2});
        width=std::max(80*dpi(),(b->w-6)*view.scale);
        height=(b->h-6)*view.scale;
    } else if (auto* l=doc.line(editing)) {
        Point a=doc.resolve(l->a), end=doc.resolve(l->b);
        center=view.screen({(a.x+end.x)/2,(a.y+end.y)/2});
        auto r=renderer->labelRect(a,end,l->text);
        width=std::max(width,(r.Width+24)*view.scale);
        height=std::max(height,(r.Height+12)*view.scale);
    }
    int size=rounded(std::max(12*dpi(),FontSize*view.scale));
    HFONT next=CreateFontW(-size,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
                           OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,
                           DEFAULT_PITCH,L"Microsoft YaHei UI");
    SendMessageW(edit,WM_SETFONT,reinterpret_cast<WPARAM>(next),FALSE);
    if (font) DeleteObject(font);
    font=next;
    RECT rc{};
    GetClientRect(hwnd,&rc);
    int w=std::min(rounded(width),int(rc.right)), h=std::min(std::max(rounded(height),size*2+6),int(rc.bottom));
    int x=std::clamp(rounded(center.x)-w/2,0,int(rc.right)-w);
    int y=std::clamp(rounded(center.y)-h/2,0,int(rc.bottom)-h);
    MoveWindow(edit,x,y,w,h,TRUE);
}

void Canvas::finishEdit() {
    if (!editing) return;
    auto* text=label(std::exchange(editing,0));
    std::wstring next(size_t(GetWindowTextLengthW(edit))+1,L'\0');
    next.resize(GetWindowTextW(edit,next.data(),int(next.size())));
    if (GetFocus()==edit) SetFocus(hwnd);
    ShowWindow(edit,SW_HIDE);
    if (text && *text!=next) {
        Snapshot old=capture();
        *text=std::move(next);
        commit(std::move(old));
    }
    redraw();
}

void Canvas::paint(HDC dc) {
    RECT rc{};
    GetClientRect(hwnd,&rc);
    int w=rc.right, h=rc.bottom;
    if (w<=0 || h<=0) return;
    // Write the dots directly to a top-down back buffer, then composite once.
    BITMAPINFO bi{};
    bi.bmiHeader={sizeof(BITMAPINFOHEADER),w,-h,1,32,BI_RGB};
    void* data=nullptr;
    HBITMAP bitmap=CreateDIBSection(dc,&bi,DIB_RGB_COLORS,&data,nullptr,0);
    if (!bitmap) return;
    HDC back=CreateCompatibleDC(dc);
    HGDIOBJ old=SelectObject(back,bitmap);
    auto* pixels=static_cast<DWORD*>(data);
    std::fill_n(pixels,size_t(w)*h,0xffffffffu);
    float spacing=20*view.scale;
    while (spacing<12*dpi()) spacing*=2;
    int dot=std::max(1,rounded(dpi()));
    for (float y=std::fmod(view.dy,spacing); y<h; y+=spacing) {
        int iy=rounded(y);
        if (iy<0 || iy+dot>h) continue;
        for (float x=std::fmod(view.dx,spacing); x<w; x+=spacing) {
            int ix=rounded(x);
            if (ix<0 || ix+dot>w) continue;
            for (int k=0;k<dot;k++)
                std::fill_n(pixels+size_t(iy+k)*w+ix,dot,0xffccd3dcu);
        }
    }
    {
        using namespace Gdiplus;
        Graphics g(back);
        renderer->drawDocument(g,renderer->layout(doc),view,editing);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        float d=dpi();
        Color blue(32,110,230);
        Pen border(blue,1.6f*d);
        SolidBrush white(Color(255,255,255)), fill(blue);
        if (auto* b=doc.box(selected)) {
            ::Point p=view.screen({b->x,b->y});
            float bw=b->w*view.scale, bh=b->h*view.scale;
            g.DrawRectangle(&border,p.x,p.y,bw,bh);
            for (int i=0;i<3;i++) for (int j=0;j<3;j++) {
                if (i==1 && j==1) continue;
                RectF r(p.x+bw*i/2-3*d,p.y+bh*j/2-3*d,6*d,6*d);
                g.FillRectangle(&white,r);
                g.DrawRectangle(&border,r);
            }
        }
        if (auto* l=doc.line(selected)) {
            for (End e : {l->a,l->b}) {
                ::Point p=view.screen(doc.resolve(e));
                bool snap=action==Action::Connect && dragging && e.box;
                float r=(snap?5.f:6.f)*d;
                RectF ring(p.x-r,p.y-r,r*2,r*2);
                if (snap) g.FillEllipse(&fill,ring);
                g.DrawEllipse(&border,ring);
            }
        }
    }
    BitBlt(dc,0,0,w,h,back,0,0,SRCCOPY);
    SelectObject(back,old);
    DeleteDC(back);
    DeleteObject(bitmap);
}

bool Canvas::create(HWND parent,HINSTANCE instance) {
    renderer.emplace();
    WNDCLASSW wc{};
    wc.style=CS_DBLCLKS;
    wc.lpfnWndProc=dispatch;
    wc.hInstance=instance;
    wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    wc.lpszClassName=L"QuickDiagramCanvas";
    RegisterClassW(&wc);
    hwnd=CreateWindowW(wc.lpszClassName,nullptr,WS_CHILD|WS_VISIBLE|WS_CLIPCHILDREN,
                       0,0,0,0,parent,nullptr,instance,this);
    if (!hwnd) return false;
    view.scale=dpi();
    edit=CreateWindowW(L"EDIT",L"",WS_CHILD|WS_BORDER|ES_MULTILINE|ES_AUTOVSCROLL|
                       ES_CENTER|ES_WANTRETURN,0,0,0,0,hwnd,nullptr,instance,nullptr);
    if (!edit) return false;
    SendMessageW(edit,EM_SETLIMITTEXT,0,0);
    return true;
}

void Canvas::dpiChanged(float ratio) {
    view.scale*=ratio;
    view.dx*=ratio;
    view.dy*=ratio;
    layoutEdit();
    redraw();
}

LRESULT CALLBACK Canvas::dispatch(HWND window,UINT msg,WPARAM wp,LPARAM lp) {
    auto* self=reinterpret_cast<Canvas*>(GetWindowLongPtrW(window,GWLP_USERDATA));
    if (msg==WM_NCCREATE) {
        self=static_cast<Canvas*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
        self->hwnd=window;
        SetWindowLongPtrW(window,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(self));
    }
    return self ? self->handle(msg,wp,lp) : DefWindowProcW(window,msg,wp,lp);
}

LRESULT Canvas::handle(UINT msg,WPARAM wp,LPARAM lp) {
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC dc=BeginPaint(hwnd,&ps);
        paint(dc);
        EndPaint(hwnd,&ps);
        return 0;
    }
    case WM_PRINTCLIENT: paint(reinterpret_cast<HDC>(wp)); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_SIZE: layoutEdit(); redraw(); return 0;
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK:
    case WM_RBUTTONDOWN: case WM_MBUTTONDOWN:
        press(msg,mousePos(lp)); return 0;
    case WM_RBUTTONDBLCLK: case WM_MBUTTONDBLCLK:
        press(msg==WM_RBUTTONDBLCLK?WM_RBUTTONDOWN:WM_MBUTTONDOWN,mousePos(lp)); return 0;
    case WM_MOUSEMOVE: motion(mousePos(lp)); return 0;
    case WM_LBUTTONUP: case WM_RBUTTONUP: case WM_MBUTTONUP:
        release(msg,mousePos(lp)); return 0;
    case WM_CANCELMODE: case WM_CAPTURECHANGED: cancel(); return 0;
    case WM_MOUSEWHEEL: {
        POINT p{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
        ScreenToClient(hwnd,&p);
        zoom({float(p.x),float(p.y)},GET_WHEEL_DELTA_WPARAM(wp));
        return 0;
    }
    case WM_SETCURSOR:
        if (reinterpret_cast<HWND>(wp)==hwnd && LOWORD(lp)==HTCLIENT) {
            POINT pt{};
            GetCursorPos(&pt);
            ScreenToClient(hwnd,&pt);
            unsigned s=0;
            int box=boxAt(view.world({float(pt.x),float(pt.y)}),s);
            LPCWSTR shape=box ? IDC_SIZEALL : IDC_ARROW;
            if (s==(Left|Top) || s==(Right|Bottom)) shape=IDC_SIZENWSE;
            else if (s==(Left|Bottom) || s==(Right|Top)) shape=IDC_SIZENESW;
            else if (s&(Left|Right)) shape=IDC_SIZEWE;
            else if (s) shape=IDC_SIZENS;
            SetCursor(LoadCursorW(nullptr,shape));
            return TRUE;
        }
        break;
    case WM_KEYDOWN: key(wp); return 0;
    case WM_COMMAND:
        if (HIWORD(wp)==EN_KILLFOCUS && reinterpret_cast<HWND>(lp)==edit) finishEdit();
        return 0;
    case WM_DESTROY:
        renderer.reset();
        if (font) DeleteObject(font);
        return 0;
    }
    return DefWindowProcW(hwnd,msg,wp,lp);
}
