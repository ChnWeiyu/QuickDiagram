#include "canvas.h"
#include "exporter.h"
#include "toolbar.h"
#include "resource.h"
#include <commdlg.h>
#include <algorithm>

namespace {
Canvas canvas;
HWND bar;
HWND prompt;
constexpr int ExitApp=200;
int pending=0;
UINT dpi=96;
std::wstring project;

void centerPrompt(HWND window) {
    RECT area{}, box{};
    GetClientRect(window,&area);
    GetWindowRect(prompt,&box);
    SetWindowPos(prompt,HWND_TOP,(area.right-(box.right-box.left))/2,
                 (area.bottom-(box.bottom-box.top))/2,0,0,SWP_NOSIZE|SWP_NOACTIVATE);
}

void layout(HWND window) {
    if (!bar || !canvas.hwnd) return;
    RECT r{};
    GetClientRect(window,&r);
    int top=toolbarHeight(window);
    MoveWindow(bar,0,0,r.right,top,TRUE);
    MoveWindow(canvas.hwnd,0,top,r.right,std::max(0,int(r.bottom)-top),TRUE);
    if (pending) centerPrompt(window);
}

std::wstring choose(HWND window, bool open, bool png=false) {
    std::wstring path(32768,L'\0');
    OPENFILENAMEW ofn{sizeof(ofn)};
    ofn.hwndOwner=window;
    ofn.lpstrFile=path.data();
    ofn.nMaxFile=DWORD(path.size());
    ofn.lpstrFilter=png ? L"PNG 图片 (*.png)\0*.png\0" : L"QuickDiagram 工程 (*.json)\0*.json\0";
    ofn.lpstrDefExt=png ? L"png" : L"json";
    ofn.Flags=OFN_EXPLORER|OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST|
              (open ? OFN_FILEMUSTEXIST : OFN_OVERWRITEPROMPT);
    if (!(open ? GetOpenFileNameW(&ofn) : GetSaveFileNameW(&ofn))) return {};
    path.resize(wcslen(path.c_str()));
    return path;
}

void setProject(HWND window, std::wstring path) {
    project=std::move(path);
    std::wstring title=L"QuickDiagram";
    if (!project.empty()) title=project.substr(project.find_last_of(L"\\/")+1)+L"  —  "+title;
    SetWindowTextW(window,title.c_str());
    canvas.markSaved();
}

void error(HWND window, LPCWSTR text) {
    MessageBoxW(window,text,L"QuickDiagram",MB_OK|MB_ICONWARNING);
}

bool save(HWND window) {
    auto path=project.empty() ? choose(window,false) : project;
    if (path.empty()) return false;
    if (!saveJson(path,canvas.doc)) {
        error(window,L"保存失败，请检查文件路径和写入权限。");
        return false;
    }
    setProject(window,std::move(path));
    return true;
}

void execute(HWND window, int id) {
    switch(id) {
    case ExitApp:
        DestroyWindow(window);
        return;
    case NewFile:
        canvas.replace({},false);
        setProject(window,{});
        break;
    case OpenProject: {
        auto path=choose(window,true);
        if (path.empty()) break;
        Document doc;
        if (!loadJson(path,doc)) {
            error(window,L"无法读取文件，请选择有效的 QuickDiagram JSON 工程。");
            break;
        }
        canvas.replace(std::move(doc),true);
        setProject(window,std::move(path));
        break;
    }
    case SaveFile: save(window); break;
    case ExportFile: case CopyPicture: {
        if (canvas.doc.boxes.empty() && canvas.doc.lines.empty()) {
            error(window,L"画布上还没有可导出的内容。");
            break;
        }
        if (id==ExportFile) {
            auto path=choose(window,false,true);
            if (!path.empty() && !exportPng(path,canvas.doc))
                error(window,L"导出失败，请检查文件路径、写入权限和图片大小。");
        } else if (!copyImage(window,canvas.doc)) {
            error(window,L"复制失败，请检查剪贴板是否可用或图片是否过大。");
        }
        break;
    }
    }
    SetFocus(canvas.hwnd);
}

INT_PTR CALLBACK promptProc(HWND dialog,UINT msg,WPARAM wp,LPARAM) {
    if (msg==WM_CLOSE) return TRUE;
    if (msg!=WM_COMMAND || HIWORD(wp)!=BN_CLICKED || !pending) return FALSE;
    const int answer=LOWORD(wp);
    if (answer!=IDYES && answer!=IDNO && answer!=IDCANCEL) return FALSE;
    HWND window=GetParent(dialog);
    if (!IsWindowEnabled(window)) return TRUE;
    const int id=pending;
    pending=0;
    ShowWindow(dialog,SW_HIDE);
    EnableWindow(bar,TRUE);
    EnableWindow(canvas.hwnd,TRUE);
    SetFocus(canvas.hwnd);
    if (answer==IDNO || (answer==IDYES && save(window))) execute(window,id);
    return TRUE;
}

void command(HWND window, int id) {
    if (!IsWindowEnabled(window)) return;
    if (pending) {
        SetFocus(GetDlgItem(prompt,IDYES));
        return;
    }
    SendMessageW(canvas.hwnd,WM_CANCELMODE,0,0);
    canvas.finishEdit();
    SetFocus(canvas.hwnd);
    if (canvas.dirty() && (id==ExitApp || id==NewFile || id==OpenProject)) {
        // Keep the decision inside the editor, independent of top-level popup dismissal.
        pending=id;
        SetDlgItemTextW(prompt,IDC_SAVE_QUESTION,
            id==ExitApp ? L"退出前，是否保存对当前图的更改？" :
            id==NewFile ? L"新建前，是否保存对当前图的更改？" :
                          L"打开其他工程前，是否保存当前图？");
        EnableWindow(bar,FALSE);
        EnableWindow(canvas.hwnd,FALSE);
        centerPrompt(window);
        ShowWindow(prompt,SW_SHOW);
        SetFocus(GetDlgItem(prompt,IDYES));
        return;
    }
    execute(window,id);
}

LRESULT CALLBACK windowProc(HWND window,UINT msg,WPARAM wp,LPARAM lp) {
    switch (msg) {
    case WM_CREATE: {
        HINSTANCE instance=reinterpret_cast<CREATESTRUCTW*>(lp)->hInstance;
        dpi=GetDpiForWindow(window);
        bar=createToolbar(window,instance);
        if (!bar || !canvas.create(window,instance)) return -1;
        prompt=CreateDialogW(instance,MAKEINTRESOURCEW(IDD_CONFIRM_SAVE),window,promptProc);
        if (!prompt) return -1;
        layout(window);
        return 0;
    }
    case WM_GETMINMAXINFO: {
        auto* limits=reinterpret_cast<MINMAXINFO*>(lp);
        limits->ptMinTrackSize={MulDiv(540,GetDpiForWindow(window),96),MulDiv(260,GetDpiForWindow(window),96)};
        return 0;
    }
    case WM_DPICHANGED: {
        auto* r=reinterpret_cast<RECT*>(lp);
        canvas.dpiChanged(float(HIWORD(wp))/dpi);
        dpi=HIWORD(wp);
        // WM_SIZE handles normal resizes. A DPI change can also keep the same pixel size.
        RECT previous{};
        GetClientRect(window,&previous);
        SetWindowPos(window,nullptr,r->left,r->top,r->right-r->left,r->bottom-r->top,SWP_NOZORDER|SWP_NOACTIVATE);
        RECT current{};
        GetClientRect(window,&current);
        if (EqualRect(&previous,&current)) layout(window);
        return 0;
    }
    case WM_SIZE: layout(window); return 0;
    case WM_SETFOCUS:
        if (canvas.hwnd) SetFocus(pending ? GetDlgItem(prompt,IDYES) : canvas.hwnd);
        return 0;
    case WM_COMMAND: command(window,LOWORD(wp)); return 0;
    case WM_CLOSE: command(window,ExitApp); return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(window,msg,wp,lp);
}
}

int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,LPWSTR,int show) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    Gdiplus::GdiplusStartupInput input;
    ULONG_PTR token=0;
    if (Gdiplus::GdiplusStartup(&token,&input,nullptr)!=Gdiplus::Ok) return 1;
    HICON icon=static_cast<HICON>(LoadImageW(instance,MAKEINTRESOURCEW(IDI_APPICON),IMAGE_ICON,
        GetSystemMetrics(SM_CXICON),GetSystemMetrics(SM_CYICON),LR_DEFAULTCOLOR));
    HICON smallIcon=static_cast<HICON>(LoadImageW(instance,MAKEINTRESOURCEW(IDI_APPICON),IMAGE_ICON,
        GetSystemMetrics(SM_CXSMICON),GetSystemMetrics(SM_CYSMICON),LR_DEFAULTCOLOR));
    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc=windowProc;
    wc.hInstance=instance;
    wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    wc.hIcon=icon;
    wc.hIconSm=smallIcon;
    wc.lpszClassName=L"QuickDiagram";
    if (!RegisterClassExW(&wc)) {
        DestroyIcon(icon);
        DestroyIcon(smallIcon);
        Gdiplus::GdiplusShutdown(token);
        return 1;
    }
    RECT area{};
    SystemParametersInfoW(SPI_GETWORKAREA,0,&area,0);
    int w=std::min(int(area.right-area.left),MulDiv(1100,GetDpiForSystem(),96));
    int h=std::min(int(area.bottom-area.top),MulDiv(720,GetDpiForSystem(),96));
    HWND window=CreateWindowW(wc.lpszClassName,L"QuickDiagram",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,
                              (area.right+area.left-w)/2,(area.bottom+area.top-h)/2,w,h,
                              nullptr,nullptr,instance,nullptr);
    if (window) {
        ShowWindow(window,show);
        UpdateWindow(window);
        MSG m{};
        while (GetMessageW(&m,nullptr,0,0)>0) {
            if (pending && IsDialogMessageW(prompt,&m)) continue;
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
    }
    UnregisterClassW(wc.lpszClassName,instance);
    DestroyIcon(icon);
    DestroyIcon(smallIcon);
    Gdiplus::GdiplusShutdown(token);
    return window ? 0 : 1;
}
