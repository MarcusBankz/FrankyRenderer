#pragma once
#include "Renderer/StatisticsRasterizer.h"
#include "Renderer/StatisticsWindowPreferences.h"
#include <functional>
#include <utility>

// All HWND operations run on the existing video window thread. The rasterizer
// owns its CPU worker; neither the window nor the worker accesses D3D11.
class DetachedStatistics
{
    HWND hwnd = nullptr;
    HINSTANCE module = nullptr;
    StatisticsRasterizer rasterizer;
    std::optional<StatisticsRasterizer::Image> image;
    std::wstring requested;
    int requestedWidth = 0, requestedHeight = 0;
    bool topmost = false, closing = false;
    std::function<bool(std::wstring&)> snapshot;
    std::function<void()> closed;
    static constexpr wchar_t ClassName[] = L"FrankyRendererDetachedStatistics";
    static constexpr UINT_PTR RefreshTimer = 1;

    void Refresh()
    {
        if (!hwnd || IsIconic(hwnd))
            return;
        const bool top = StatisticsWindowPreferences::AlwaysOnTop();
        if (top != topmost)
        {
            topmost = top;
            SetWindowPos(hwnd, top ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }
        RECT rect = {};
        GetClientRect(hwnd, &rect);
        const int width = rect.right, height = rect.bottom;
        if (width < 32 || height < 32)
            return;
        if (auto ready = rasterizer.Take(); ready && ready->viewWidth == width && ready->viewHeight == height)
        {
            // Convert the rasterizer's RGBA bitmap to opaque BGRA for GDI.
            for (size_t i = 0; i + 3 < ready->pixels.size(); i += 4)
            {
                const unsigned a = ready->pixels[i + 3];
                const unsigned r = ready->pixels[i], g = ready->pixels[i + 1], b = ready->pixels[i + 2];
                ready->pixels[i] = static_cast<unsigned char>(b * a / 255);
                ready->pixels[i + 1] = static_cast<unsigned char>(g * a / 255);
                ready->pixels[i + 2] = static_cast<unsigned char>(r * a / 255);
                ready->pixels[i + 3] = 255;
            }
            image = std::move(ready);
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        std::wstring text;
        if (!snapshot || !snapshot(text))
            return;
        if (text.empty())
            text = L"Waiting for video statistics...";
        if (text == requested && width == requestedWidth && height == requestedHeight)
            return;
        if (rasterizer.Submit(text, width, height))
        {
            requested = std::move(text);
            requestedWidth = width;
            requestedHeight = height;
        }
    }

    void Paint()
    {
        PAINTSTRUCT ps = {};
        HDC dc = BeginPaint(hwnd, &ps);
        RECT rect = {};
        GetClientRect(hwnd, &rect);
        FillRect(dc, &rect, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
        if (image)
        {
            BITMAPINFO info = {};
            info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            info.bmiHeader.biWidth = image->width;
            info.bmiHeader.biHeight = -image->height;
            info.bmiHeader.biPlanes = 1;
            info.bmiHeader.biBitCount = 32;
            info.bmiHeader.biCompression = BI_RGB;
            const double scale = std::min({1.0, double(rect.right) / image->width,
                                          double(rect.bottom) / image->height});
            StretchDIBits(dc, 0, 0, int(image->width * scale), int(image->height * scale),
                          0, 0, image->width, image->height, image->pixels.data(), &info,
                          DIB_RGB_COLORS, SRCCOPY);
        }
        else
        {
            SetBkMode(dc, TRANSPARENT);
            SetTextColor(dc, RGB(230, 230, 230));
            const wchar_t message[] = L"Waiting for video statistics...";
            DrawTextW(dc, message, -1, &rect, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        }
        EndPaint(hwnd, &ps);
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
        if (!self)
            return DefWindowProcW(window, message, w, l);
        switch (message)
        {
        case WM_TIMER:
            if (w == RefreshTimer)
                self->Refresh();
            return 0;
        case WM_SIZE:
            InvalidateRect(window, nullptr, FALSE);
            return 0;
        case WM_GETMINMAXINFO:
        {
            auto* info = reinterpret_cast<MINMAXINFO*>(l);
            info->ptMinTrackSize.x = 320;
            info->ptMinTrackSize.y = 240;
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT:
            self->Paint();
            return 0;
        case WM_KEYDOWN:
            if (w == 'J' && (GetKeyState(VK_CONTROL) & 0x8000))
            {
                if (!(l & (1LL << 30)))
                    DestroyWindow(window);
                return 0;
            }
            break;
        case WM_CLOSE:
            DestroyWindow(window);
            return 0;
        case WM_DESTROY:
            KillTimer(window, RefreshTimer);
            StatisticsWindowPreferences::SaveBounds(window);
            self->rasterizer.Reset();
            self->image.reset();
            self->requested.clear();
            self->requestedWidth = self->requestedHeight = 0;
            return 0;
        case WM_NCDESTROY:
            SetWindowLongPtrW(window, GWLP_USERDATA, 0);
            self->hwnd = nullptr;
            if (!self->closing && self->closed)
                self->closed();
            break;
        }
        return DefWindowProcW(window, message, w, l);
    }

  public:
    bool IsOpen() const { return hwnd != nullptr; }

    bool Open(HWND video, std::function<bool(std::wstring&)> read, std::function<void()> onClose)
    {
        if (hwnd)
            return true;
        snapshot = std::move(read);
        closed = std::move(onClose);
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                               reinterpret_cast<LPCWSTR>(&Proc), &module))
            return false;
        WNDCLASSW cls = {};
        cls.lpfnWndProc = Proc;
        cls.hInstance = module;
        cls.lpszClassName = ClassName;
        cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        if (!RegisterClassW(&cls) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
            return false;
        const auto bounds = StatisticsWindowPreferences::LoadBounds(video);
        topmost = StatisticsWindowPreferences::AlwaysOnTop();
        closing = true;
        const auto window = CreateWindowExW(WS_EX_TOOLWINDOW | (topmost ? WS_EX_TOPMOST : 0),
                                            ClassName, L"FrankyRenderer Statistics", WS_OVERLAPPEDWINDOW,
                                            bounds.left, bounds.top, bounds.right - bounds.left,
                                            bounds.bottom - bounds.top, nullptr, nullptr, module, this);
        closing = false;
        if (!window)
            return false;
        SetTimer(window, RefreshTimer, 250, nullptr);
        ShowWindow(window, SW_SHOWNOACTIVATE);
        Refresh();
        return true;
    }

    void Close()
    {
        closing = true;
        if (hwnd)
            DestroyWindow(hwnd);
        closing = false;
    }
};
