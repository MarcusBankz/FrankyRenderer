#pragma once
#include "Settings/SettingsStore.h"

namespace StatisticsWindowPreferences
{
inline std::wstring Key()
{
    return SettingsStore::Root() + L"\\Appearance";
}

inline DWORD Read(const wchar_t* name, DWORD fallback)
{
    DWORD value = 0, size = sizeof(value);
    return SettingsStore::Get(Key(), name, REG_DWORD, &value, &size) == ERROR_SUCCESS && size == sizeof(value)
               ? value
               : fallback;
}

inline void Write(const wchar_t* name, DWORD value)
{
    SettingsStore::Put(Key(), name, REG_DWORD, &value, sizeof(value));
}

inline bool Detached() { return Read(L"StatisticsDetached", 1) != 0; }
inline void SetDetached(bool value) { Write(L"StatisticsDetached", value ? 1 : 0); }
inline bool AlwaysOnTop() { return Read(L"StatisticsAlwaysOnTop", 0) != 0; }
inline void SetAlwaysOnTop(bool value) { Write(L"StatisticsAlwaysOnTop", value ? 1 : 0); }

inline RECT LoadBounds(HWND video)
{
    RECT work = {};
    MONITORINFO monitor = {sizeof(monitor)};
    if (GetMonitorInfoW(MonitorFromWindow(video, MONITOR_DEFAULTTONEAREST), &monitor))
        work = monitor.rcWork;
    else
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    const int width = int(std::clamp(Read(L"StatisticsWidth", 760), 320UL, 4000UL));
    const int height = int(std::clamp(Read(L"StatisticsHeight", 900), 240UL, 4000UL));
    const LONG left = static_cast<LONG>(Read(L"StatisticsX", DWORD(work.left + 24)));
    const LONG top = static_cast<LONG>(Read(L"StatisticsY", DWORD(work.top + 24)));
    RECT bounds = {left, top, left + width, top + height};
    monitor = {sizeof(monitor)};
    GetMonitorInfoW(MonitorFromRect(&bounds, MONITOR_DEFAULTTONEAREST), &monitor);
    work = monitor.rcWork;
    const LONG w = std::min<LONG>(width, work.right - work.left);
    const LONG h = std::min<LONG>(height, work.bottom - work.top);
    bounds.left = std::clamp(bounds.left, work.left, work.right - w);
    bounds.top = std::clamp(bounds.top, work.top, work.bottom - h);
    bounds.right = bounds.left + w;
    bounds.bottom = bounds.top + h;
    return bounds;
}

inline void SaveBounds(HWND hwnd)
{
    WINDOWPLACEMENT placement = {sizeof(placement)};
    RECT bounds = {};
    if (IsIconic(hwnd) || IsZoomed(hwnd))
    {
        if (!GetWindowPlacement(hwnd, &placement))
            return;
        bounds = placement.rcNormalPosition;
    }
    else if (!GetWindowRect(hwnd, &bounds))
        return;
    if (bounds.right <= bounds.left || bounds.bottom <= bounds.top)
        return;
    SettingsStore::Batch batch;
    Write(L"StatisticsX", DWORD(bounds.left));
    Write(L"StatisticsY", DWORD(bounds.top));
    Write(L"StatisticsWidth", DWORD(bounds.right - bounds.left));
    Write(L"StatisticsHeight", DWORD(bounds.bottom - bounds.top));
}
}
