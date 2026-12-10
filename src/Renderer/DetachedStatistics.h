#pragma once
#include "Renderer/StatisticsWindowPreferences.h"
#include "UI/MenuTheme.h"
#include <windowsx.h>
#include <functional>
#include <utility>
#include <array>
#include <vector>
#include <cwchar>

// The detached UI uses buffered CPU drawing on the video window thread.
// Snapshot acquisition is nonblocking and no D3D11 resources are used.
class DetachedStatistics
{
    HWND hwnd = nullptr, editor = nullptr;
    WNDPROC editProc = nullptr;
    HINSTANCE module = nullptr;
    std::function<bool(std::wstring&, int&)> snapshot;
    std::function<void()> closed;
    static constexpr wchar_t ClassName[] = L"FrankyRendererDetachedStatistics";
    static constexpr UINT_PTR RefreshTimer = 1;
    bool topmost = false, closing = false, dragging = false, scrolling = false, cancelEdit = false;
    int scale = 100, opacity = 100, scroll = 0, maxScroll = 0, scrollGrab = 0;
    int restoreScroll = -1;
    DWORD collapsed = 0;
    MenuPalette palette = MenuPaletteFor(0, 0);
    HFONT normal = nullptr, bold = nullptr;
    std::wstring current;
    RECT slider = {}, percent = {}, pin = {}, close = {}, track = {}, thumb = {};
    std::array<RECT, 4> headers = {};
    std::array<std::vector<std::wstring>, 4> rows;
    int S(int n) const { return std::max(1, MulDiv(n, scale, 100)); }
    int TitleHeight() const { return S(34); }
    static bool Hit(const RECT& r, POINT p) { return PtInRect(&r, p) != FALSE; }
    static void Fill(HDC dc, RECT r, UINT32 color)
    {
        auto brush = CreateSolidBrush(MenuColorRef(color));
        FillRect(dc, &r, brush);
        DeleteObject(brush);
    }
    static void Line(HDC dc, int x, int y, int x2, int y2, UINT32 color, int width = 1)
    {
        auto pen = CreatePen(PS_SOLID, width, MenuColorRef(color));
        auto old = SelectObject(dc, pen);
        MoveToEx(dc, x, y, nullptr);
        LineTo(dc, x2, y2);
        SelectObject(dc, old);
        DeleteObject(pen);
    }
    void Fonts()
    {
        if (normal) DeleteObject(normal);
        if (bold) DeleteObject(bold);
        normal = CreateFontW(-S(15), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                             OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        bold = CreateFontW(-S(15), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                           OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    }
    void Text(HDC dc, const std::wstring& value, RECT rect, UINT32 color, bool strong = false,
              UINT flags = DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS)
    {
        auto old = SelectObject(dc, strong ? bold : normal);
        SetTextColor(dc, MenuColorRef(color));
        SetBkMode(dc, TRANSPARENT);
        DrawTextW(dc, value.c_str(), int(value.size()), &rect, flags | DT_NOPREFIX);
        SelectObject(dc, old);
    }
    void Parse()
    {
        for (auto& group : rows) group.clear();
        int group = 0;
        for (size_t at = 0; at < current.size();)
        {
            auto end = current.find(L'\n', at);
            if (end == current.npos) end = current.size();
            auto line = current.substr(at, end - at);
            at = end + 1;
            if (!line.empty() && line[0] == L'\x01')
            {
                const auto name = line.substr(1);
                if (name == L"Display") group = 0;
                else if (name == L"Video") group = 1;
                else if (name == L"Processing") group = 2;
                else if (name == L"Performance") group = 3;
            }
            else if (!line.empty()) rows[group].push_back(std::move(line));
        }
    }
    void Layout()
    {
        RECT r = {};
        GetClientRect(hwnd, &r);
        const int w = r.right, h = TitleHeight(), button = S(28);
        close = {w - button, 0, w, h};
        pin = {w - 2 * button, 0, w - button, h};
        percent = {pin.left - S(52), 0, pin.left - S(8), h};
        slider = {percent.left - S(76), h / 2 - S(8), percent.left - S(8), h / 2 + S(8)};
        int total = S(8);
        for (int k = 0; k < 4; ++k)
            total += S(30) + ((collapsed & (1UL << k)) ? 0 : int(rows[k].size()) * S(24)) + S(8);
        if (current.empty()) total += S(32);
        maxScroll = std::max(0, total - std::max(0, int(r.bottom) - h));
        scroll = std::clamp(scroll, 0, maxScroll);
        const int right = w - S(8) - (maxScroll ? S(12) : 0);
        int y = h + S(8) - scroll;
        for (int k = 0; k < 4; ++k)
        {
            headers[k] = {S(8), y, right, y + S(30)};
            y += S(30) + ((collapsed & (1UL << k)) ? 0 : int(rows[k].size()) * S(24)) + S(8);
        }
        track = {w - S(10), h + S(3), w - S(3), std::max(h + S(4), int(r.bottom) - S(3))};
        const int length = track.bottom - track.top;
        const int visible = std::max(1, int(r.bottom) - h);
        const int thumbHeight = std::min(length, std::max(S(16), MulDiv(length, visible, visible + maxScroll)));
        const int offset = maxScroll ? MulDiv(length - thumbHeight, scroll, maxScroll) : 0;
        thumb = {track.left, track.top + offset, track.right, track.top + offset + thumbHeight};
        if (editor) MoveWindow(editor, percent.left, S(3), percent.right - percent.left, h - S(6), TRUE);
    }
    void Redraw()
    {
        Layout();
        InvalidateRect(hwnd, nullptr, FALSE);
    }
    void Opacity(int value)
    {
        opacity = std::clamp(value, 30, 100);
        SetLayeredWindowAttributes(hwnd, 0, BYTE(MulDiv(opacity, 255, 100)), LWA_ALPHA);
        Redraw();
    }
    void SaveOpacity() { StatisticsWindowPreferences::Write(L"StatisticsOpacity", DWORD(opacity)); }
    void SliderAt(int x)
    {
        Opacity(30 + MulDiv(std::clamp(x - int(slider.left), 0, int(slider.right - slider.left)),
                            70, std::max(1, int(slider.right - slider.left))));
    }
    void Pin(bool value)
    {
        topmost = value;
        SetWindowPos(hwnd, value ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        Redraw();
    }
    void Refresh()
    {
        if (!hwnd || IsIconic(hwnd)) return;
        const auto theme = StatisticsWindowPreferences::Read(L"Theme", 0);
        const auto accent = StatisticsWindowPreferences::Read(L"Accent", 0);
        const auto next = MenuPaletteFor(int(std::min(theme, 4UL)), int(std::min(accent, 6UL)));
        bool changed = next.app != palette.app || next.accent != palette.accent;
        palette = next;
        const bool top = StatisticsWindowPreferences::AlwaysOnTop();
        if (top != topmost) Pin(top);
        std::wstring text;
        int nextScale = scale;
        if (snapshot && snapshot(text, nextScale))
        {
            if (text != current)
            {
                current = std::move(text);
                Parse();
                if (restoreScroll >= 0 && !current.empty())
                {
                    scroll = restoreScroll;
                    restoreScroll = -1;
                }
                changed = true;
            }
            if (scale != nextScale)
            {
                scale = nextScale;
                Fonts();
                if (editor) SendMessageW(editor, WM_SETFONT, WPARAM(normal), TRUE);
                changed = true;
            }
        }
        if (changed) Redraw();
    }
    void DrawRow(HDC dc, const std::wstring& line, RECT r)
    {
        r.left += S(12);
        r.right -= S(10);
        if (line[0] == L'\x01')
        {
            Text(dc, line.substr(1), r, palette.accent, true);
            return;
        }
        auto value = line;
        const auto tab = line.find(L'\t');
        if (tab != line.npos)
        {
            RECT label = r;
            label.right = r.left + std::min(S(190), int(r.right - r.left) / 3);
            Text(dc, line.substr(0, tab), label, palette.textMuted);
            r.left = label.right + S(6);
            value = line.substr(tab + 1);
        }
        // Keep the original inline warning markers and their order.
        auto old = SelectObject(dc, normal);
        SetBkMode(dc, TRANSPARENT);
        int x = r.left;
        UINT32 color = palette.textMain;
        for (size_t at = 0; at < value.size();)
        {
            if (value[at] == L'\x02' && at + 1 < value.size())
            {
                const auto code = value[at + 1];
                color = code == L'r' ? (palette.light ? 0xA82620 : 0xEB9B91)
                       : code == L'y' ? (palette.light ? 0x805900 : 0xE1CD9B) : palette.textMain;
                at += 2;
                continue;
            }
            auto end = value.find(L'\x02', at);
            if (end == value.npos) end = value.size();
            if (end == at) break;
            auto part = value.substr(at, end - at);
            RECT segment = {x, r.top, r.right, r.bottom};
            Text(dc, part, segment, color);
            SIZE extent = {};
            GetTextExtentPoint32W(dc, part.c_str(), int(part.size()), &extent);
            x += extent.cx;
            at = end;
            if (x >= r.right) break;
        }
        SelectObject(dc, old);
    }
    void Paint()
    {
        PAINTSTRUCT ps = {};
        HDC target = BeginPaint(hwnd, &ps);
        RECT r = {};
        GetClientRect(hwnd, &r);
        HDC buffer = CreateCompatibleDC(target);
        HBITMAP bitmap = buffer ? CreateCompatibleBitmap(target, r.right, r.bottom) : nullptr;
        HDC dc = bitmap ? buffer : target;
        HGDIOBJ old = bitmap ? SelectObject(buffer, bitmap) : nullptr;
        Fill(dc, r, palette.app);
        const int h = TitleHeight();
        const int saved = SaveDC(dc);
        IntersectClipRect(dc, 0, h, r.right, r.bottom);
        const wchar_t* names[] = {L"Display", L"Video", L"Processing", L"Performance"};
        for (int k = 0; k < 4; ++k)
        {
            RECT head = headers[k], body = head;
            const bool open = !(collapsed & (1UL << k));
            body.bottom += open ? int(rows[k].size()) * S(24) : 0;
            Fill(dc, body, palette.card);
            Fill(dc, head, palette.cardHeader);
            Fill(dc, {head.left + S(5), head.top + S(7), head.left + S(8), head.bottom - S(7)}, palette.accent);
            Text(dc, names[k], {head.left + S(14), head.top, head.right - S(22), head.bottom}, palette.textMain, true);
            const int x = head.right - S(13), y = (head.top + head.bottom) / 2, d = S(4);
            Line(dc, x - d, y + (open ? d : -d), x, y + (open ? -d : d), palette.textMuted, S(2));
            Line(dc, x, y + (open ? -d : d), x + d, y + (open ? d : -d), palette.textMuted, S(2));
            if (open)
            {
                int yRow = head.bottom;
                for (const auto& line : rows[k])
                {
                    if (yRow + S(24) > h && yRow < r.bottom)
                        DrawRow(dc, line, {head.left, yRow, head.right, yRow + S(24)});
                    yRow += S(24);
                }
            }
        }
        if (current.empty())
        {
            const int y = headers[3].bottom + ((collapsed & (1UL << 3)) ? 0 : int(rows[3].size()) * S(24)) + S(8);
            Text(dc, L"Waiting for video statistics...", {S(12), y, r.right - S(12), y + S(24)}, palette.textMuted);
        }
        if (maxScroll)
        {
            Fill(dc, track, palette.input);
            Fill(dc, thumb, palette.accent);
        }
        RestoreDC(dc, saved);
        Fill(dc, {0, 0, r.right, h}, palette.app);
        Text(dc, L"Statistics", {S(8), 0, slider.left - S(4), h}, palette.textMain, true);
        const int cy = h / 2, sx = slider.left + MulDiv(slider.right - slider.left, opacity - 30, 70);
        Line(dc, slider.left, cy, slider.right, cy, palette.toggleOff, S(3));
        Line(dc, slider.left, cy, sx, cy, palette.accent, S(3));
        auto brush = CreateSolidBrush(MenuColorRef(palette.sliderThumb));
        auto oldBrush = SelectObject(dc, brush);
        auto oldPen = SelectObject(dc, GetStockObject(NULL_PEN));
        Ellipse(dc, sx - S(5), cy - S(5), sx + S(5), cy + S(5));
        SelectObject(dc, oldPen);
        SelectObject(dc, oldBrush);
        DeleteObject(brush);
        if (!editor)
            Text(dc, std::to_wstring(opacity) + L"%", percent, palette.textMain, false,
                 DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        const int px = (pin.left + pin.right) / 2, d = S(5);
        const auto pc = topmost ? palette.accent : palette.textMuted;
        if (topmost) Fill(dc, {pin.left + S(2), S(3), pin.right - S(2), h - S(3)}, palette.activeBg);
        Line(dc, px - d, cy - d, px + d, cy - d, pc, S(2));
        Line(dc, px - d / 2, cy - d, px - d / 2, cy, pc);
        Line(dc, px + d / 2, cy - d, px + d / 2, cy, pc);
        Line(dc, px - d, cy, px + d, cy, pc, S(2));
        Line(dc, px, cy, px, cy + S(8), pc);
        const int cx = (close.left + close.right) / 2;
        Line(dc, cx - d, cy - d, cx + d, cy + d, palette.textMain, S(2));
        Line(dc, cx + d, cy - d, cx - d, cy + d, palette.textMain, S(2));
        Line(dc, 0, h - 1, r.right, h - 1, palette.border);
        if (bitmap)
        {
            BitBlt(target, 0, 0, r.right, r.bottom, buffer, 0, 0, SRCCOPY);
            SelectObject(buffer, old);
            DeleteObject(bitmap);
        }
        if (buffer) DeleteDC(buffer);
        EndPaint(hwnd, &ps);
    }
    void EndEdit(bool apply)
    {
        if (!editor) return;
        HWND edit = editor;
        editor = nullptr;
        if (apply)
        {
            wchar_t text[16] = {};
            GetWindowTextW(edit, text, 16);
            wchar_t* end = nullptr;
            const long value = wcstol(text, &end, 10);
            if (end != text && *end == 0)
            {
                Opacity(int(std::clamp(value, 30L, 100L)));
                SaveOpacity();
            }
        }
        DestroyWindow(edit);
        Redraw();
    }
    static LRESULT CALLBACK Edit(HWND window, UINT msg, WPARAM w, LPARAM l)
    {
        auto self = reinterpret_cast<DetachedStatistics*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (msg == WM_KEYDOWN && (w == VK_RETURN || w == VK_ESCAPE))
        {
            self->EndEdit(w == VK_RETURN);
            SetFocus(self->hwnd);
            return 0;
        }
        return CallWindowProcW(self->editProc, window, msg, w, l);
    }
    void StartEdit()
    {
        if (editor) return;
        editor = CreateWindowExW(0, L"EDIT", std::to_wstring(opacity).c_str(),
                                WS_CHILD | WS_VISIBLE | ES_CENTER | ES_NUMBER | ES_AUTOHSCROLL,
                                percent.left, S(3), percent.right - percent.left, TitleHeight() - S(6),
                                hwnd, nullptr, module, nullptr);
        if (!editor) return;
        SetWindowLongPtrW(editor, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
        editProc = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(editor, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&Edit)));
        SendMessageW(editor, WM_SETFONT, WPARAM(normal), TRUE);
        SendMessageW(editor, EM_LIMITTEXT, 3, 0);
        SetFocus(editor);
        SendMessageW(editor, EM_SETSEL, 0, -1);
    }
    static LRESULT CALLBACK Proc(HWND window, UINT message, WPARAM w, LPARAM l)
    {
        auto* self = reinterpret_cast<DetachedStatistics*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (message == WM_NCCREATE)
        {
            self = static_cast<DetachedStatistics*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
            self->hwnd = window;
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        if (!self) return DefWindowProcW(window, message, w, l);
        switch (message)
        {
        case WM_NCCALCSIZE: return 0;
        case WM_NCPAINT: return 0;
        case WM_NCACTIVATE:
            return DefWindowProcW(window, message, w, -1);
        case WM_NCHITTEST:
        {
            POINT p = {GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            ScreenToClient(window, &p);
            RECT r = {};
            GetClientRect(window, &r);
            const int edge = 5;
            const bool left = p.x < edge, right = p.x >= r.right - edge;
            const bool top = p.y < edge, bottom = p.y >= r.bottom - edge;
            if (top) return left ? HTTOPLEFT : right ? HTTOPRIGHT : HTTOP;
            if (bottom) return left ? HTBOTTOMLEFT : right ? HTBOTTOMRIGHT : HTBOTTOM;
            if (left) return HTLEFT;
            if (right) return HTRIGHT;
            if (p.y < self->TitleHeight() && p.x < self->slider.left - self->S(4)) return HTCAPTION;
            return HTCLIENT;
        }
        case WM_TIMER:
            if (w == RefreshTimer) self->Refresh();
            return 0;
        case WM_SIZE:
            self->Redraw();
            return 0;
        case WM_GETMINMAXINFO:
        {
            auto* info = reinterpret_cast<MINMAXINFO*>(l);
            info->ptMinTrackSize.x = self->S(270);
            info->ptMinTrackSize.y = self->S(85);
            return 0;
        }
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: self->Paint(); return 0;
        case WM_COMMAND:
            if (self->editor && reinterpret_cast<HWND>(l) == self->editor && HIWORD(w) == EN_KILLFOCUS)
                self->EndEdit(true);
            return 0;
        case WM_MOUSEWHEEL:
            self->scroll -= GET_WHEEL_DELTA_WPARAM(w) * self->S(72) / WHEEL_DELTA;
            self->Redraw();
            return 0;
        case WM_LBUTTONDOWN:
        {
            POINT p = {GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            if (Hit(self->close, p)) { DestroyWindow(window); return 0; }
            if (Hit(self->pin, p))
            {
                self->Pin(!self->topmost);
                StatisticsWindowPreferences::SetAlwaysOnTop(self->topmost);
            }
            else if (Hit(self->percent, p)) self->StartEdit();
            else if (Hit(self->slider, p))
            {
                self->dragging = true;
                SetCapture(window);
                self->SliderAt(p.x);
            }
            else if (self->maxScroll && Hit(self->track, p))
            {
                if (!Hit(self->thumb, p))
                {
                    self->scroll += p.y < self->thumb.top ? -self->S(120) : self->S(120);
                    self->Redraw();
                }
                else
                {
                    self->scrolling = true;
                    self->scrollGrab = p.y - self->thumb.top;
                    SetCapture(window);
                }
            }
            else if (p.y >= self->TitleHeight())
                for (int k = 0; k < 4; ++k)
                    if (Hit(self->headers[k], p))
                    {
                        self->collapsed ^= 1UL << k;
                        StatisticsWindowPreferences::Write(L"StatisticsCollapsedV4", self->collapsed);
                        self->Redraw();
                        break;
                    }
            return 0;
        }
        case WM_MOUSEMOVE:
            if (self->dragging) self->SliderAt(GET_X_LPARAM(l));
            if (self->scrolling)
            {
                const int length = self->track.bottom - self->track.top - (self->thumb.bottom - self->thumb.top);
                self->scroll = MulDiv(GET_Y_LPARAM(l) - self->scrollGrab - self->track.top,
                                      self->maxScroll, std::max(1, length));
                self->Redraw();
            }
            return 0;
        case WM_LBUTTONUP:
            if (self->dragging || self->scrolling) ReleaseCapture();
            return 0;
        case WM_CAPTURECHANGED:
            if (self->dragging) self->SaveOpacity();
            self->dragging = self->scrolling = false;
            return 0;
        case WM_KEYDOWN:
            if (w == 'J' && (GetKeyState(VK_CONTROL) & 0x8000))
            {
                if (!(l & (1LL << 30))) DestroyWindow(window);
                return 0;
            }
            break;
        case WM_CLOSE: DestroyWindow(window); return 0;
        case WM_DESTROY:
            KillTimer(window, RefreshTimer);
            self->EndEdit(true);
            self->SaveOpacity();
            StatisticsWindowPreferences::Write(L"StatisticsScroll", DWORD(self->restoreScroll >= 0 ? self->restoreScroll : self->scroll));
            StatisticsWindowPreferences::SaveBounds(window);
            self->current.clear();
            self->Parse();
            if (self->normal) DeleteObject(self->normal);
            if (self->bold) DeleteObject(self->bold);
            self->normal = self->bold = nullptr;
            return 0;
        case WM_NCDESTROY:
            SetWindowLongPtrW(window, GWLP_USERDATA, 0);
            self->hwnd = nullptr;
            if (!self->closing && self->closed) self->closed();
            break;
        }
        return DefWindowProcW(window, message, w, l);
    }

  public:
    bool IsOpen() const { return hwnd != nullptr; }
    bool Open(HWND video, std::function<bool(std::wstring&, int&)> read, std::function<void()> onClose)
    {
        if (hwnd) return true;
        snapshot = std::move(read);
        closed = std::move(onClose);
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                               reinterpret_cast<LPCWSTR>(&Proc), &module)) return false;
        WNDCLASSW cls = {};
        cls.lpfnWndProc = Proc;
        cls.hInstance = module;
        cls.lpszClassName = ClassName;
        cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        if (!RegisterClassW(&cls) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;
        const auto bounds = StatisticsWindowPreferences::LoadBounds(video);
        topmost = StatisticsWindowPreferences::AlwaysOnTop();
        const DWORD oldCollapsed = StatisticsWindowPreferences::Read(L"StatisticsCollapsed", 0) & 7;
        const DWORD migrated = (oldCollapsed & 1) | ((oldCollapsed & 2) ? 6 : 0) | ((oldCollapsed & 4) << 1);
        collapsed = StatisticsWindowPreferences::Read(L"StatisticsCollapsedV4", migrated) & 15;
        opacity = int(std::clamp(StatisticsWindowPreferences::Read(L"StatisticsOpacity", 100), 30UL, 100UL));
        scroll = 0;
        restoreScroll = int(std::min(StatisticsWindowPreferences::Read(L"StatisticsScroll", 0), 100000UL));
        Fonts();
        closing = true;
        const auto window = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_LAYERED | (topmost ? WS_EX_TOPMOST : 0),
                                            ClassName, L"Statistics", WS_POPUP | WS_THICKFRAME | WS_SYSMENU,
                                            bounds.left, bounds.top, bounds.right - bounds.left,
                                            bounds.bottom - bounds.top, nullptr, nullptr, module, this);
        closing = false;
        if (!window)
        {
            if (normal) DeleteObject(normal);
            if (bold) DeleteObject(bold);
            normal = bold = nullptr;
            return false;
        }
        Opacity(opacity);
        Refresh();
        SetTimer(window, RefreshTimer, 250, nullptr);
        ShowWindow(window, SW_SHOWNOACTIVATE);
        return true;
    }
    void Close()
    {
        closing = true;
        if (hwnd) DestroyWindow(hwnd);
        closing = false;
    }
};
