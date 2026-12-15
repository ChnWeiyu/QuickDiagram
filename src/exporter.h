#pragma once
#include "document.h"
#include <windows.h>

bool exportPng(const std::wstring& path, const Document& doc);
bool copyImage(HWND owner, const Document& doc);
