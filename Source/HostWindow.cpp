#include "HostWindow.h"

#if defined (_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <commctrl.h>
 #include <cstdlib>
 #include <algorithm>
 #pragma comment (lib, "comctl32.lib")

namespace
{
constexpr UINT_PTR hookId = 0x52454E41;     // "RENA"

LRESULT CALLBACK hookProc (HWND window, UINT message, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data)
{
    auto* onMaximise = reinterpret_cast<std::function<void()>*> (data);
    const bool zoomed = IsZoomed (window) != FALSE;
    if (! zoomed && onMaximise != nullptr && *onMaximise
        && ((message == WM_NCLBUTTONDBLCLK && w == HTCAPTION) || (message == WM_SYSCOMMAND && (w & 0xFFF0) == SC_MAXIMIZE)))
    {
        (*onMaximise)();
        return 0;
    }
    if (message == WM_NCDESTROY)
    {
        RemoveWindowSubclass (window, hookProc, id);
        delete onMaximise;
    }
    return DefSubclassProc (window, message, w, l);
}
}

void* HostWindow::topLevelOf (void* nativeChild)
{
    return nativeChild != nullptr ? (void*) GetAncestor ((HWND) nativeChild, GA_ROOT) : nullptr;
}

void* HostWindow::hook (void* nativeChild, int editorWidth, int editorHeight, std::function<void()> onMaximise)
{
    auto top = (HWND) topLevelOf (nativeChild);
    if (top == nullptr || top == (HWND) nativeChild)
        return nullptr;
    RECT inside {};
    if (! GetClientRect (top, &inside))
        return nullptr;
    // a window of the editor alone: a host's main window holding the editor among other things is left as it is
    // (a window maximised already is its own: it is the size of the screen)
    if (IsZoomed (top) == FALSE
        && (std::abs ((int) (inside.right - inside.left) - editorWidth) > 60 || std::abs ((int) (inside.bottom - inside.top) - editorHeight) > 120))
        return nullptr;
    DWORD_PTR old = 0;
    if (GetWindowSubclass (top, hookProc, hookId, &old))
    {
        RemoveWindowSubclass (top, hookProc, hookId);
        delete reinterpret_cast<std::function<void()>*> (old);
    }
    auto* data = new std::function<void()> (std::move (onMaximise));
    if (! SetWindowSubclass (top, hookProc, hookId, (DWORD_PTR) data))
    {
        delete data;
        return nullptr;
    }
    return top;
}

bool HostWindow::roomFor (void* window, int& insideWidth, int& insideHeight, int& roomWidth, int& roomHeight)
{
    auto h = (HWND) window;
    RECT outer {}, inside {};
    if (h == nullptr || ! IsWindow (h) || ! GetWindowRect (h, &outer) || ! GetClientRect (h, &inside))
        return false;
    MONITORINFO monitor {};
    monitor.cbSize = sizeof (monitor);
    if (! GetMonitorInfoW (MonitorFromWindow (h, MONITOR_DEFAULTTONEAREST), &monitor))
        return false;
    insideWidth = (int) (inside.right - inside.left);
    insideHeight = (int) (inside.bottom - inside.top);
    const int frameW = (int) (outer.right - outer.left) - insideWidth, frameH = (int) (outer.bottom - outer.top) - insideHeight;
    roomWidth = (int) (monitor.rcWork.right - monitor.rcWork.left) - frameW;
    roomHeight = (int) (monitor.rcWork.bottom - monitor.rcWork.top) - frameH;
    return insideWidth > 0 && insideHeight > 0 && roomWidth > 0 && roomHeight > 0;
}

void HostWindow::keepOnScreen (void* window)
{
    auto h = (HWND) window;
    RECT outer {};
    if (h == nullptr || ! IsWindow (h) || IsZoomed (h) || ! GetWindowRect (h, &outer))
        return;
    MONITORINFO monitor {};
    monitor.cbSize = sizeof (monitor);
    if (! GetMonitorInfoW (MonitorFromWindow (h, MONITOR_DEFAULTTONEAREST), &monitor))
        return;
    const auto& work = monitor.rcWork;
    LONG x = outer.left, y = outer.top;
    if (outer.bottom > work.bottom)
        y = std::max (work.top, y - (outer.bottom - work.bottom));
    if (outer.right > work.right)
        x = std::max (work.left, x - (outer.right - work.right));
    if (x != outer.left || y != outer.top)
        SetWindowPos (h, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

void HostWindow::unhook (void* window)
{
    DWORD_PTR data = 0;
    if (window != nullptr && IsWindow ((HWND) window) && GetWindowSubclass ((HWND) window, hookProc, hookId, &data))
    {
        RemoveWindowSubclass ((HWND) window, hookProc, hookId);
        delete reinterpret_cast<std::function<void()>*> (data);
    }
}
#else
void* HostWindow::topLevelOf (void*) { return nullptr; }
void* HostWindow::hook (void*, int, int, std::function<void()>) { return nullptr; }
void HostWindow::unhook (void*) {}
bool HostWindow::roomFor (void*, int&, int&, int&, int&) { return false; }
void HostWindow::keepOnScreen (void*) {}
#endif
