#pragma once
#include <windows.h>

enum Command { NewFile=101, OpenProject, SaveFile, ExportFile, CopyPicture };
// Child at (0,0) with width of parent. Sends WM_COMMAND with a Command to parent.
HWND createToolbar(HWND parent, HINSTANCE instance);
inline int toolbarHeight(HWND parent) { return MulDiv(52, GetDpiForWindow(parent), 96); }
