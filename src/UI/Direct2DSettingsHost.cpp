#include "UI/Direct2DSettingsHost.h"
#include "Settings/SettingsLayout.h"
#include "Settings/SettingsIni.h"
#include "Settings/SettingsBackup.h"
#include "Settings/LiveSettings.h"
#include "UI/MenuTheme.h"
#include "UI/Translation.h"
#include "Settings/QualityPresets.h"
#include "Renderer/QualityBenchmark.h"
#include <thread>
#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>
#include <vector>
#include <string>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <memory>
#include <unordered_map>
#include <mutex>
#include <map>
#include <type_traits>
#include <commdlg.h>
#include <commctrl.h>
#include <windowsx.h>
#include <cerrno>
#include "UI/ChoicePopup.h"
#include <shellapi.h>
#include <uxtheme.h>
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "uxtheme.lib")
#include "Renderer/StatisticsWindowPreferences.h"

#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwrite.lib")

using Microsoft::WRL::ComPtr;
#include "UI/GlassSidebar.h"

#include "UI/Direct2DSettingsModel.h"
#include "UI/ProfilePage.h"
#include "UI/ShortcutsPage.h"

// Animation timer. Windows rounds timers up to its tick (15.6 ms unless a
// program raises the timer resolution): 16 ms would wait two ticks, about
// 32 frames per second; 10 ms (the shortest timer) fires every tick.
static constexpr UINT AnimationTick = USER_TIMER_MINIMUM;

// Menu texts outside the settings model, for the translation template.
static std::wstring KeyText(const std::wstring& name);

static constexpr const wchar_t* MenuTexts[] = {L"Key name: Ctrl",
                                               L"Key name: Alt",
                                               L"Key name: Shift",
                                               L"Key name: Space",
                                               L"Key name: Enter",
                                               L"Key name: Tab",
                                               L"Key name: Backspace",
                                               L"Key name: Left",
                                               L"Key name: Right",
                                               L"Key name: Up",
                                               L"Key name: Down",
                                               L"Key name: Page Up",
                                               L"Key name: Page Down",
                                               L"Key name: Home",
                                               L"Key name: End",
                                               L"Key name: Insert",
                                               L"Key name: Delete",
                                               L"Next",
                                               L"On/Off",
                                               L"not available",
                                               L"Press the keys…",
                                               L"None",
                                               L"%s is already used by \"%s\".",
                                               L"On",
                                               L"Off",
                                               L"Shaders",
                                               L"Quality",
                                               L"Custom",
                                               L"Automatic",
                                               L"Picture Controls",
                                               L"Reset",
                                               L"Image Analysis",
                                               L"Smooth Motion",
                                               L"Debanding",
                                               L"Adaptive Sharpen",
                                               L"Black Bar Detection",
                                               L"LUT",
                                               L"No LUT in the video folder",
                                               L"Several LUTs in the video folder",
                                               L"LUT in the video folder unreadable",
                                               L"At %sp this display offers %s Hz.",
                                               L"No 23 or 24 Hz mode, so films cannot switch here.",
                                               L"Other resolutions: %s.",
                                               L"Delete profile?",
                                               L"\"%s\" and its settings will be removed.",
                                               L"Cancel",
                                               L"Delete",
                                               L"Profile",
                                               L"The menu now shows \"%s\". Changes on all pages go into the profile.",
                                               L"Main",
                                               L"Reset all settings of the profile \"%s\" to neutral values?",
                                               L"The profile has neutral settings again.",
                                               L"This folder already belongs to the profile \"%s\".",
                                               L"This Blu-ray ISO already belongs to the profile \"%s\".",
                                               L"No Blu-ray ISO is playing.",
                                               L"This file already belongs to the profile \"%s\".",
                                               L"No file is playing.",
                                               L"Could not save the profile.",
                                               L"Your own settings.",
                                               L"None saved yet.",
                                               L"Display",
                                               L"Rename",
                                               L"Reset Page",
                                               L"Reset Shader",
                                               L"Input",
                                               L"Luma",
                                               L"Chroma",
                                               L"Image",
                                               L"Before Scaling",
                                               L"After Scaling",
                                               L"Output",
                                               L"Saved",
                                               L"Save (%d)",
                                               L"Search settings",
                                               L"Search Results",
                                               L"Matching settings for: \"%s\"",
                                               L"No settings matching this term found.",
                                               L"Visible Shader Rows",
                                               L"All Off",
                                               L"Settings saved.",
                                               L"Could not save settings.",
                                               L"Select an ICC profile file first.",
                                               L"Select a 3D LUT file first.",
                                               L"Select an HDR 3D LUT file first.",
                                               L"Value or combination is outside the supported range.",
                                               L"Could not open the INI file dialog.",
                                               L"All settings exported.",
                                               L"All settings imported.",
                                               L"Replace all settings with the ones in this file?",
                                               L"All display profiles imported.",
                                               L"INI imported. Select Save to keep it.",
                                               L"INI settings imported.",
                                               L"Could not apply INI settings. Check external ICC and LUT files.",
                                               L"Could not read display profiles.",
                                               L"Enter a display name (1 to 80 characters).",
                                               L"Enter a number within the supported range.",
                                               L"Automatic (Windows)",
                                               L"English",
                                               L"Quality",
                                               L"Custom",
                                               L"Measured",
                                               L"Measuring…",
                                               L"Measure this PC",
                                               L"Picks the best settings for this PC.",
                                               L"Measured: %s (%.1f of %.1f ms)",
                                               L"Measured: same as %s (%.1f of %.1f ms)",
                                               L"Could not measure this display.",
                                               L"Measurement failed.",
                                               L"Reset All",
                                               L"Range",
                                               L"Reset Shortcuts",
                                               L"Remove all shortcuts? Ctrl+J stays for the statistics.",
                                               L"Reset all settings for this display to their defaults? Theme and "
                                               L"language stay.",
                                               L"All settings reset to defaults."};

// Translates everything the settings model only displays. Page names, card
// titles and tab names stay English here: the menu logic uses them as
// identifiers, so they are translated when drawn.
static void TranslatePages(std::vector<D2DPage>& pages)
{
    for (auto& page : pages)
    {
        page.subtitle = Tr(page.subtitle);
        for (auto& card : page.cards)
        {
            card.subtitle = Tr(card.subtitle);
            for (auto& c : card.controls)
            {
                c.id = c.name;
                c.name = Tr(c.name);
                // Some descriptions append live details on a new line, e.g. the
                // display modes a monitor offers; translate the text before them.
                const auto lineBreak = c.desc.find(L'\n');
                const auto whole = Tr(c.desc);
                c.desc = whole != c.desc || lineBreak == std::wstring::npos
                             ? whole
                             : Tr(c.desc.substr(0, lineBreak)) + c.desc.substr(lineBreak);
                c.placeholder = Tr(c.placeholder);
                c.invalidText = Tr(c.invalidText);
                c.actionLabel = Tr(c.actionLabel);
                for (auto& choice : c.choices)
                {
                    choice.label = Tr(choice.label);
                    choice.description = Tr(choice.description);
                }
                if (c.detail)
                    c.detail = [detail = c.detail] { return Tr(detail()); };
            }
        }
    }
}

// The native search field inside the drawn header search box.
static D2D1_RECT_F SearchEditRect(const D2D1_RECT_F& box)
{
    return D2D1::RectF(box.left + 32, box.top + 7, box.right - 30, box.bottom - 6);
}

// Decimal places for a slider value, from its step: 0.01 gives two, 1 none.
// The display shows at most two; typing shows the full step precision.
static int SliderDecimals(const D2DControl& c, bool editing = false)
{
    if (c.kind == ControlKind::SliderInt || c.stepVal >= 1.f)
        return 0;
    const int step = c.stepVal > 0 ? std::clamp(int(std::ceil(-std::log10(c.stepVal) - 1e-4)), 0, 4) : 3;
    return editing ? step : std::min(step, 2);
}

static float SliderFraction(const D2DControl& c, float value)
{
    const double low = c.minVal, high = c.maxVal;
    if (c.logarithmic && high > low)
        return float(std::log1p(std::clamp(double(value), low, high) - low) / std::log1p(high - low));
    return high > low ? float(std::clamp((double(value) - low) / (high - low), 0., 1.)) : 0.f;
}

static float SliderValue(const D2DControl& c, float fraction)
{
    const double low = c.minVal, high = c.maxVal;
    if (fraction <= 0)
        return c.minVal;
    if (fraction >= 1)
        return c.maxVal;
    if (c.logarithmic && high > low)
        return float(std::clamp(low + std::expm1(double(fraction) * std::log1p(high - low)), low, high));
    return float(low + std::clamp(double(fraction), 0., 1.) * (high - low));
}

static std::wstring NumberText(const D2DControl& control, float value, bool range = false)
{
    wchar_t text[64];
    const int minimumDecimals = range && control.kind == ControlKind::SliderFloat && control.stepVal < 1.f &&
                                        value != 0 && std::abs(value) < 10.f
                                    ? 1
                                    : 0;
    swprintf_s(text, L"%.*f", std::max(minimumDecimals, SliderDecimals(control, true)), double(value));
    std::wstring result(text);
    const auto point = result.find(L'.');
    if (point != std::wstring::npos)
    {
        while (result.ends_with(L"0") && result.size() > point + 1 + size_t(minimumDecimals))
            result.pop_back();
        if (result.ends_with(L"."))
            result.pop_back();
    }
    if (result.starts_with(L"-0") && result.find_first_not_of(L"-0.") == std::wstring::npos)
        result.erase(0, 1);
    return result;
}

static float NumberStep(const D2DControl& control)
{
    const float step = control.stepVal > 0 ? control.stepVal : 1.f;
    if (control.kind == ControlKind::SliderInt || step >= 1.f)
        return step;
    return step < .01f ? step * 10.f : step * 5.f;
}

static float AdjustedNumber(const D2DControl& control, int direction, int multiplier = 1)
{
    double value = double(control.Value()) + direction * double(NumberStep(control)) * multiplier;
    if (control.stepVal > 0)
        value = std::round(value / double(control.stepVal)) * double(control.stepVal);
    return float(std::clamp(value, double(control.minVal), double(control.maxVal)));
}

// Hit-test region helper
struct HitRegion
{
    enum Type
    {
        None,
        NavItem,
        Toggle,
        Slider,
        DropdownHeader,
        SearchBox,
        SearchClearBtn,
        ResetBtn,
        ResetAllBtn,
        ApplyBtn,
        DisplayProfile,
        QualityPresetBtn,
        ProfileSelectBtn,
        RenameDisplay,
        Number,
        Decrement,
        Increment,
        Action,
        ResetValue,
        Scrollbar,
        ShaderSearch,
        ShaderSearchClear,
        ShaderFilter,
        ShaderAllOff,
        ShaderTest,
        PopupOpacity,
        PopupPin,
        PopupClose,
        PopupDrag,
        ShaderItem,
        ShaderToggle,
        ShaderFavorite,
        ShaderOptions,
        TabClose,
        ChoiceTab,
        CardTab,
        Shortcut,
        ShortcutClear
    } type = None;

    D2D1_RECT_F rect = {};
    int pageIndex = -1;
    D2DControl* pControl = nullptr;
    D2D1_RECT_F trackRect = {};
};

#include <cwctype>

static bool MatchesFilter(const std::wstring& text, const std::wstring& query)
{
    size_t start = 0;
    while (start < query.size())
    {
        while (start < query.size() && iswspace(query[start]))
            start++;
        if (start == query.size())
            break;
        size_t end = start;
        while (end < query.size() && !iswspace(query[end]))
            end++;
        const auto term = query.substr(start, end - start);
        if (std::search(text.begin(),
                        text.end(),
                        term.begin(),
                        term.end(),
                        [](wchar_t a, wchar_t b) { return towlower(a) == towlower(b); }) == text.end())
            return false;
        start = end;
    }
    return true;
}

static bool
ControlMatches(const D2DControl& control, const D2DCard& card, const D2DPage& page, const std::wstring& query)
{
    return MatchesFilter(page.name + L" " + Tr(page.name) + L" " + card.title + L" " + Tr(card.title) + L" " +
                             control.id + L" " + control.name + L" " + control.desc,
                         query);
}

static bool SearchShows(const D2DControl& control, const D2DCard& card, const D2DPage& page, const std::wstring& query)
{
    if (control.hidden)
        return control.searchByCard && MatchesFilter(card.title + L" " + Tr(card.title), query);
    return ControlMatches(control, card, page, query);
}

// Merge only parameter slots changed by a particular editor. The enable flag
// and chain order belong to the shader list, not to this parameter delta.
// Keeping the override bit as well as the value preserves Reset semantics.
static bool MergeShaderParameterDelta(PlaceboSettings& target, const PlaceboSettings& before,
                                      const PlaceboSettings& after, int id, bool conditional = false)
{
    auto& dst = target.userShaders.shaders[id];
    const auto& old = before.userShaders.shaders[id];
    const auto& next = after.userShaders.shaders[id];
    bool changed = false;
    for (int i = 0; i < ShaderCatalog[id].count && i < 32; ++i)
    {
        const auto bit = 1u << i;
        if (((old.overrides ^ next.overrides) & bit) || old.values[i] != next.values[i])
        {
            if (conditional && (((dst.overrides ^ old.overrides) & bit) || dst.values[i] != old.values[i]))
                continue;
            dst.overrides = (dst.overrides & ~bit) | (next.overrides & bit);
            dst.values[i] = next.values[i];
            changed = true;
        }
    }
    return changed;
}

class Direct2DHostWindow
{
  public:
    HWND m_hwnd = nullptr;
    // The settings the controls edit: with a profile shown, the normal settings
    // with it on top. Direct2DSettingsHost::Save gives the normal settings.
    PlaceboSettings* m_pSettings = nullptr;
    bool m_standalone = false;
    bool m_shaderOnly = false;
    // A parameter-only host shares the normal card renderer, not the shader list.
    int m_parameterShader = -1;
    bool ParameterOnly() const { return m_parameterShader >= 0; }
    std::unordered_map<int, HWND> m_parameterWindows;
    void OpenShaderParameters(int id);
    void CloseShaderParameters();
    static LRESULT CALLBACK ParameterFrameProc(HWND, UINT, WPARAM, LPARAM);
    int m_popupOpacity = 100;
    bool m_popupPinned = false, m_popupOpacityDrag = false;
    D2D1_RECT_F m_popupOpacityTrack = {};
    void PopupOpacityAt(float x)
    {
        const float width = m_popupOpacityTrack.right - m_popupOpacityTrack.left;
        if (width <= 0) return;
        m_popupOpacity = 30 + int(std::round(70.f*std::clamp((x-m_popupOpacityTrack.left)/width,0.f,1.f)));
        SetLayeredWindowAttributes(GetAncestor(m_hwnd,GA_ROOT),0,BYTE(MulDiv(m_popupOpacity,255,100)),LWA_ALPHA);
        StatisticsWindowPreferences::Write(L"PopupShaderOpacity",DWORD(m_popupOpacity));
        InvalidateRect(m_hwnd,nullptr,FALSE);
    }
    const wchar_t* ShaderPref(const wchar_t* main, const wchar_t* popup) const { return m_shaderOnly ? popup : main; }
    bool m_navigationOpen = false;
    float m_navigationProgress = 0, m_navigationFrom = 0, m_hoverProgress = 1;
    ULONGLONG m_navigationStarted = 0, m_hoverStarted = 0;
    int m_hoverPage = -1, m_hoverTab = -1;
    D2D1_RECT_F m_hoverRect = {}, m_previousHoverRect = {}, m_pressRect = {};
    bool m_hoverSlider = false, m_previousHoverSlider = false, m_pressSlider = false;
    ULONGLONG m_contentStarted = 0, m_pressedAt = 0;
    float m_contentProgress = 1;
    int m_previousCard = -1;
    int m_paletteVersion = -1;
    int m_languageVersion = g_menuLanguageVersion;
    int m_profileVersion = ProfilePage::g_version;
    int m_shortcutsVersion = ShortcutsPage::g_version;
    // When a profile was added or the delete dialog closed: the second click
    // of a double-click must not act on the tabs that moved meanwhile.
    ULONGLONG m_profileCreated = 0;
    // Edited in place of a profile tab after a double-click.
    D2DControl m_tabRename;
    // Profile whose close mark was clicked: a dialog asks before deleting it.
    std::wstring m_deleteTab;
    D2D1_RECT_F m_dialogBox = {}, m_dialogConfirm = {}, m_dialogCancel = {};
    D2D1_POINT_2F m_dialogMouse = {-1, -1};

    struct ToggleTween
    {
        float from, target;
        ULONGLONG started;
    };

    std::unordered_map<const D2DControl*, ToggleTween> m_toggleTweens;

    // Text layouts for measuring, kept between paints: the menu repaints up
    // to every refresh while it animates, and its texts rarely change.
    std::unordered_map<std::wstring, ComPtr<IDWriteTextLayout>> m_layouts;

    // Which controls a profile changes, and for which settings that was read.
    // Counts edits and rebuilt pages; either can change what controls show.
    unsigned m_generation = 0;

    // Each card's measured rows, for the width, title and controls they were measured with.
    struct CardLayout
    {
        float width = -1, titleHeight = 0, headerHeight = 0, cardHeight = 0;
        std::wstring title;
        std::vector<const D2DControl*> controls;
        std::vector<float> rowHeights, descriptionOffsets;
    };

    std::unordered_map<const D2DCard*, CardLayout> m_cardLayouts;
    PlaceboSettings m_cardLayoutSettings;
    unsigned m_cardLayoutGeneration = ~0u;

    IDWriteTextLayout*
    Layout(const std::wstring& text, IDWriteTextFormat* format, float width, float height, bool noWrap = false)
    {
        if (!format || !m_pDWriteFactory)
            return nullptr;
        // The format's alignment and wrapping change while drawing; they are
        // copied into a layout when it is made, so they are part of the key.
        const int settings[] = {int(format->GetTextAlignment()),
                                int(format->GetParagraphAlignment()),
                                int(format->GetWordWrapping()),
                                int(noWrap)};
        std::wstring key(reinterpret_cast<const wchar_t*>(&format), sizeof(format) / sizeof(wchar_t));
        key.append(reinterpret_cast<const wchar_t*>(&width), sizeof(width) / sizeof(wchar_t));
        key.append(reinterpret_cast<const wchar_t*>(&height), sizeof(height) / sizeof(wchar_t));
        key.append(reinterpret_cast<const wchar_t*>(settings), sizeof(settings) / sizeof(wchar_t));
        key += text;
        if (const auto found = m_layouts.find(key); found != m_layouts.end())
            return found->second.Get();
        ComPtr<IDWriteTextLayout> layout;
        if (FAILED(m_pDWriteFactory->CreateTextLayout(
                text.c_str(), UINT32(text.size()), format, width, height, layout.GetAddressOf())))
            return nullptr;
        if (noWrap)
            layout->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        if (m_layouts.size() >= 4096)
            m_layouts.clear();
        return m_layouts.emplace(std::move(key), std::move(layout)).first->second.Get();
    }

    // The width a text needs on one line in the given format.
    float
    TextWidth(const std::wstring& text, IDWriteTextFormat* format, float room, float fallback, bool noWrap = false)
    {
        DWRITE_TEXT_METRICS metrics = {};
        const auto layout = Layout(text, format, room, 40, noWrap);
        return layout && SUCCEEDED(layout->GetMetrics(&metrics)) ? metrics.widthIncludingTrailingWhitespace : fallback;
    }

    void ContentTransition()
    {
        m_contentStarted = GetTickCount64();
        m_contentProgress = 0;
        m_hoverRect = m_previousHoverRect = {};
        SetTimer(m_hwnd, 17, AnimationTick, nullptr);
    }

    void SelectPage(int index)
    {
        if (index == m_activePage && m_searchQuery.empty())
            return;
        m_activePage = index;
        m_activeCard = 0;
        m_previousCard = -1;
        ContentTransition();
        m_scrollY = 0;
        m_searchQuery.clear();
        m_searchFocused = false;
    }

    float ToggleProgress(const D2DControl& control)
    {
        const float target = control.Value() != 0 ? 1.f : 0.f;
        auto [item, inserted] = m_toggleTweens.try_emplace(&control, ToggleTween{target, target, 0});
        auto& tween = item->second;
        const auto now = GetTickCount64();
        const float t = std::clamp(float(now - tween.started) / 160.f, 0.f, 1.f);
        const float eased = t * t * (3.f - 2.f * t);
        const float position = tween.from + (tween.target - tween.from) * eased;
        if (tween.target != target)
        {
            tween = {position, target, now};
            SetTimer(m_hwnd, 17, AnimationTick, nullptr);
        }
        return position;
    }

    void DrawInteractionFeedback()
    {
        // A profile tab being renamed shows its field, not a hover frame.
        if (m_editControl == &m_tabRename)
            return;
        auto draw = [&](D2D1_RECT_F rect, float opacity, bool slider)
        {
            if (rect.right <= rect.left || rect.bottom <= rect.top || opacity <= 0)
                return;
            m_brushHoverBg->SetOpacity(opacity * .65f);
            m_brushAccent->SetOpacity(opacity * .65f);
            if (slider)
            {
                const auto circle =
                    D2D1::Ellipse(D2D1::Point2F((rect.left + rect.right) / 2, (rect.top + rect.bottom) / 2),
                                  8.f + opacity * 3.f,
                                  8.f + opacity * 3.f);
                m_pRenderTarget->FillEllipse(circle, m_brushHoverBg.Get());
                m_pRenderTarget->DrawEllipse(circle, m_brushAccent.Get(), 1.2f);
            }
            else
            {
                // Small controls (switches) are capsules; follow their shape.
                const float height = rect.bottom - rect.top;
                const float radius = height <= 24.f ? height / 2 : 6.f;
                m_pRenderTarget->FillRoundedRectangle(D2D1::RoundedRect(rect, radius, radius), m_brushHoverBg.Get());
                m_pRenderTarget->DrawRoundedRectangle(D2D1::RoundedRect(rect, radius, radius), m_brushAccent.Get(), 1);
            }
            m_brushHoverBg->SetOpacity(1);
            m_brushAccent->SetOpacity(1);
        };
        draw(m_previousHoverRect, 1.f - m_hoverProgress, m_previousHoverSlider);
        draw(m_hoverRect, m_hoverProgress, m_hoverSlider);
        const float pressed = 1.f - std::clamp(float(GetTickCount64() - m_pressedAt) / 160.f, 0.f, 1.f);
        draw(m_pressRect, pressed, m_pressSlider);
    }

    void SetNavigationOpen(bool open)
    {
        if (m_navigationOpen == open)
            return;
        m_navigationFrom = m_navigationProgress;
        m_navigationOpen = open;
        m_navigationStarted = GetTickCount64();
        m_hoverPage = m_hoverTab = -1;
        m_hoverRect = m_previousHoverRect = {};
        SetTimer(m_hwnd, 17, AnimationTick, nullptr);
        InvalidateRect(m_hwnd, nullptr, FALSE);
    }

    void Hover(int page, int tab = -1, D2D1_RECT_F rect = {}, bool slider = false)
    {
        if (page == m_hoverPage && tab == m_hoverTab && slider == m_hoverSlider && rect.left == m_hoverRect.left &&
            rect.top == m_hoverRect.top && rect.right == m_hoverRect.right && rect.bottom == m_hoverRect.bottom)
            return;
        m_previousHoverSlider = m_hoverSlider;
        m_hoverSlider = slider;
        m_previousHoverRect = m_hoverRect;
        m_hoverRect = rect;
        m_hoverPage = page;
        m_hoverTab = tab;
        m_hoverStarted = GetTickCount64();
        m_hoverProgress = 0;
        SetTimer(m_hwnd, 17, AnimationTick, nullptr);
        InvalidateRect(m_hwnd, nullptr, FALSE);
    }

    void Animate()
    {
        const auto now = GetTickCount64();
        const float t = std::clamp(float(now - m_navigationStarted) / 180.f, 0.f, 1.f);
        const float ease = 1.f - (1.f - t) * (1.f - t) * (1.f - t);
        m_navigationProgress = m_navigationFrom + ((m_navigationOpen ? 1.f : 0.f) - m_navigationFrom) * ease;
        m_hoverProgress = std::clamp(float(now - m_hoverStarted) / 110.f, 0.f, 1.f);
        const float contentT = std::clamp(float(now - m_contentStarted) / 170.f, 0.f, 1.f);
        m_contentProgress = 1.f - (1.f - contentT) * (1.f - contentT) * (1.f - contentT);
        bool toggles = false;
        for (const auto& item : m_toggleTweens)
            toggles |= now - item.second.started < 160;
        if (t >= 1 && m_hoverProgress >= 1 && contentT >= 1 && now - m_pressedAt >= 160 && !toggles)
            KillTimer(m_hwnd, 17);
        InvalidateRect(m_hwnd, nullptr, FALSE);
    }

    bool m_displayProfiles = false;
    std::vector<DisplayProfiles::Device> m_devices;
    std::function<HRESULT(const PlaceboSettings&)> m_preview;
    // The popup lives on its renderer's video thread and is destroyed before
    // that renderer releases its window. Owning the renderer here creates a
    // cycle and can run its destructor recursively on popup close.
    ComPtr<IShaderComparison> m_ownedComparison;
    std::function<HRESULT(BOOL*)> m_readBypass;
    std::function<HRESULT(BOOL)> m_writeBypass;
    bool HasComparison() const { return bool(m_readBypass) && bool(m_writeBypass); }
    bool m_testActive=false;
    void RefreshShaderTest()
    {
        BOOL active=FALSE;
        if(HasComparison() && SUCCEEDED(m_readBypass(&active)) && m_testActive!=(active!=FALSE))
        { m_testActive=active!=FALSE; InvalidateRect(m_hwnd,nullptr,FALSE); }
    }
    PlaceboSettings m_accepted, m_applied;
    // The choice at the top of the menu: ContentProfiles::DefaultName or a
    // profile, at first the one of the playing video. The menu edits m_editing
    // (empty: Main); m_base holds the display's normal settings and
    // *m_pSettings them with that profile on top. Another choice is previewed
    // on the playing video until the menu closes.
    std::wstring m_selection, m_editing;
    bool m_previewing = false;
    PlaceboSettings m_base;
    std::wstring EditTarget() const;
    void LoadEditTarget();
    void SelectProfile(const std::wstring& selection);
    void SelectProfileMenu(const D2D1_RECT_F& rect);
    void SyncProfiles();
    void RefreshShaders(const PlaceboSettings& next);
    void ResetControl(D2DControl& c);
    bool HandleProfileRequests();
    HWND m_edit = nullptr;
    bool m_renamingDisplay = false;
    D2D1_RECT_F m_displayRect = {};
    D2DControl* m_editControl = nullptr;
    HFONT m_editFont = nullptr;
    HBRUSH m_editBrush = CreateSolidBrush(RGB(18, 19, 22));
    std::wstring m_error;
    bool m_pending = false;
    int m_keyboardIndex = -1;
    float m_editOriginal = 0;
    bool m_editAdjusted = false;
    // Popups and file dialogs run nested message loops in which the player
    // may destroy this window. Callers check this flag before touching members.
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);

    float Scale() const
    {
        return float(GetDpiForWindow(m_hwnd)) / 96.f;
    }

    void Changed();
    void Preview();
    void SelectDisplayProfile(const D2D1_RECT_F& rect);
    void SelectQualityPreset(const D2D1_RECT_F& rect);

    // Quality measurement runs on its own thread; timer 19 polls it.
    struct Measurement
    {
        std::atomic<float> progress = 0;
        std::atomic<bool> cancel = false, done = false;
        BenchmarkResult result;
        std::wstring profile;
    };

    std::shared_ptr<Measurement> m_measurement;
    std::thread m_measureThread;
    void StartMeasurement();
    void FinishMeasurement();
    void ResetAll();
    // Short notice at the bottom of the window, visible with a closed sidebar.
    std::wstring m_toast;
    // Quality origin, recomputed only when the settings change.
    PlaceboSettings m_qualitySettings = {};
    QualityOrigin m_quality;
    bool m_qualityKnown = false;

    QualityOrigin Quality()
    {
        if (!m_qualityKnown || memcmp(&m_qualitySettings, m_pSettings, sizeof(PlaceboSettings)))
        {
            m_qualitySettings = *m_pSettings;
            m_quality = CurrentQuality(*m_pSettings);
            m_qualityKnown = true;
        }
        return m_quality;
    }

    void ShowToast(const std::wstring& text);
    void DrawToast(D2D1_SIZE_F size);
    void DrawDeleteDialog(D2D1_SIZE_F size);
    void CloseDeleteDialog(bool confirm);
    void AdoptDisplayProfile(const std::wstring& id);
    void TransferIni(bool importing);
    HRESULT ApplyImported(const PlaceboSettings& candidate);
    // Key field on the Shortcuts page waiting for keys (D2DControl::shortcut), or -1.
    int m_shortcutCapture = -1;
    static constexpr int ParameterShortcut = 0x7fffffff;
    std::vector<Shortcuts::Custom> m_shortcutLeaves;
    Shortcuts::Custom m_captureTarget;
    bool m_parameterHotkeyEdited = false;
    DWORD m_parameterHotkey = 0;
    Shortcuts::Custom ParameterTarget() const
    {
        Shortcuts::Custom target;
        target.page = L"Shaders";
        target.card = ShaderCatalog[m_parameterShader].label;
        target.name = L"On/Off";
        return target;
    }
    bool CommitParameterHotkey();
    HHOOK m_captureHook = nullptr;
    static inline thread_local HWND s_captureWindow = nullptr;
    static constexpr UINT CaptureKeyMessage = WM_APP + 0x5c1;
    static LRESULT CALLBACK CaptureProc(int, WPARAM, LPARAM);
    void StartShortcutCapture(int action);
    void StopShortcutCapture();
    void OnShortcutKey(UINT key, bool control, bool alt, bool shift);
    void BeginEdit(D2DControl*, const D2D1_RECT_F&, bool renameDisplay = false);
    void EndEdit(bool accept = true);
    void EditChanged();
    static LRESULT CALLBACK EditProc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);

    // Direct2D & DirectWrite core
    ComPtr<ID2D1Factory> m_pD2DFactory;
    ComPtr<ID2D1HwndRenderTarget> m_pRenderTarget;
    ComPtr<IDWriteFactory> m_pDWriteFactory;

    // Brushes
    ComPtr<ID2D1SolidColorBrush> m_brushBgApp;
    ComPtr<ID2D1SolidColorBrush> m_brushBgSidebar;
    ComPtr<ID2D1SolidColorBrush> m_brushBgCard;
    ComPtr<ID2D1SolidColorBrush> m_brushBgCardHeader;
    ComPtr<ID2D1SolidColorBrush> m_brushBorderCard;
    ComPtr<ID2D1SolidColorBrush> m_brushBorderSubtle;
    ComPtr<ID2D1SolidColorBrush> m_brushTextMain;
    ComPtr<ID2D1SolidColorBrush> m_brushTextMuted;
    ComPtr<ID2D1SolidColorBrush> m_brushTextDim;
    ComPtr<ID2D1SolidColorBrush> m_brushAccent;
    ComPtr<ID2D1SolidColorBrush> m_brushAccentHover;
    ComPtr<ID2D1SolidColorBrush> m_brushInputBg;
    ComPtr<ID2D1SolidColorBrush> m_brushHoverBg;
    ComPtr<ID2D1SolidColorBrush> m_brushActiveBg;
    ComPtr<ID2D1SolidColorBrush> m_brushToggleOn;
    ComPtr<ID2D1SolidColorBrush> m_brushToggleOff;
    ComPtr<ID2D1SolidColorBrush> m_brushSliderTrack;
    ComPtr<ID2D1SolidColorBrush> m_brushSliderFill;
    ComPtr<ID2D1SolidColorBrush> m_brushSliderThumb;
    // A switch's track colour while it moves; recoloured for each switch.
    ComPtr<ID2D1SolidColorBrush> m_brushToggleTrack;

    // Text formats
    ComPtr<IDWriteTextFormat> m_fmtTitle;
    ComPtr<IDWriteTextFormat> m_fmtSubtitle;
    ComPtr<IDWriteTextFormat> m_fmtNav;
    ComPtr<IDWriteTextFormat> m_fmtCardTitle;
    ComPtr<IDWriteTextFormat> m_fmtCardSubtitle;
    ComPtr<IDWriteTextFormat> m_fmtLabel;
    ComPtr<IDWriteTextFormat> m_fmtDesc;
    // Text fields: regular weight, drawn with GDI metrics like their edit control.
    ComPtr<IDWriteTextFormat> m_fmtTextField;
    ComPtr<IDWriteTextFormat> m_fmtValue;
    ComPtr<IDWriteTextFormat> m_fmtChoice;
    ComPtr<IDWriteTextFormat> m_fmtRange;
    ComPtr<IDWriteTextFormat> m_fmtIcon;

    // Layout & State
    int m_activePage = 0;
    int m_activeCard = 0;
    float m_scrollY = 0.0f;
    float m_maxScrollY = 0.0f;
    // Rows of the shader list shown at once.
    bool m_editingShaderSearch = false;
    std::wstring m_shaderQuery;
    HWND m_shaderTooltip = nullptr;
    int m_tooltipShader = -1;
    std::wstring m_shaderTooltipText;
    void HideShaderTooltip()
    {
        KillTimer(m_hwnd, 21);
        if (m_shaderTooltip) { DestroyWindow(m_shaderTooltip); m_shaderTooltip = nullptr; }
        m_tooltipShader = -1;
    }
    void HoverShaderTooltip(float x, float y, WPARAM flags)
    {
        int id = -1;
        if (!(flags & (MK_LBUTTON | MK_RBUTTON)) && m_deleteTab.empty())
            for (const auto& h : m_hitRegions)
                if ((h.type == HitRegion::ShaderOptions || h.type == HitRegion::ShaderItem || h.type == HitRegion::ShaderFilter) && x >= h.rect.left && x <= h.rect.right && y >= h.rect.top && y <= h.rect.bottom) { id=h.type==HitRegion::ShaderOptions ? -3 : h.type==HitRegion::ShaderFilter ? -2 : h.pageIndex; break; }
        if (id == m_tooltipShader) return;
        HideShaderTooltip();
        m_tooltipShader = id;
        if (id != -1) SetTimer(m_hwnd, 21, 2000, nullptr);
    }
    void ShowShaderTooltip()
    {
        KillTimer(m_hwnd, 21);
        const int id = m_tooltipShader;
        if (id != -3 && id != -2 && (id < 0 || !ShaderListed(id))) return;
        POINT p = {}; GetCursorPos(&p);
        if (WindowFromPoint(p) != m_hwnd) return;
        if(id==-3) m_shaderTooltipText=Tr(L"Show Customizable Options");
        else if(id==-2) m_shaderTooltipText=L"Sort or filter the shader list by category, processing stage, or enabled status. Sorting does not change the rendering chain.";
        else {
        m_shaderTooltipText = ShaderDisplayName(id) + L"\n" + ShaderDescription(id) + L"\nCategory: ";
        m_shaderTooltipText += CategoryText(id);
        m_shaderTooltipText += L"\nStages: "; m_shaderTooltipText += StageText(id);
        const auto& note=Note(id);
        if(!note.notes.empty()) m_shaderTooltipText += L"\nNotes: " + note.notes;
        if(!note.url.empty()) m_shaderTooltipText += L"\nReference: " + note.url;
        }
        m_shaderTooltip = CreateWindowExW(WS_EX_TOPMOST|WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE, TOOLTIPS_CLASSW, nullptr, WS_POPUP|TTS_ALWAYSTIP|TTS_NOPREFIX, CW_USEDEFAULT,CW_USEDEFAULT,CW_USEDEFAULT,CW_USEDEFAULT,m_hwnd,nullptr,nullptr,nullptr);
        if(!m_shaderTooltip) return;
        TOOLINFOW ti = {sizeof(ti)}; ti.uFlags = TTF_TRACK|TTF_ABSOLUTE; ti.hwnd=m_hwnd; ti.uId=1; ti.lpszText=m_shaderTooltipText.data();
        SendMessageW(m_shaderTooltip,TTM_ADDTOOLW,0,LPARAM(&ti));
        SendMessageW(m_shaderTooltip,TTM_SETMAXTIPWIDTH,0,LPARAM(int(420*Scale())));
        SendMessageW(m_shaderTooltip,TTM_TRACKPOSITION,0,MAKELPARAM(p.x+16,p.y+22));
        SendMessageW(m_shaderTooltip,TTM_TRACKACTIVATE,TRUE,LPARAM(&ti));
    }
    int m_shaderSort = 0, m_shaderStatus = 0;
    D2D1_RECT_F m_shaderHeader = {};
    float m_shaderDividers[4] = {}, m_shaderFractions[4] = {-1.f, -1.f, -1.f, -1.f};
    float m_shaderFitWidths[4] = {};
    int m_shaderHotkeyFilter = 0, m_shaderFavoriteFilter = 0;
    static constexpr float ShaderStarWidth = 26.f;
    static std::wstring ShaderFavoriteKey(int id)
    {
        return CustomShaders::Wide(ShaderCatalog[id].file) + L"|Favorite";
    }
    static bool IsShaderFavorite(int id)
    {
        DWORD value = 0, bytes = sizeof(value);
        const auto path = SettingsStore::Root() + L"\\ShaderMetadata";
        return SettingsStore::Get(path, ShaderFavoriteKey(id).c_str(), REG_DWORD, &value, &bytes) == ERROR_SUCCESS && value != 0;
    }
    void ToggleShaderFavorite(int id)
    {
        const auto path = SettingsStore::Root() + L"\\ShaderMetadata";
        DWORD value = IsShaderFavorite(id) ? 0 : 1;
        SettingsStore::Put(path, ShaderFavoriteKey(id).c_str(), REG_DWORD, &value, sizeof(value));
        InvalidateRect(m_hwnd, nullptr, FALSE);
    }
    void SortShaderFavorites()
    {
        m_shaderSort = m_shaderSort == 10 ? 11 : 10;
        StatisticsWindowPreferences::Write(ShaderPref(L"MainShaderSort", L"PopupShaderSort"), DWORD(m_shaderSort));
        m_shaderOffset = 0;
        InvalidateRect(m_hwnd,nullptr,FALSE);
    }
    static Shortcuts::Custom ShaderHotkeyTarget(int id)
    {
        Shortcuts::Custom target;
        target.page = L"Shaders";
        target.card = ShaderCatalog[id].label;
        target.name = L"On/Off";
        return target;
    }
    std::wstring ShaderHotkeyText(int id) const
    {
        const auto combo = Shortcuts::CustomCombo(ShaderHotkeyTarget(id));
        return combo ? Shortcuts::Format(combo, KeyText) : std::wstring();
    }
    void SaveShaderWidths()
    {
        for (int i = 0; i < 4; ++i)
        {
            const auto key = std::wstring(ShaderPref(L"MainShaderColumn", L"PopupShaderColumn")) + std::to_wstring(i);
            StatisticsWindowPreferences::Write(key.c_str(), m_shaderFractions[i] < 0.f ? 0UL : DWORD(m_shaderFractions[i] * 10000.f) + 1);
        }
    }
    void SetShaderDivider(int i, float x)
    {
        const float span = m_shaderHeader.right - m_shaderHeader.left;
        if (span <= 0.f) return;
        const float minimum[] = {60.f, 55.f, 50.f, 55.f, 80.f};
        const float factor = std::min(1.f, std::max(0.f,span-ShaderStarWidth) / 300.f);
        const float lo = (i == 0 ? m_shaderHeader.left + ShaderStarWidth : m_shaderDividers[i-1]) + minimum[i]*factor;
        const float hi = (i == 3 ? m_shaderHeader.right : m_shaderDividers[i+1]) - minimum[i+1]*factor;
        for (int j = 0; j < 4; ++j) m_shaderFractions[j] = (m_shaderDividers[j] - m_shaderHeader.left) / span;
        if (lo <= hi) m_shaderFractions[i] = (std::clamp(x,lo,hi)-m_shaderHeader.left)/span;
        InvalidateRect(m_hwnd,nullptr,FALSE);
    }
    int m_shaderColumnDrag = -1;
    int ShaderDivider(float x, float y) const
    {
        if (y < m_shaderHeader.top || y > m_shaderHeader.bottom || m_shaderHeader.right <= m_shaderHeader.left) return -1;
        for (int i = 0; i < 4; ++i) if (std::abs(x - m_shaderDividers[i]) <= 4.f) return i;
        return -1;
    }
    void SortShaderColumn(int column)
    {
        const int first[] = {0, 2, 3, 8, 4}, second[] = {1, 6, 7, 9, 5};
        m_shaderSort = m_shaderSort == first[column] ? second[column] : first[column];
        StatisticsWindowPreferences::Write(ShaderPref(L"MainShaderSort", L"PopupShaderSort"), DWORD(m_shaderSort));
        m_shaderOffset = 0;
        InvalidateRect(m_hwnd, nullptr, FALSE);
    }
    DWORD m_shaderStages = 0, m_shaderCategories = 0;
    static constexpr const wchar_t* StageFilters[] = {L"Input", L"Luma", L"Chroma", L"Image", L"Before Scaling", L"After Scaling", L"Output", L"Unknown"};
    static constexpr const wchar_t* CategoryFilters[] = {L"Sharpening", L"Edge Cleanup", L"Chroma", L"Denoising", L"Debanding", L"Detail / Contrast", L"Image Upscaling", L"Anime Upscaling", L"Image Downscaling", L"Uncategorized", L"Chroma Upscaling", L"Dehaloing", L"Anti-Ringing", L"Anti-Aliasing", L"Deblocking", L"Detail Enhancement", L"Contrast Enhancement", L"Color Correction", L"Artifact Removal", L"Film Grain", L"Blur / Smoothing", L"Special Effects"};
    static DWORD StageMask(int id)
    {
        const auto hooks = ShaderTraits(id).stageMask;
        DWORD groups = 0;
        for (int h=0; h<int(std::size(ShaderStageNames)); ++h)
            if (hooks & (1u<<h))
                for (int i=0; i<7; ++i)
                    if (std::wstring_view(ShaderStageLabel(h)) == StageFilters[i]) groups |= 1UL<<i;
        return groups ? groups : 1UL<<7;
    }
    static std::wstring StageText(int id)
    {
        const auto mask=StageMask(id);
        std::wstring text;
        for(int i=0;i<8;++i)
            if(mask & (1UL<<i)) { if(!text.empty()) text+=L", "; text+=StageFilters[i]; }
        return text;
    }
    static int StageFilter(int id)
    {
        const std::wstring_view label = ShaderStageLabel(ShaderStage(id));
        for (int i = 0; i < 7; ++i) if (label == StageFilters[i]) return i;
        return 7;
    }
    struct ShaderNote
    {
        std::wstring name, description, notes, url;
        DWORD categories = 0;
    };
    mutable std::map<std::string, ShaderNote> m_shaderNotes;
    const ShaderNote& Note(int id) const
    {
        const std::string key = ShaderCatalog[id].file;
        if (const auto it = m_shaderNotes.find(key); it != m_shaderNotes.end()) return it->second;
        ShaderNote note;
        const auto path = SettingsStore::Root() + L"\\ShaderMetadata";
        const auto prefix = CustomShaders::Wide(key) + L"|";
        const auto read = [&](const wchar_t* suffix) {
            wchar_t text[2048] = {};
            DWORD bytes = sizeof(text);
            return SettingsStore::Get(path, (prefix + suffix).c_str(), REG_SZ, text, &bytes) == ERROR_SUCCESS
                ? std::wstring(text) : std::wstring();
        };
        note.name = read(L"Name"); note.description = read(L"Description");
        note.notes = read(L"Notes"); note.url = read(L"URL");
        DWORD bytes = sizeof(note.categories);
        SettingsStore::Get(path, (prefix + L"Categories").c_str(), REG_DWORD, &note.categories, &bytes);
        return m_shaderNotes.emplace(key, std::move(note)).first->second;
    }
    std::wstring ShaderDisplayName(int id) const
    {
        const auto& note = Note(id);
        return note.name.empty() ? ShaderCatalog[id].label : note.name;
    }
    std::wstring ShaderDescription(int id) const
    {
        const auto& note = Note(id);
        return note.description.empty() ? ShaderCatalog[id].help : note.description;
    }
    static std::vector<int> AlphabeticalCategories()
    {
        std::vector<int> ids;
        for(int i=0;i<int(std::size(CategoryFilters));++i) ids.push_back(i);
        std::sort(ids.begin(),ids.end(),[](int a,int b){return _wcsicmp(CategoryFilters[a],CategoryFilters[b])<0;});
        return ids;
    }
    std::wstring CategoryText(int id) const
    {
        std::wstring text;
        const DWORD mask = CategoryMask(id);
        for(int c : AlphabeticalCategories())
            if(mask & (1UL << c))
            {
                if(!text.empty()) text += L", ";
                text += CategoryFilters[c];
            }
        return text;
    }
    DWORD CategoryMask(int id) const
    {
        const auto& note = Note(id);
        if (note.categories) return note.categories;
        return 1UL << CategoryFilter(id);
    }
    static int CategoryFilter(int id)
    {
        const std::wstring_view label = ShaderCatalog[id].category;
        for (int i = 0; i < int(std::size(CategoryFilters)); ++i) if (label == CategoryFilters[i]) return i;
        return 9;
    }
    void ShaderFilterMenu(const D2D1_RECT_F& rect)
    {
        const auto alive = m_alive;
        RECT anchor = {LONG(rect.left * Scale()), LONG(rect.top * Scale()), LONG(rect.right * Scale()), LONG(rect.bottom * Scale())};
        MapWindowPoints(m_hwnd, nullptr, reinterpret_cast<POINT*>(&anchor), 2);
        auto apply = [&](UINT cmd) {
            if (cmd >= 100 && cmd < 112) m_shaderSort = int(cmd - 100);
            else if (cmd >= 200 && cmd < 200 + std::size(CategoryFilters)) m_shaderCategories ^= 1UL << (cmd - 200);
            else if (cmd == 250) m_shaderCategories = 0;
            else if (cmd >= 300 && cmd < 308) m_shaderStages ^= 1UL << (cmd - 300);
            else if (cmd == 308) m_shaderStages = 0;
            else if (cmd >= 400 && cmd < 403) m_shaderStatus = int(cmd - 400);
            else if (cmd >= 410 && cmd < 413) m_shaderHotkeyFilter = int(cmd - 410);
            else if (cmd >= 420 && cmd < 423) m_shaderFavoriteFilter = int(cmd - 420);
            else if (cmd == 500) { m_shaderFavoriteFilter = m_shaderHotkeyFilter = m_shaderSort = m_shaderStatus = 0; m_shaderStages = m_shaderCategories = 0; }
            StatisticsWindowPreferences::Write(ShaderPref(L"MainShaderSort", L"PopupShaderSort"), DWORD(m_shaderSort));
            StatisticsWindowPreferences::Write(ShaderPref(L"MainShaderStatus", L"PopupShaderStatus"), DWORD(m_shaderStatus));
            StatisticsWindowPreferences::Write(ShaderPref(L"MainShaderHotkeyFilter", L"PopupShaderHotkeyFilter"), DWORD(m_shaderHotkeyFilter));
            StatisticsWindowPreferences::Write(ShaderPref(L"MainShaderFavoriteFilter", L"PopupShaderFavoriteFilter"), DWORD(m_shaderFavoriteFilter));
            StatisticsWindowPreferences::Write(ShaderPref(L"MainShaderStages", L"PopupShaderStages"), m_shaderStages);
            StatisticsWindowPreferences::Write(ShaderPref(L"MainShaderCategories", L"PopupShaderCategories"), m_shaderCategories);
            m_shaderOffset = 0;
            InvalidateRect(m_hwnd, nullptr, FALSE);
        };
        while (*alive)
        {
            ChoicePopup root;
            root.labels = {L"Sort by  ›", L"Filter by Category  ›", L"Filter by Stage  ›", L"Filter by Status  ›", L"Filter by Hotkey  ›", L"Filter by Favorites  ›", L"Reset all filters", L"Done"};
            root.hoverHelp = {L"Change visual list order without changing the rendering chain.", L"Filter by shader purpose.", L"Filter by declared processing hooks.", L"Filter by enabled or disabled state.", L"Filter by assigned shortcut.", L"Filter by favorites.", L"Clear all filters and restore default sorting.", L"Close the filter menu."};
            const int group = root.Show(m_hwnd, anchor, Scale());
            if (!*alive || group < 0 || group == 7) return;
            if (group == 6) { apply(500); continue; }
            ChoicePopup sub;
            sub.labels.push_back(L"‹ Back");
            std::vector<UINT> ids = {0};
            const auto candidates = FilteredShaders(group);
            auto count = [&](UINT cmd) {
                int n=0;
                for (int id : candidates)
                {
                    bool match = true;
                    if(cmd>=200 && cmd<200+std::size(CategoryFilters)) match=bool(CategoryMask(id)&(1UL<<(cmd-200)));
                    else if(cmd>=300 && cmd<308) match=bool(StageMask(id)&(1UL<<(cmd-300)));
                    else if(cmd==401 || cmd==402) match=(m_pSettings->userShaders.shaders[id].enabled!=0)==(cmd==401);
                    else if(cmd==411 || cmd==412) match=(!ShaderHotkeyText(id).empty())==(cmd==411);
                    else if(cmd==421 || cmd==422) match=IsShaderFavorite(id)==(cmd==421);
                    n += match;
                }
                return n;
            };
            const wchar_t* stageHelp[] = {
                L"Incoming RGB, alpha or XYZ data before later processing.",
                L"Brightness information, independently of color.",
                L"Color information, including scaled chroma or alpha hooks.",
                L"Reconstructed image at native, main, linear or sigmoid hooks.",
                L"Immediately before the main scaling kernel.",
                L"Immediately after the main scaling kernel.",
                L"Final scaled, pre-output or output image.",
                L"No recognized processing hook was found."};
            const wchar_t* categoryHelp[] = {
                L"Enhances edges and fine detail.", L"Reduces unwanted artifacts near edges.",
                L"Processes color components.", L"Reduces unwanted image noise.", L"Reduces visible color or brightness bands.",
                L"Enhances detail or local contrast.", L"Increases image resolution.", L"Upscales animation and line art.",
                L"Reduces image resolution.", L"No category has been assigned.", L"Increases color-plane resolution.",
                L"Reduces halos around edges.", L"Reduces ringing near sharp transitions.", L"Reduces jagged edges.",
                L"Reduces compression block artifacts.", L"Enhances fine image detail.", L"Adjusts image contrast.",
                L"Corrects color appearance.", L"Reduces unwanted visual artifacts.", L"Adds or manages film grain.",
                L"Smooths or blurs image detail.", L"Applies creative or specialized visual effects."};
            const wchar_t* sortHelp[] = {L"Alphabetical by display name.",L"Reverse alphabetical by display name.",
                L"Groups by primary category.",L"Groups by earliest processing stage.",
                L"Shows enabled shaders first.",L"Shows disabled shaders first.", L"Reverse alphabetical by category.", L"Reverse processing stage order.", L"Assigned shortcuts first.", L"Unassigned shortcuts first.", L"Favorites first.", L"Non-favorites first."};
            sub.hoverHelp.push_back(L"Return to the filter menu.");
            auto add = [&](const wchar_t* name, UINT cmd) {
                std::wstring label = name;
                if(group!=0) label += L"  (" + std::to_wstring(count(cmd)) + L")";
                sub.labels.push_back(label); ids.push_back(cmd);
                std::wstring help;
                if(cmd>=100 && cmd<112) help=sortHelp[cmd-100];
                else if(cmd>=200 && cmd<200+std::size(CategoryFilters)) help=categoryHelp[cmd-200];
                else if(cmd>=300 && cmd<308) help=stageHelp[cmd-300];
                else if(cmd==401) help=L"Shaders whose enable switch is on.";
                else if(cmd==402) help=L"Shaders whose enable switch is off.";
                else help=L"Clear this filter dimension and show all matching shaders.";
                sub.hoverHelp.push_back(help);
            };
            if (group == 0)
            {
                const wchar_t* sorts[] = {L"Name (A-Z)", L"Name (Z-A)", L"Category", L"Processing Stage", L"Status (Enabled First)", L"Status (Disabled First)", L"Category (Z-A)", L"Processing Stage (Descending)", L"Hotkey (Assigned First)", L"Hotkey (Unassigned First)", L"Favorites First", L"Non-favorites First"};
                for (int i=0;i<12;++i) add(sorts[i],100+i);
            }
            if (group == 1)
            {
                add(L"All categories",250);
                for (int i:AlphabeticalCategories()) add(CategoryFilters[i],200+i);
            }
            if (group == 2)
            {
                add(L"All stages",308);
                for(int i=0;i<8;++i) add(StageFilters[i],300+i);
            }
            if(group==3) { add(L"All",400); add(L"Enabled",401); add(L"Disabled",402); }
            if(group==4) { add(L"All",410); add(L"Assigned",411); add(L"Unassigned",412); }
            if(group==5) { add(L"All",420); add(L"Favorites",421); add(L"Non-favorites",422); }
            sub.isChecked = [&](int i) {
                const UINT cmd=ids[i];
                if(cmd>=100 && cmd<112) return m_shaderSort==int(cmd-100);
                if(cmd>=200 && cmd<200+std::size(CategoryFilters)) return bool(m_shaderCategories & (1UL<<(cmd-200)));
                if(cmd==250) return !m_shaderCategories;
                if(cmd>=300 && cmd<308) return bool(m_shaderStages & (1UL<<(cmd-300)));
                if(cmd==308) return !m_shaderStages;
                if(cmd>=400 && cmd<403) return m_shaderStatus==int(cmd-400);
                if(cmd>=410 && cmd<413) return m_shaderHotkeyFilter==int(cmd-410);
                if(cmd>=420 && cmd<423) return m_shaderFavoriteFilter==int(cmd-420);
                return false;
            };
            sub.onChoose = [&](int i) { if(!*alive || !i) return true; apply(ids[i]); return false; };
            const int choice=sub.Show(m_hwnd,anchor,Scale());
            if(!*alive || choice<0) return;
        }
    }
    // Metadata editor is independent of the shader file and renderer settings.
    static std::wstring ShaderSearchUrl(const std::string& filename, bool github)
    {
        const std::string query = github ? filename : filename + " mpv GLSL shader";
        const char hex[] = "0123456789ABCDEF";
        std::wstring url = github ? L"https://github.com/search?type=code&q=" : L"https://www.google.com/search?q=";
        for (unsigned char c : query)
        {
            if ((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='-'||c=='_'||c=='.'||c=='~')
                url += wchar_t(c);
            else { url += L'%'; url += wchar_t(hex[c>>4]); url += wchar_t(hex[c&15]); }
        }
        return url;
    }
    static void SearchShaderFile(HWND owner, const std::string& filename, bool github)
    {
        const auto url = ShaderSearchUrl(filename, github);
        if (INT_PTR(ShellExecuteW(owner,L"open",url.c_str(),nullptr,nullptr,SW_SHOWNORMAL))<=32)
            MessageBoxW(owner,L"Could not open the default browser.",L"Shader search",MB_OK|MB_ICONWARNING);
    }
    static bool CopyShaderFile(HWND owner, const std::string& filename)
    {
        const auto value=CustomShaders::Wide(filename);
        const size_t bytes=(value.size()+1)*sizeof(wchar_t);
        HGLOBAL memory=GlobalAlloc(GMEM_MOVEABLE,bytes);
        if(!memory) return false;
        void* data=GlobalLock(memory);
        if(!data) { GlobalFree(memory); return false; }
        memcpy(data,value.c_str(),bytes); GlobalUnlock(memory);
        if(!OpenClipboard(owner)) { GlobalFree(memory); return false; }
        const bool success=EmptyClipboard() && SetClipboardData(CF_UNICODETEXT,memory)!=nullptr;
        CloseClipboard();
        if(!success) GlobalFree(memory);
        return success;
    }
    void EditShaderMetadata(int id)
    {
        if (!ShaderListed(id)) return;
        auto note = Note(id);
        struct Editor
        {
            HWND window = nullptr, fields[4] = {}, category = nullptr;
            HFONT font = nullptr, headingFont = nullptr;
            HBRUSH background = nullptr, input = nullptr;
            HWND copy = nullptr, summary = nullptr;
            DWORD originalMask=0;
            std::vector<int> categoryIds;
            std::string filename;
            DWORD Selection() const
            {
                DWORD mask=0;
                for(int row=0;row<int(categoryIds.size());++row)
                    if(SendMessageW(category,LB_GETSEL,row,0)>0) mask|=1UL<<categoryIds[row];
                return mask;
            }
            void Select(DWORD mask)
            {
                for(int row=0;row<int(categoryIds.size());++row)
                    SendMessageW(category,LB_SETSEL,!!(mask&(1UL<<categoryIds[row])),row);
                UpdateSummary(); InvalidateRect(category,nullptr,FALSE);
            }
            void UpdateSummary()
            {
                DWORD mask=Selection(); if(!mask) mask=originalMask;
                std::wstring text=L"Current: "; bool first=true;
                for(int id:categoryIds) if(mask&(1UL<<id)) { if(!first) text+=L", "; text+=Direct2DHostWindow::CategoryFilters[id]; first=false; }
                if(mask==originalMask) text+=L" (original)";
                SetWindowTextW(summary,text.c_str());
            }
            bool done = false, accepted = false;
            static LRESULT CALLBACK Proc(HWND w, UINT msg, WPARAM wp, LPARAM lp)
            {
                auto* self = reinterpret_cast<Editor*>(GetWindowLongPtrW(w, GWLP_USERDATA));
                if (msg == WM_NCCREATE)
                {
                    self = static_cast<Editor*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
                    self->window = w;
                    SetWindowLongPtrW(w, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
                }
                if (!self) return DefWindowProcW(w, msg, wp, lp);
                const auto palette=CurrentMenuPalette();
                if(msg==WM_CTLCOLORSTATIC || msg==WM_CTLCOLOREDIT || msg==WM_CTLCOLORLISTBOX || msg==WM_CTLCOLORBTN)
                {
                    HDC dc=reinterpret_cast<HDC>(wp);
                    const bool field=msg==WM_CTLCOLOREDIT || msg==WM_CTLCOLORLISTBOX || GetDlgCtrlID(reinterpret_cast<HWND>(lp))==304;
                    SetTextColor(dc,MenuColorRef(palette.textMain));
                    SetBkColor(dc,MenuColorRef(field?palette.input:palette.app));
                    return reinterpret_cast<LRESULT>(field?self->input:self->background);
                }
                if(msg==WM_ERASEBKGND)
                {
                    RECT r={}; GetClientRect(w,&r); FillRect(reinterpret_cast<HDC>(wp),&r,self->background); return 1;
                }
                if(msg==WM_MEASUREITEM && wp==200)
                {
                    auto* measure=reinterpret_cast<MEASUREITEMSTRUCT*>(lp); measure->itemHeight=23; return TRUE;
                }
                if(msg==WM_DRAWITEM)
                {
                    const auto* draw=reinterpret_cast<DRAWITEMSTRUCT*>(lp);
                    if(draw && draw->CtlType==ODT_LISTBOX && draw->CtlID==200 && draw->itemID!=UINT(-1))
                    {
                        const bool selected=(draw->itemState&ODS_SELECTED)!=0;
                        HBRUSH bg=CreateSolidBrush(MenuColorRef(palette.input)); FillRect(draw->hDC,&draw->rcItem,bg); DeleteObject(bg);
                        RECT r=draw->rcItem; RECT check={r.left+6,r.top+4,r.left+20,r.top+18};
                        HBRUSH fill=CreateSolidBrush(MenuColorRef(selected?palette.accent:palette.app)); FillRect(draw->hDC,&check,fill); DeleteObject(fill);
                        HBRUSH border=CreateSolidBrush(MenuColorRef(selected?palette.accent:palette.textMuted)); FrameRect(draw->hDC,&check,border); DeleteObject(border);
                        if(selected) { HPEN pen=CreatePen(PS_SOLID,2,MenuColorRef(palette.app)); auto old=SelectObject(draw->hDC,pen); MoveToEx(draw->hDC,check.left+3,check.top+7,nullptr); LineTo(draw->hDC,check.left+6,check.top+10); LineTo(draw->hDC,check.right-2,check.top+3); SelectObject(draw->hDC,old); DeleteObject(pen); }
                        wchar_t name[128]={}; SendMessageW(draw->hwndItem,LB_GETTEXT,draw->itemID,LPARAM(name));
                        SetBkMode(draw->hDC,TRANSPARENT); SetTextColor(draw->hDC,MenuColorRef(palette.textMain)); r.left+=28;
                        DrawTextW(draw->hDC,name,-1,&r,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX);
                        if(draw->itemState&ODS_FOCUS) DrawFocusRect(draw->hDC,&draw->rcItem);
                        return TRUE;
                    }
                    if(draw && draw->CtlType==ODT_BUTTON)
                    {
                        const bool save=draw->CtlID==IDOK, down=(draw->itemState&ODS_SELECTED)!=0;
                        HBRUSH brush=CreateSolidBrush(MenuColorRef(save?palette.accent:(down?palette.activeBg:palette.input)));
                        FillRect(draw->hDC,&draw->rcItem,brush); DeleteObject(brush);
                        HBRUSH border=CreateSolidBrush(MenuColorRef(save?palette.accent:palette.textMuted));
                        FrameRect(draw->hDC,&draw->rcItem,border); DeleteObject(border);
                        SetBkMode(draw->hDC,TRANSPARENT);
                        SetTextColor(draw->hDC,MenuColorRef(save?palette.app:palette.textMain));
                        wchar_t text[128]={}; GetWindowTextW(draw->hwndItem,text,128);
                        RECT r=draw->rcItem;
                        if(draw->CtlID==301 && !wcscmp(text,L"Copy"))
                        {
                            const int x=r.left+10,y=(r.top+r.bottom)/2-6;
                            HPEN pen=CreatePen(PS_SOLID,1,MenuColorRef(palette.textMain));
                            HGDIOBJ prevPen=SelectObject(draw->hDC,pen), prevBrush=SelectObject(draw->hDC,GetStockObject(NULL_BRUSH));
                            Rectangle(draw->hDC,x,y,x+9,y+11); Rectangle(draw->hDC,x+3,y+3,x+12,y+14);
                            SelectObject(draw->hDC,prevBrush); SelectObject(draw->hDC,prevPen); DeleteObject(pen);
                            r.left+=18;
                        }
                        DrawTextW(draw->hDC,text,-1,&r,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX);
                        if(draw->itemState&ODS_FOCUS) { InflateRect(&r,-3,-3); DrawFocusRect(draw->hDC,&r); }
                        return TRUE;
                    }
                }
                if(msg==WM_TIMER && wp==51) { KillTimer(w,51); SetWindowTextW(self->copy,L"Copy"); InvalidateRect(self->copy,nullptr,FALSE); return 0; }
                if(msg==WM_COMMAND && LOWORD(wp)==200 && HIWORD(wp)==LBN_SELCHANGE) { self->UpdateSummary(); return 0; }
                if(msg==WM_COMMAND && LOWORD(wp)==305)
                {
                    for(HWND field:self->fields) SetWindowTextW(field,L"");
                    self->Select(self->originalMask);
                    return 0;
                }
                if(msg==WM_COMMAND && LOWORD(wp)>=301 && LOWORD(wp)<=303)
                {
                    if(LOWORD(wp)==301)
                    {
                        if(Direct2DHostWindow::CopyShaderFile(w,self->filename)) { SetWindowTextW(self->copy,L"Copied!"); InvalidateRect(self->copy,nullptr,FALSE); SetTimer(w,51,1200,nullptr); }
                    }
                    else Direct2DHostWindow::SearchShaderFile(w,self->filename,LOWORD(wp)==303);
                    return 0;
                }
                if (msg == WM_COMMAND && (LOWORD(wp) == IDOK || LOWORD(wp) == IDCANCEL))
                {
                    self->accepted = LOWORD(wp) == IDOK;
                    self->done = true;
                    return 0;
                }
                if (msg == WM_CLOSE) { self->done = true; return 0; }
                return DefWindowProcW(w, msg, wp, lp);
            }
        } ed;
        ed.filename=ShaderCatalog[id].file;
        ed.originalMask=1UL<<CategoryFilter(id);
        ed.categoryIds=AlphabeticalCategories();
        HMODULE module = nullptr;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(&Editor::Proc), &module);
        WNDCLASSW cls = {};
        cls.lpfnWndProc = Editor::Proc; cls.hInstance = module;
        cls.lpszClassName = L"FrankyShaderMetadataEditor";
        cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        cls.hbrBackground = nullptr;
        if (!RegisterClassW(&cls) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return;
        HWND owner = GetAncestor(m_hwnd, GA_ROOT);
        RECT bounds = {}; GetWindowRect(owner, &bounds);
        const auto palette=CurrentMenuPalette();
        ed.background=CreateSolidBrush(MenuColorRef(palette.app));
        ed.input=CreateSolidBrush(MenuColorRef(palette.input));
        const int width = 560, height = 750;
        ed.window = CreateWindowExW(WS_EX_DLGMODALFRAME, cls.lpszClassName, L"Edit Shader Information",
            WS_POPUP | WS_CAPTION | WS_SYSMENU, bounds.left + ((bounds.right-bounds.left)-width)/2,
            bounds.top + ((bounds.bottom-bounds.top)-height)/2, width, height, owner, nullptr, module, &ed);
        if (!ed.window) { DeleteObject(ed.background); DeleteObject(ed.input); return; }
        const BOOL dark=!palette.light;
        DwmSetWindowAttribute(ed.window,20,&dark,sizeof(dark));
        const COLORREF caption=MenuColorRef(palette.app), textColor=MenuColorRef(palette.textMain);
        DwmSetWindowAttribute(ed.window,35,&caption,sizeof(caption));
        DwmSetWindowAttribute(ed.window,36,&textColor,sizeof(textColor));
        ed.font=CreateFontW(-15,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,MenuGdiFont());
        ed.headingFont=CreateFontW(-21,0,0,0,FW_SEMIBOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,MenuGdiFont());
        const auto child = [&](const wchar_t* type, const wchar_t* text, DWORD style, int x, int y, int w, int h, int control) {
            HWND result = CreateWindowExW(0, type, text, WS_CHILD | WS_VISIBLE | style, x,y,w,h,ed.window,
                reinterpret_cast<HMENU>(INT_PTR(control)),module,nullptr);
            SendMessageW(result, WM_SETFONT, WPARAM(ed.font), TRUE);
            if(!palette.light) SetWindowTheme(result,L"DarkMode_Explorer",nullptr);
            return result;
        };
        const auto heading=ShaderDisplayName(id);
        HWND headingControl=child(L"STATIC",heading.c_str(),SS_NOPREFIX,12,10,520,28,0);
        SendMessageW(headingControl,WM_SETFONT,WPARAM(ed.headingFont),TRUE);
        child(L"STATIC",L"Original filename  \U0001F512",SS_NOPREFIX,12,41,520,20,0);
        const auto file=CustomShaders::Wide(ed.filename);
        child(L"EDIT",file.c_str(),WS_BORDER|ES_READONLY|ES_AUTOHSCROLL,12,63,428,26,304);
        ed.copy=child(L"BUTTON",L"Copy",WS_TABSTOP|BS_OWNERDRAW,447,63,85,26,301);
        child(L"BUTTON",L"Search Online",WS_TABSTOP|BS_OWNERDRAW,12,96,255,28,302);
        child(L"BUTTON",L"Search GitHub",WS_TABSTOP|BS_OWNERDRAW,277,96,255,28,303);
        const wchar_t* labels[] = {L"Display name (blank = original)", L"Description (blank = original)", L"Personal notes", L"Reference URL"};
        const std::wstring values[] = {note.name, note.description, note.notes, note.url};
        const int ys[] = {138, 192, 278, 364}, hs[] = {25, 60, 60, 25};
        for (int i=0; i<4; ++i)
        {
            child(L"STATIC",labels[i],0,12,ys[i],520,20,0);
            ed.fields[i] = child(L"EDIT",values[i].c_str(),WS_BORDER|WS_TABSTOP|ES_AUTOHSCROLL|
                ((i==1||i==2)?ES_MULTILINE|ES_AUTOVSCROLL|WS_VSCROLL:0),12,ys[i]+22,520,hs[i],100+i);
            SendMessageW(ed.fields[i],EM_SETLIMITTEXT, i==0?100:1800,0);
        }
        child(L"STATIC",L"Categories (select multiple; none = original)",0,12,418,520,20,0);
        ed.summary=child(L"STATIC",L"",SS_NOPREFIX|SS_ENDELLIPSIS,12,440,520,22,306);
        ed.category = child(L"LISTBOX",L"",WS_BORDER|WS_TABSTOP|WS_VSCROLL|LBS_MULTIPLESEL|LBS_NOINTEGRALHEIGHT|LBS_NOTIFY|LBS_OWNERDRAWFIXED|LBS_HASSTRINGS,
            12,464,520,178,200);
        for(int i:ed.categoryIds) SendMessageW(ed.category,LB_ADDSTRING,0,LPARAM(CategoryFilters[i]));
        ed.Select(CategoryMask(id));
        child(L"BUTTON",L"Restore original information",WS_TABSTOP|BS_OWNERDRAW,12,656,235,28,305);
        child(L"BUTTON",L"Save",WS_TABSTOP|BS_OWNERDRAW,350,656,85,28,IDOK);
        child(L"BUTTON",L"Cancel",WS_TABSTOP|BS_OWNERDRAW,445,656,85,28,IDCANCEL);
        const auto alive = m_alive;
        EnableWindow(owner,FALSE); ShowWindow(ed.window,SW_SHOW); SetFocus(ed.fields[0]);
        MSG msg = {};
        while(!ed.done && IsWindow(ed.window) && IsWindow(owner))
        {
            const BOOL result = GetMessageW(&msg,nullptr,0,0);
            if(result<=0) { if(!result) PostQuitMessage(int(msg.wParam)); break; }
            if(!IsDialogMessageW(ed.window,&msg)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
        }
        if(ed.accepted && *alive)
        {
            std::wstring* fields[] = {&note.name,&note.description,&note.notes,&note.url};
            const wchar_t* names[] = {L"Name",L"Description",L"Notes",L"URL"};
            const auto path = SettingsStore::Root() + L"\\ShaderMetadata";
            const auto prefix = CustomShaders::Wide(ShaderCatalog[id].file) + L"|";
            SettingsStore::Batch batch;
            for(int i=0;i<4;++i)
            {
                wchar_t value[2048] = {}; GetWindowTextW(ed.fields[i],value,2048); *fields[i]=value;
                SettingsStore::Put(path,(prefix+names[i]).c_str(),REG_SZ,value,DWORD((wcslen(value)+1)*sizeof(wchar_t)));
            }
            note.categories=ed.Selection();
            if(note.categories==ed.originalMask) note.categories=0;
            SettingsStore::Put(path,(prefix+L"Categories").c_str(),REG_DWORD,&note.categories,sizeof(note.categories));
            m_shaderNotes[ShaderCatalog[id].file]=std::move(note);
            InvalidateRect(m_hwnd,nullptr,FALSE);
        }
        DestroyWindow(ed.window);
        DeleteObject(ed.font); DeleteObject(ed.headingFont); DeleteObject(ed.background); DeleteObject(ed.input);
        if(IsWindow(owner)) { EnableWindow(owner,TRUE); SetActiveWindow(owner); }
    }
    int m_unfilteredShaderOffset = 0;
    D2D1_RECT_F m_shaderSearchBox = {};
    std::vector<int> FilteredShaders(int ignoredGroup = -1) const
    {
        auto ids = ShaderListOrder();
        std::stable_sort(ids.begin(), ids.end(), [&](int a, int b) {
            return _wcsicmp(ShaderDisplayName(a).c_str(), ShaderDisplayName(b).c_str()) < 0;
        });
        auto q = m_shaderQuery;
        std::transform(q.begin(), q.end(), q.begin(), [](wchar_t c) { return wchar_t(towlower(c)); });
        std::erase_if(ids, [&](int id) {
            std::wstring name = ShaderDisplayName(id);
            std::transform(name.begin(), name.end(), name.begin(), [](wchar_t c) { return wchar_t(towlower(c)); });
            if (name.find(q) == name.npos) return true;
            const bool enabled = m_pSettings->userShaders.shaders[id].enabled != 0;
            if (ignoredGroup != 3 && m_shaderStatus && enabled != (m_shaderStatus == 1)) return true;
            if (ignoredGroup != 2 && m_shaderStages && !(m_shaderStages & StageMask(id))) return true;
            if (ignoredGroup != 4 && m_shaderHotkeyFilter && (!ShaderHotkeyText(id).empty()) != (m_shaderHotkeyFilter == 1)) return true;
            if (ignoredGroup != 5 && m_shaderFavoriteFilter && IsShaderFavorite(id) != (m_shaderFavoriteFilter == 1)) return true;
            return ignoredGroup != 1 && m_shaderCategories && !(m_shaderCategories & CategoryMask(id));
        });
        if (m_shaderSort == 1) std::reverse(ids.begin(), ids.end());
        else if (m_shaderSort >= 2)
        {
            if (m_shaderSort >= 10)
            {
                std::map<int,bool> favorites;
                for (int id : ids) favorites.emplace(id,IsShaderFavorite(id));
                std::stable_sort(ids.begin(), ids.end(), [&](int a,int b) { return int(favorites.at(a)==(m_shaderSort==11)) < int(favorites.at(b)==(m_shaderSort==11)); });
                return ids;
            }
            if (m_shaderSort >= 8)
            {
                std::stable_sort(ids.begin(), ids.end(), [&](int a, int b) { const auto x = ShaderHotkeyText(a), y = ShaderHotkeyText(b); if (x.empty() != y.empty()) return m_shaderSort == 8 ? !x.empty() : x.empty(); return _wcsicmp(x.c_str(),y.c_str()) < 0; });
                return ids;
            }
            const auto key = [&](int id) {
                if (m_shaderSort == 2 || m_shaderSort == 6) { const auto order = AlphabeticalCategories(); const DWORD mask = CategoryMask(id); for (int i = 0; i < int(order.size()); ++i) if (mask & (1UL << order[i])) return m_shaderSort == 6 ? -i : i; return 99; }
                if (m_shaderSort == 3 || m_shaderSort == 7) return m_shaderSort == 7 ? -StageFilter(id) : StageFilter(id);
                const bool enabled = m_pSettings->userShaders.shaders[id].enabled != 0;
                return int(enabled == (m_shaderSort == 5));
            };
            std::stable_sort(ids.begin(), ids.end(), [&](int a, int b) { return key(a) < key(b); });
        }
        return ids;
    }
    void SetShaderQuery(const std::wstring& q)
    {
        if (m_shaderQuery.empty() && !q.empty()) m_unfilteredShaderOffset = m_shaderOffset;
        m_shaderOffset = q.empty() ? m_unfilteredShaderOffset : 0;
        m_shaderQuery = q;
        InvalidateRect(m_hwnd, nullptr, FALSE);
    }
    int m_visibleShaderRows = 1;
    int m_selectedShader = 0, m_shaderOffset = 0;
    int m_scrollDrag = 0;
    float m_scrollGrab = 0;
    D2D1_RECT_F m_scrollTrack = {}, m_scrollThumb = {}, m_shaderList = {};
    void DrawScrollbar(D2D1_RECT_F track, float offset, float extent, float viewport, int target);
    std::wstring m_searchQuery;
    bool m_searchFocused = false;
    D2D1_RECT_F m_searchBox = {};
    // Values as last loaded or saved; the Save button shows how many differ.
    PlaceboSettings m_saved;
    int m_unsaved = 0;
    void DrawSearchBox(D2D1_RECT_F box, bool shader = false);
    void CountUnsaved();

    // Dragging / Active interaction
    D2DControl* m_pDraggingSlider = nullptr;
    D2D1_RECT_F m_draggingTrackRect = {};
    D2DControl* m_stepControl = nullptr;
    int m_stepDirection = 0;
    ULONGLONG m_stepStarted = 0;

    void StopNumberRepeat()
    {
        const bool wasRepeating = m_stepControl != nullptr;
        m_stepControl = nullptr;
        m_stepDirection = 0;
        if (m_hwnd)
            KillTimer(m_hwnd, 18);
        if (wasRepeating && m_hwnd && GetCapture() == m_hwnd)
            ReleaseCapture();
    }

    // Hit regions collected during render pass
    std::vector<HitRegion> m_hitRegions;

    // Pages model
    std::vector<D2DPage> m_pages;

    Direct2DHostWindow(HWND hwnd, PlaceboSettings* settings, bool standalone, bool shaderOnly = false, int parameterShader = -1)
        : m_hwnd(hwnd), m_pSettings(settings), m_standalone(standalone),
          m_shaderOnly(shaderOnly || parameterShader >= 0), m_parameterShader(parameterShader)
    {
        m_accepted = m_applied = m_saved = m_base = *settings;
        const auto playing = ContentProfiles::PlayingProfile();
        m_selection = playing.empty() ? ContentProfiles::DefaultName : playing;
        m_editing = EditTarget();
        if (ParameterOnly())
        {
            m_editing.clear();
            m_selection = ContentProfiles::DefaultName;
        }
        else if (!m_editing.empty())
            LoadEditTarget();
        m_shaderSort = int(std::min(11UL, StatisticsWindowPreferences::Read(ShaderPref(L"MainShaderSort", L"PopupShaderSort"), 0)));
        m_shaderStatus = int(std::min(2UL, StatisticsWindowPreferences::Read(ShaderPref(L"MainShaderStatus", L"PopupShaderStatus"), 0)));
        m_shaderHotkeyFilter = int(std::min(2UL, StatisticsWindowPreferences::Read(ShaderPref(L"MainShaderHotkeyFilter", L"PopupShaderHotkeyFilter"), 0)));
        m_shaderFavoriteFilter = int(std::min(2UL, StatisticsWindowPreferences::Read(ShaderPref(L"MainShaderFavoriteFilter", L"PopupShaderFavoriteFilter"), 0)));
        for (int i = 0; i < 4; ++i)
        {
            const auto key = std::wstring(ShaderPref(L"MainShaderColumn", L"PopupShaderColumn")) + std::to_wstring(i);
            const DWORD value = StatisticsWindowPreferences::Read(key.c_str(), 0);
            m_shaderFractions[i] = value && value <= 10001 ? float(value-1)/10000.f : -1.f;
        }
        m_shaderStages = StatisticsWindowPreferences::Read(ShaderPref(L"MainShaderStages", L"PopupShaderStages"), 0) & 255;
        m_shaderCategories = StatisticsWindowPreferences::Read(ShaderPref(L"MainShaderCategories", L"PopupShaderCategories"), 0) & ((1UL << std::size(CategoryFilters)) - 1);
        if (m_shaderOnly && !ParameterOnly())
        {
            m_popupOpacity = int(std::clamp(StatisticsWindowPreferences::Read(L"PopupShaderOpacity",100),30UL,100UL));
            m_popupPinned = StatisticsWindowPreferences::Read(L"PopupShaderPinned",0)!=0;
        }
        InitPages();
        RestorePosition();
        InitD2D();
    }

    // "Remember Last Page": back to the page, tab and scroll position of the
    // last close. A page or tab that no longer exists keeps the first page.
    void RestorePosition();
    void SavePosition() const;

    ~Direct2DHostWindow()
    {
        // Pending edits are flushed on explicit close, not during graph teardown.
        if(HasComparison() && m_testActive) m_writeBypass(FALSE);
        HideShaderTooltip();
        SavePosition();
        *m_alive = false;
        CloseShaderParameters();
        StopShortcutCapture();
        // The playing video returns to the profile its folder gives it.
        if (m_previewing)
        {
            ContentProfiles::StopPreview();
            if (m_preview)
                m_preview(m_base);
        }
        // Slider changes of the last moments are still waiting for the file.
        SettingsStore::Flush();
        if (m_measureThread.joinable())
        {
            m_measurement->cancel = true;
            m_measureThread.join();
        }
        if (m_editFont)
            DeleteObject(m_editFont);
        if (m_editBrush)
            DeleteObject(m_editBrush);
        DiscardDeviceResources();
    }

    void InitPages();
    HRESULT InitD2D();
    HRESULT CreateTextFormats();
    HRESULT CreateDeviceResources();
    void DiscardDeviceResources();
    void Render();
    void OnLButtonDown(float x, float y);
    void OnMouseMove(float x, float y, WPARAM flags);
    void OnLButtonUp(float x, float y);
    void OnMouseWheel(short delta, float x, float y);
    void RehoverAfterScroll();
    void OnChar(wchar_t ch);
    void OnKeyDown(WPARAM key);

    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
};

// Custom filter role shown in the Scaling / Custom Filters tab. Menu state
// only; it selects which of the five identical role cards is edited.
static int g_customRole = 0;
static const wchar_t* const CustomRoleCard = L"Custom Filter Role";

static std::vector<D2DPage> PreviewPages(PlaceboSettings& settings)
{
    auto source = BuildD2DPages(settings);
    const wchar_t* names[] = {L"General", L"Processing", L"Scaling", L"Color", L"HDR", L"Shaders"};
    // Glyphs every Segoe MDL2 version has; Windows 10 lacks newer ones.
    const wchar_t* icons[] = {L"\xE713", L"\xE9E9", L"\xE9A6", L"\xE790", L"\xE793", L"\xE81E"};
    const wchar_t* help[] = {L"Output precision, display mode switching, background and image analysis.",
                             L"Image cleanup, field processing, dithering and black bar handling.",
                             L"Built-in scaling filters, RTX Video Super Resolution and custom filters.",
                             L"Picture controls and display calibration.",
                             L"HDR output, tone mapping, gamut mapping and tonal zones.",
                             L"User shader chain."};
    std::vector<D2DPage> result;
    for (size_t i = 0; i < 6; ++i)
        result.push_back({names[i], icons[i], names[i], help[i], {}});
    bool roleAdded = false;
    for (auto& page : source)
        for (auto& card : page.cards)
        {
            int target = 0;
            if (page.name == L"General")
                target = 0;
            else if (page.name == L"Processing" || page.name == L"Black Bars / Zoom")
                target = 1;
            else if (page.name == L"Scaling")
                target = 2;
            else if (page.name == L"Color Adjustment" || page.name == L"Color Management")
                target = 3;
            else if (page.name == L"HDR & Color Mapping")
                target = 4;
            else if (page.name == L"Shaders")
                target = 5;
            if (card.title.starts_with(L"Custom:") && !roleAdded)
            {
                D2DCard role{
                    CustomRoleCard, L"The custom filter settings below apply to the selected scaler role.", {}};
                D2DControl c;
                c.name = L"Role";
                c.desc = L"Scaler role whose custom filter is edited.";
                c.kind = ControlKind::Choice;
                for (int i = 0; i < int(std::size(ScalingLabels)); ++i)
                    c.choices.push_back({i, ScalingLabels[i]});
                c.get = [] { return float(g_customRole); };
                c.set = [](float v) { g_customRole = int(v); };
                c.defaultValue = [] { return 0.f; };
                c.reset = [] { g_customRole = 0; };
                role.controls.push_back(std::move(c));
                result[target].cards.push_back(std::move(role));
                roleAdded = true;
            }
            result[target].cards.push_back(std::move(card));
        }
    {
        D2DCard look{L"Menu Appearance", L"Look and behaviour of this settings window. Applies immediately.", {}};
        auto choice = [](const wchar_t* name, const wchar_t* desc, const auto& names, int* field, bool theme)
        {
            D2DControl c;
            c.name = name;
            c.desc = desc;
            c.kind = ControlKind::Choice;
            for (int i = 0; i < int(std::size(names)); ++i)
                c.choices.push_back({i, names[i]});
            c.get = [field] { return float(*field); };
            c.set = [theme](float v)
            { theme ? SetMenuAppearance(int(v), g_menuAccent) : SetMenuAppearance(g_menuTheme, int(v)); };
            c.defaultValue = [] { return 0.f; };
            c.reset = [theme] { theme ? SetMenuAppearance(0, g_menuAccent) : SetMenuAppearance(g_menuTheme, 0); };
            return c;
        };
        look.controls.push_back(choice(L"Theme", L"", MenuThemeNames, &g_menuTheme, true));
        look.controls.push_back(choice(L"Accent Color", L"", MenuAccentNames, &g_menuAccent, false));
        {
            // Automatic follows the Windows display language; embedded
            // translations are listed by their own name ("Deutsch").
            auto languages = std::make_shared<std::vector<std::wstring>>(std::vector<std::wstring>{L"", L"en"});
            for (const auto& name : MenuTranslation::Embedded())
                languages->push_back(name);
            D2DControl c;
            c.name = L"Language";
            c.desc = L"Language of this settings window. Automatic follows Windows; missing translations show English.";
            c.kind = ControlKind::Choice;
            c.choices.push_back({0, L"Automatic (Windows)"});
            c.choices.push_back({1, L"English"});
            for (int i = 2; i < int(languages->size()); ++i)
                c.choices.push_back({i, MenuTranslation::NativeName((*languages)[i])});
            c.get = [languages]
            {
                const auto current = g_menuLanguage == L"en" ? g_menuLanguage : MenuTranslation::Upper(g_menuLanguage);
                const auto found = std::find(languages->begin(), languages->end(), current);
                return float(found == languages->end() ? 0 : found - languages->begin());
            };
            c.set = [languages](float v)
            { SetMenuLanguage((*languages)[std::clamp(int(v), 0, int(languages->size()) - 1)]); };
            c.defaultValue = [] { return 0.f; };
            c.reset = [] { SetMenuLanguage(L""); };
            look.controls.push_back(std::move(c));
        }
        {
            D2DControl c;
            c.name = L"Remember Last Page";
            c.desc = L"Opens this window on the page you left.";
            c.kind = ControlKind::Toggle;
            c.minVal = 0;
            c.maxVal = 1;
            c.stepVal = 1;
            c.get = [] { return g_menuRememberPage ? 1.f : 0.f; };
            c.set = [](float v) { SetMenuRememberPage(v != 0); };
            c.defaultValue = [] { return 0.f; };
            c.reset = [] { SetMenuRememberPage(false); };
            look.controls.push_back(std::move(c));
        }
        result[0].cards.push_back(std::move(look));
    }
    result.push_back(ProfilePage::Build(settings));
    result.push_back(ShortcutsPage::Build());
    return result;
}

static std::wstring TabGroup(const D2DPage& page, const D2DCard& card)
{
    const auto& title = card.title;
    if (!card.tab.empty())
        return card.tab;
    if (page.name == L"General")
        return title == L"Background & Transparency" ? L"Background"
               : title == L"Menu Appearance"         ? L"Appearance"
                                                     : L"Output";
    if (page.name == L"Processing")
        return title == L"Debanding" || title == L"Adaptive Sharpen" ? L"Image Cleanup"
               : title == L"Detection & Zoom"                        ? L"Black Bars / Zoom"
                                                                     : L"Deinterlacing & Dithering";
    if (page.name == L"Scaling")
        return title.starts_with(L"Custom:") || title == CustomRoleCard ? L"Custom Filters" : L"Filters";
    if (page.name == L"Color")
        return title == L"Picture Controls" ? L"Picture Controls" : L"Calibration";
    if (page.name == L"HDR")
    {
        if (title == L"HDR Output" || title == L"HDR Peak Detection")
            return L"Output & Peak Detection";
        if (title == L"Shadows" || title == L"Midtones" || title == L"Highlights")
            return L"Tone Controls";
        if (title == L"Gamut Mapping Constants" || title == L"Mapping LUT Quality" || title == L"Mapping Visualization")
            return L"Gamut Mapping";
        return L"Tone Mapping";
    }
    return title;
}

// Only the custom filter card of the selected role is shown.
static bool HiddenCustomRole(const D2DPage& page, const D2DCard& card)
{
    if (!card.title.starts_with(L"Custom:"))
        return false;
    int index = 0;
    for (const auto& other : page.cards)
    {
        if (&other == &card)
            return index != g_customRole;
        index += other.title.starts_with(L"Custom:");
    }
    return false;
}

static std::vector<std::wstring> CardTabs(const D2DPage& page)
{
    std::vector<std::wstring> result;
    for (const auto& card : page.cards)
    {
        const auto group = TabGroup(page, card);
        if (std::find(result.begin(), result.end(), group) == result.end())
            result.push_back(group);
    }
    return result;
}

// One editor per player root and shader, including hosts on different UI threads.
// Only HWNDs cross threads; the owning UI thread retains the editor and draft.
static std::mutex ParameterWindowLock;
static std::map<std::pair<HWND,int>,HWND> ParameterWindows;
static constexpr UINT FocusParameterWindow = WM_APP + 341;

struct ShaderParameterFrame
{
    Direct2DHostWindow* source = nullptr;
    std::shared_ptr<bool> sourceAlive;
    int id = -1;
    HWND player = nullptr;
    HWND host = nullptr, ok = nullptr, cancel = nullptr;
    PlaceboSettings opening, draft, last, previewBase;
    unsigned touched = 0;
    bool touchedAuto = false, touchedOrder = false;
    std::wstring selection, editing, display;
    int palette = -1;
    HFONT font = nullptr;
    bool owned = false;
    bool Valid() const
    {
        return sourceAlive && *sourceAlive && source->m_selection == selection &&
            source->m_editing == editing && display == source->m_base.displayProfile;
    }
};

void Direct2DHostWindow::CloseShaderParameters()
{
    while (!m_parameterWindows.empty())
    {
        const HWND window = m_parameterWindows.begin()->second;
        m_parameterWindows.erase(m_parameterWindows.begin());
        if (IsWindow(window)) DestroyWindow(window);
    }
}

LRESULT CALLBACK Direct2DHostWindow::ParameterFrameProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    auto* f = reinterpret_cast<ShaderParameterFrame*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE)
    {
        f = static_cast<ShaderParameterFrame*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(f));
        return TRUE;
    }
    if (!f) return DefWindowProcW(hwnd,msg,wp,lp);
    switch (msg)
    {
    case FocusParameterWindow:
        ShowWindow(hwnd,SW_RESTORE); SetForegroundWindow(hwnd); return 0;
    case WM_GETMINMAXINFO:
        {
            auto* limits = reinterpret_cast<MINMAXINFO*>(lp);
            limits->ptMinTrackSize.x = MulDiv(560,GetDpiForWindow(hwnd),96);
            limits->ptMinTrackSize.y = MulDiv(140,GetDpiForWindow(hwnd),96);
        }
        return 0;
    case WM_NCHITTEST:
        {
            const auto hit = DefWindowProcW(hwnd,msg,wp,lp);
            if (hit != HTCLIENT) return hit;
            POINT p = {GET_X_LPARAM(lp),GET_Y_LPARAM(lp)}; ScreenToClient(hwnd,&p);
            RECT r = {}; GetClientRect(hwnd,&r);
            const int dpi = GetDpiForWindow(hwnd);
            if (p.y < MulDiv(36,dpi,96) && p.x < r.right-MulDiv(156,dpi,96)) return HTCAPTION;
            return HTCLIENT;
        }
    case WM_SIZE:
        if (f->host)
        {
            RECT r = {}; GetClientRect(hwnd,&r);
            const int dpi = GetDpiForWindow(hwnd);
            const int bar = MulDiv(36,dpi,96), bw = MulDiv(68,dpi,96), gap = MulDiv(6,dpi,96);
            MoveWindow(f->ok, std::max(0L,r.right-2*bw-2*gap), gap, bw, bar-2*gap, TRUE);
            MoveWindow(f->cancel, std::max(0L,r.right-bw-gap), gap, bw, bar-2*gap, TRUE);
            MoveWindow(f->host,0,bar,r.right,std::max(0L,r.bottom-bar),TRUE);
        }
        return 0;
    case WM_TIMER:
        if (wp == 1)
        {
            if (!f->Valid()) { DestroyWindow(hwnd); return 0; }
            auto* child = reinterpret_cast<Direct2DHostWindow*>(GetWindowLongPtrW(f->host,GWLP_USERDATA));
            if (child && !child->m_pending && !child->m_edit && GetCapture()!=f->host)
            {
                const auto& current = *f->source->m_pSettings;
                auto& baseline = f->opening.userShaders.shaders[f->id];
                const auto& now = current.userShaders.shaders[f->id];
                for (int i=0; i<ShaderCatalog[f->id].count && i<32; ++i)
                {
                    const unsigned bit=1u<<i;
                    if (!(f->touched & bit))
                    {
                        baseline.overrides=(baseline.overrides & ~bit)|(now.overrides & bit);
                        baseline.values[i]=now.values[i];
                    }
                }
                if (!f->touchedAuto) f->opening.shaderAutoOrder = f->last.shaderAutoOrder = current.shaderAutoOrder;
                if (!f->touchedOrder)
                {
                    memcpy(f->opening.userShaders.order,current.userShaders.order,sizeof(current.userShaders.order));
                    memcpy(f->last.userShaders.order,current.userShaders.order,sizeof(current.userShaders.order));
                }
                if (memcmp(&f->draft,&current,sizeof(PlaceboSettings)))
                {
                    f->draft = f->previewBase = current;
                    child->m_base = child->m_accepted = child->m_applied = current;
                    // Preserve last values of edited slots for conditional Cancel.
                    auto& last = f->last.userShaders.shaders[f->id];
                    for (int i=0;i<ShaderCatalog[f->id].count && i<32;++i)
                    {
                        const unsigned bit=1u<<i;
                        if (!(f->touched & bit))
                        {
                            last.overrides=(last.overrides & ~bit)|(now.overrides & bit);
                            last.values[i]=now.values[i];
                        }
                    }
                    InvalidateRect(f->host,nullptr,FALSE);
                }
            }
            if (f->palette != g_menuPaletteVersion)
            {
                f->palette = g_menuPaletteVersion;
                ApplyMenuFrameColors(hwnd);
                InvalidateRect(hwnd,nullptr,TRUE);
                InvalidateRect(f->ok,nullptr,TRUE);
                InvalidateRect(f->cancel,nullptr,TRUE);
                InvalidateRect(f->host,nullptr,FALSE);
            }
        }
        return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT:
        {
            PAINTSTRUCT ps; HDC dc=BeginPaint(hwnd,&ps);
            RECT r={}; GetClientRect(hwnd,&r);
            const auto palette=CurrentMenuPalette();
            HBRUSH bg=CreateSolidBrush(MenuColorRef(palette.app));
            FillRect(dc,&r,bg); DeleteObject(bg);
            const int dpi=GetDpiForWindow(hwnd);
            r.bottom=MulDiv(36,dpi,96);
            bg=CreateSolidBrush(MenuColorRef(palette.cardHeader)); FillRect(dc,&r,bg); DeleteObject(bg);
            r.left=MulDiv(14,dpi,96); r.right-=MulDiv(156,dpi,96);
            const auto title=f->Valid()?f->source->ShaderDisplayName(f->id):std::wstring();
            SetBkMode(dc,TRANSPARENT); SetTextColor(dc,MenuColorRef(palette.textMain));
            const auto old=SelectObject(dc,f->font?f->font:GetStockObject(DEFAULT_GUI_FONT));
            DrawTextW(dc,title.c_str(),-1,&r,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
            SelectObject(dc,old); EndPaint(hwnd,&ps); return 0;
        }
    case WM_DRAWITEM:
        {
            auto* d=reinterpret_cast<DRAWITEMSTRUCT*>(lp);
            if (d->CtlID!=IDOK && d->CtlID!=IDCANCEL) break;
            const auto palette=CurrentMenuPalette();
            auto r=d->rcItem;
            HBRUSH bg=CreateSolidBrush(MenuColorRef(d->itemState&ODS_SELECTED?palette.activeBg:palette.input));
            FillRect(d->hDC,&r,bg); DeleteObject(bg);
            HBRUSH edge=CreateSolidBrush(MenuColorRef(d->itemState&ODS_FOCUS?palette.accent:palette.border));
            FrameRect(d->hDC,&r,edge); DeleteObject(edge);
            SetBkMode(d->hDC,TRANSPARENT); SetTextColor(d->hDC,MenuColorRef(palette.textMain));
            const auto old=SelectObject(d->hDC,f->font?f->font:GetStockObject(DEFAULT_GUI_FONT));
            const auto label=Tr(d->CtlID==IDOK?L"OK":L"Cancel");
            DrawTextW(d->hDC,label.c_str(),-1,&r,DT_SINGLELINE|DT_VCENTER|DT_CENTER|DT_NOPREFIX);
            SelectObject(d->hDC,old); return TRUE;
        }
    case WM_COMMAND:
        if (LOWORD(wp) != IDOK && LOWORD(wp) != IDCANCEL) break;
        if (f->Valid())
        {
            auto* child = reinterpret_cast<Direct2DHostWindow*>(GetWindowLongPtrW(f->host,GWLP_USERDATA));
            if (child)
            {
                child->StopShortcutCapture();
                if (LOWORD(wp) == IDOK && !child->CommitParameterHotkey()) return 0;
                child->EndEdit(); if (child->m_pending) child->Preview();
            }
            if (LOWORD(wp) == IDCANCEL)
            {
                auto& target = *f->source->m_pSettings;
                bool changed = MergeShaderParameterDelta(target,f->last,f->opening,f->id,true);
                if (f->touchedAuto && target.shaderAutoOrder == f->last.shaderAutoOrder)
                {
                    target.shaderAutoOrder = f->opening.shaderAutoOrder;
                    changed = true;
                }
                // A chain move affects all shaders. Never restore the opening
                // permutation if another editor has subsequently changed it.
                if (f->touchedOrder && !memcmp(target.userShaders.order,f->last.userShaders.order,sizeof(target.userShaders.order)))
                {
                    memcpy(target.userShaders.order,f->opening.userShaders.order,sizeof(target.userShaders.order));
                    changed = true;
                }
                if (changed) f->source->Changed();
            }
        }
        DestroyWindow(hwnd); return 0;
    case WM_CLOSE:
        SendMessageW(hwnd,WM_COMMAND,IDOK,0); return 0;
    case WM_NCDESTROY:
        {
            std::lock_guard<std::mutex> lock(ParameterWindowLock);
            const auto it=ParameterWindows.find({f->player,f->id});
            if (it!=ParameterWindows.end() && it->second==hwnd) ParameterWindows.erase(it);
        }
        if (f->sourceAlive && *f->sourceAlive)
        {
            auto& windows = f->source->m_parameterWindows;
            const auto it = windows.find(f->id);
            if (it != windows.end() && it->second == hwnd) windows.erase(it);
        }
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,0);
        if (f->font) DeleteObject(f->font);
        if (f->owned) delete f;
        break;
    }
    return DefWindowProcW(hwnd,msg,wp,lp);
}

void Direct2DHostWindow::OpenShaderParameters(int id)
{
    if (ParameterOnly() || !ShaderListed(id)) return;
    if (const auto it = m_parameterWindows.find(id); it != m_parameterWindows.end())
    {
        if (IsWindow(it->second)) { ShowWindow(it->second,SW_RESTORE); SetForegroundWindow(it->second); return; }
        m_parameterWindows.erase(it);
    }
    EndEdit();
    if (m_pending) Preview();
    // Both settings hosts are owned by the player. GA_ROOTOWNER walks
    // the owned popup chain back to that player window.
    const HWND player=GetAncestor(m_hwnd,GA_ROOTOWNER);
    const auto key=std::make_pair(player,id);
    {
        std::lock_guard<std::mutex> lock(ParameterWindowLock);
        const auto it=ParameterWindows.find(key);
        if (it!=ParameterWindows.end())
        {
            if (!it->second) return; // another UI thread is creating it
            if (IsWindow(it->second))
            { PostMessageW(it->second,FocusParameterWindow,0,0); return; }
            ParameterWindows.erase(it);
        }
        ParameterWindows.emplace(key,nullptr);
    }
    // Remove an unfulfilled reservation on any creation failure.
    struct Reservation
    {
        std::pair<HWND,int> key;
        ~Reservation()
        {
            std::lock_guard<std::mutex> lock(ParameterWindowLock);
            const auto it=ParameterWindows.find(key);
            if (it!=ParameterWindows.end() && !it->second) ParameterWindows.erase(it);
        }
    } reservation{key};
    auto frame = std::make_unique<ShaderParameterFrame>();
    frame->player=player;
    frame->source = this; frame->sourceAlive = m_alive; frame->id = id;
    frame->opening = frame->draft = frame->last = frame->previewBase = *m_pSettings;
    frame->selection = m_selection; frame->editing = m_editing; frame->display = m_base.displayProfile;
    const auto module = reinterpret_cast<HINSTANCE>(GetWindowLongPtrW(m_hwnd,GWLP_HINSTANCE));
    WNDCLASSW wc = {}; wc.hInstance = module; wc.lpfnWndProc = ParameterFrameProc;
    wc.lpszClassName = L"FrankyShaderParameterFrame"; wc.hCursor = LoadCursorW(nullptr,IDC_ARROW);
    if (!RegisterClassW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return;
    RECT owner = {}; GetWindowRect(m_hwnd,&owner);
    const int dpi = GetDpiForWindow(m_hwnd);
    const int width = MulDiv(760,dpi,96), height = MulDiv(std::clamp(170+ShaderCatalog[id].count*70,310,770),dpi,96);
    HWND window = CreateWindowExW(WS_EX_TOOLWINDOW,wc.lpszClassName,ShaderDisplayName(id).c_str(),
        WS_POPUP|WS_THICKFRAME,owner.left+32,owner.top+32,width,height,
        GetAncestor(m_hwnd,GA_ROOT),nullptr,module,frame.get());
    if (!window) return;
    frame->owned = true;
    auto* f = frame.release();
    f->font=CreateFontW(-MulDiv(14,dpi,96),0,0,0,FW_SEMIBOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,MenuGdiFont());
    f->ok = CreateWindowW(L"BUTTON",Tr(L"OK").c_str(),WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_OWNERDRAW,0,0,0,0,window,reinterpret_cast<HMENU>(INT_PTR(IDOK)),module,nullptr);
    f->cancel = CreateWindowW(L"BUTTON",Tr(L"Cancel").c_str(),WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_OWNERDRAW,0,0,0,0,window,reinterpret_cast<HMENU>(INT_PTR(IDCANCEL)),module,nullptr);
    auto* child = new Direct2DHostWindow(nullptr,&f->draft,true,true,id);
    child->m_preview = [f](const PlaceboSettings& next) -> HRESULT
    {
        if (!f->Valid()) return E_FAIL;
        const auto& before=f->previewBase.userShaders.shaders[f->id];
        const auto& after=next.userShaders.shaders[f->id];
        for (int i=0;i<ShaderCatalog[f->id].count && i<32;++i)
        {
            const unsigned bit=1u<<i;
            if (((before.overrides^after.overrides)&bit)||before.values[i]!=after.values[i]) f->touched|=bit;
        }
        auto& target = *f->source->m_pSettings;
        bool changed = MergeShaderParameterDelta(target,f->previewBase,next,f->id);
        if (f->previewBase.shaderAutoOrder != next.shaderAutoOrder)
        {
            f->touchedAuto = true;
            target.shaderAutoOrder = f->last.shaderAutoOrder = next.shaderAutoOrder;
            changed = true;
        }
        if (memcmp(f->previewBase.userShaders.order,next.userShaders.order,sizeof(next.userShaders.order)))
        {
            // Reject a stale permutation rather than overwriting a later move.
            if (!memcmp(target.userShaders.order,f->previewBase.userShaders.order,sizeof(next.userShaders.order)))
            {
                f->touchedOrder = true;
                memcpy(target.userShaders.order,next.userShaders.order,sizeof(next.userShaders.order));
                memcpy(f->last.userShaders.order,next.userShaders.order,sizeof(next.userShaders.order));
                changed = true;
            }
        }
        if (changed) f->source->Changed();
        MergeShaderParameterDelta(f->last,f->previewBase,next,f->id);
        f->previewBase=next;
        return S_OK;
    };
    f->host = CreateWindowExW(0,L"FrankyDirect2DSettingsHost",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP,
        0,0,1,1,window,nullptr,module,child);
    if (!f->host) { DestroyWindow(window); return; }
    m_parameterWindows[id] = window;
    {
        std::lock_guard<std::mutex> lock(ParameterWindowLock);
        ParameterWindows[key]=window;
    }
    ApplyMenuFrameColors(window);
    SetTimer(window,1,200,nullptr);
    SendMessageW(window,WM_SIZE,0,0);
    ShowWindow(window,SW_SHOW);
}

void Direct2DHostWindow::RestorePosition()
{
    if (ParameterOnly()) return;
    if (m_shaderOnly)
    {
        m_scrollY = float(StatisticsWindowPreferences::Read(L"PopupShaderScroll",0));
        m_shaderOffset = int(StatisticsWindowPreferences::Read(L"PopupShaderOffset",0));
        return;
    }
    if (!g_menuRememberPage)
        return;
    const auto at = LoadMenuPosition();
    for (size_t i = 0; i < m_pages.size(); ++i)
        if (m_pages[i].name == at.page)
        {
            m_activePage = int(i);
            const auto tabs = CardTabs(m_pages[i]);
            const auto tab = std::find(tabs.begin(), tabs.end(), at.tab);
            m_activeCard = tab != tabs.end() ? int(tab - tabs.begin()) : 0;
            // Render clamps it to the page's height.
            m_scrollY = float(at.scroll);
            return;
        }
}

void Direct2DHostWindow::SavePosition() const
{
    if (ParameterOnly()) return;
    if (m_shaderOnly)
    {
        StatisticsWindowPreferences::Write(L"PopupShaderScroll", DWORD(std::max(0.f,m_scrollY)));
        StatisticsWindowPreferences::Write(L"PopupShaderOffset", DWORD(std::max(0,m_shaderOffset)));
        return;
    }
    if (!g_menuRememberPage || m_activePage < 0 || m_activePage >= int(m_pages.size()))
        return;
    MenuPosition at;
    at.page = m_pages[size_t(m_activePage)].name;
    const auto tabs = CardTabs(m_pages[size_t(m_activePage)]);
    if (m_activeCard >= 0 && m_activeCard < int(tabs.size()))
        at.tab = tabs[size_t(m_activeCard)];
    at.scroll = int(m_scrollY);
    SaveMenuPosition(at);
}

void Direct2DHostWindow::InitPages()
{
    StopNumberRepeat();
    ++m_generation;
    m_pages = PreviewPages(*m_pSettings);
    m_shortcutLeaves = ShortcutsPage::g_leaves;
    if (ParameterOnly() && ShaderListed(m_parameterShader))
        for (auto& page : m_pages)
            if (page.name == L"Shaders")
                for (auto& card : page.cards)
                    if (card.title == ShaderCatalog[m_parameterShader].label)
                    {
                        D2DControl hotkey;
                        hotkey.name = L"Hotkey";
                        hotkey.desc = L"Toggle Shader";
                        hotkey.kind = ControlKind::Shortcut;
                        hotkey.treeLevel = 1;
                        hotkey.shortcut = ParameterShortcut;
                        hotkey.get = [this] { return float(m_parameterHotkeyEdited ? m_parameterHotkey : Shortcuts::CustomCombo(ParameterTarget())); };
                        hotkey.defaultValue = [] { return 0.f; };
                        card.controls.push_back(std::move(hotkey));
                    }
    if (m_shaderOnly)
    {
        std::erase_if(m_pages, [](const D2DPage& page) { return page.name != L"Shaders"; });
        m_activePage = m_activeCard = 0;
    }
    TranslatePages(m_pages);
    CountUnsaved();
}

HRESULT Direct2DHostWindow::InitD2D()
{
    HRESULT hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, m_pD2DFactory.GetAddressOf());
    if (FAILED(hr))
        return hr;

    hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED,
                             __uuidof(IDWriteFactory),
                             reinterpret_cast<IUnknown**>(m_pDWriteFactory.GetAddressOf()));
    if (FAILED(hr))
        return hr;

    return CreateTextFormats();
}

// Text formats for the menu language; rebuilt when the language changes.
HRESULT Direct2DHostWindow::CreateTextFormats()
{
    // Cached layouts and row heights belong to the old formats.
    m_layouts.clear();
    m_cardLayouts.clear();
    const wchar_t* fontName = L"Segoe UI";
    const auto locale = MenuLocale();
    const auto makeFormat = [&](DWRITE_FONT_WEIGHT weight, float size, ComPtr<IDWriteTextFormat>& out)
    {
        m_pDWriteFactory->CreateTextFormat(fontName,
                                           nullptr,
                                           weight,
                                           DWRITE_FONT_STYLE_NORMAL,
                                           DWRITE_FONT_STRETCH_NORMAL,
                                           size,
                                           locale.c_str(),
                                           out.ReleaseAndGetAddressOf());
    };

    makeFormat(DWRITE_FONT_WEIGHT_SEMI_BOLD, 24.0f, m_fmtTitle);
    makeFormat(DWRITE_FONT_WEIGHT_MEDIUM, 13.0f, m_fmtSubtitle);
    makeFormat(DWRITE_FONT_WEIGHT_SEMI_BOLD, 14.0f, m_fmtNav);
    makeFormat(DWRITE_FONT_WEIGHT_SEMI_BOLD, 16.0f, m_fmtCardTitle);
    makeFormat(DWRITE_FONT_WEIGHT_MEDIUM, 12.0f, m_fmtCardSubtitle);
    makeFormat(DWRITE_FONT_WEIGHT_MEDIUM, 14.0f, m_fmtLabel);
    makeFormat(DWRITE_FONT_WEIGHT_MEDIUM, 12.0f, m_fmtDesc);
    // Text fields match the choice boxes beside them.
    makeFormat(DWRITE_FONT_WEIGHT_MEDIUM, 14.0f, m_fmtTextField);
    makeFormat(DWRITE_FONT_WEIGHT_MEDIUM, 13.0f, m_fmtValue);
    makeFormat(DWRITE_FONT_WEIGHT_MEDIUM, 14.f, m_fmtChoice);
    makeFormat(DWRITE_FONT_WEIGHT_MEDIUM, 12.f, m_fmtRange);
    // Windows 11 icons where installed; Segoe MDL2 uses the same code points.
    const wchar_t* iconFont = L"Segoe MDL2 Assets";
    ComPtr<IDWriteFontCollection> fonts;
    UINT32 index = 0;
    BOOL fluent = FALSE;
    if (SUCCEEDED(m_pDWriteFactory->GetSystemFontCollection(fonts.GetAddressOf())) &&
        SUCCEEDED(fonts->FindFamilyName(L"Segoe Fluent Icons", &index, &fluent)) && fluent)
        iconFont = L"Segoe Fluent Icons";
    m_pDWriteFactory->CreateTextFormat(iconFont,
                                       nullptr,
                                       fluent ? DWRITE_FONT_WEIGHT_NORMAL : DWRITE_FONT_WEIGHT_SEMI_BOLD,
                                       DWRITE_FONT_STYLE_NORMAL,
                                       DWRITE_FONT_STRETCH_NORMAL,
                                       20.0f,
                                       locale.c_str(),
                                       m_fmtIcon.ReleaseAndGetAddressOf());

    if (!m_fmtTitle || !m_fmtSubtitle || !m_fmtNav || !m_fmtCardTitle || !m_fmtCardSubtitle || !m_fmtLabel ||
        !m_fmtDesc || !m_fmtTextField || !m_fmtValue || !m_fmtChoice || !m_fmtRange || !m_fmtIcon)
        return E_FAIL;
    if (m_fmtDesc)
        m_fmtDesc->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
    if (m_fmtValue)
    {
        m_fmtValue->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        m_fmtValue->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        m_fmtValue->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    }
    m_fmtChoice->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    m_fmtChoice->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    m_fmtRange->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    m_fmtRange->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    // One line like the single-line edit control.
    m_fmtTextField->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    m_fmtTextField->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    m_fmtIcon->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    m_fmtIcon->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    return S_OK;
}

HRESULT Direct2DHostWindow::CreateDeviceResources()
{
    if (m_pRenderTarget)
        return S_OK;

    RECT rc;
    GetClientRect(m_hwnd, &rc);
    D2D1_SIZE_U size = D2D1::SizeU(rc.right - rc.left, rc.bottom - rc.top);
    if (size.width == 0 || size.height == 0)
        size = D2D1::SizeU(1024, 720);

    D2D1_RENDER_TARGET_PROPERTIES rtp = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));

    D2D1_HWND_RENDER_TARGET_PROPERTIES hrtp = D2D1::HwndRenderTargetProperties(m_hwnd, size);

    if (!m_pD2DFactory)
        return E_FAIL;
    HRESULT hr = m_pD2DFactory->CreateHwndRenderTarget(rtp, hrtp, m_pRenderTarget.GetAddressOf());
    if (FAILED(hr))
        return hr;
    m_pRenderTarget->SetDpi(float(GetDpiForWindow(m_hwnd)), float(GetDpiForWindow(m_hwnd)));

    // Solid color brushes
    const auto p = CurrentMenuPalette();
    m_pRenderTarget->CreateSolidColorBrush(D2D1::ColorF(p.app), m_brushBgApp.GetAddressOf());
    m_pRenderTarget->CreateSolidColorBrush(D2D1::ColorF(p.sidebar), m_brushBgSidebar.GetAddressOf());
    m_pRenderTarget->CreateSolidColorBrush(D2D1::ColorF(p.card), m_brushBgCard.GetAddressOf());
    m_pRenderTarget->CreateSolidColorBrush(D2D1::ColorF(p.cardHeader), m_brushBgCardHeader.GetAddressOf());
    m_pRenderTarget->CreateSolidColorBrush(D2D1::ColorF(p.border), m_brushBorderCard.GetAddressOf());
    m_pRenderTarget->CreateSolidColorBrush(p.light ? D2D1::ColorF(0, 0, 0, .07f) : D2D1::ColorF(1, 1, 1, .05f),
                                           m_brushBorderSubtle.GetAddressOf());
    m_pRenderTarget->CreateSolidColorBrush(D2D1::ColorF(p.textMain), m_brushTextMain.GetAddressOf());
    m_pRenderTarget->CreateSolidColorBrush(D2D1::ColorF(p.textMuted), m_brushTextMuted.GetAddressOf());
    m_pRenderTarget->CreateSolidColorBrush(D2D1::ColorF(p.textDim), m_brushTextDim.GetAddressOf());
    m_pRenderTarget->CreateSolidColorBrush(D2D1::ColorF(p.accent), m_brushAccent.GetAddressOf());
    m_pRenderTarget->CreateSolidColorBrush(D2D1::ColorF(p.accentHover), m_brushAccentHover.GetAddressOf());
    m_pRenderTarget->CreateSolidColorBrush(D2D1::ColorF(p.input), m_brushInputBg.GetAddressOf());
    m_pRenderTarget->CreateSolidColorBrush(D2D1::ColorF(p.accent, .18f), m_brushHoverBg.GetAddressOf());
    m_pRenderTarget->CreateSolidColorBrush(D2D1::ColorF(p.activeBg), m_brushActiveBg.GetAddressOf());
    m_pRenderTarget->CreateSolidColorBrush(D2D1::ColorF(p.toggleOn), m_brushToggleOn.GetAddressOf());
    m_pRenderTarget->CreateSolidColorBrush(D2D1::ColorF(p.toggleOff), m_brushToggleOff.GetAddressOf());
    m_pRenderTarget->CreateSolidColorBrush(D2D1::ColorF(p.toggleOff), m_brushSliderTrack.GetAddressOf());
    m_pRenderTarget->CreateSolidColorBrush(D2D1::ColorF(p.accent), m_brushSliderFill.GetAddressOf());
    m_pRenderTarget->CreateSolidColorBrush(D2D1::ColorF(p.sliderThumb), m_brushSliderThumb.GetAddressOf());

    if (!m_brushBgApp || !m_brushBgSidebar || !m_brushBgCard || !m_brushBgCardHeader || !m_brushBorderCard ||
        !m_brushBorderSubtle || !m_brushTextMain || !m_brushTextMuted || !m_brushTextDim || !m_brushAccent ||
        !m_brushAccentHover || !m_brushInputBg || !m_brushHoverBg || !m_brushActiveBg || !m_brushToggleOn ||
        !m_brushToggleOff || !m_brushSliderTrack || !m_brushSliderFill || !m_brushSliderThumb)
    {
        DiscardDeviceResources();
        return E_OUTOFMEMORY;
    }
    return S_OK;
}

void Direct2DHostWindow::DiscardDeviceResources()
{
    m_pRenderTarget.Reset();
    m_brushBgApp.Reset();
    m_brushBgSidebar.Reset();
    m_brushBgCard.Reset();
    m_brushBgCardHeader.Reset();
    m_brushBorderCard.Reset();
    m_brushBorderSubtle.Reset();
    m_brushTextMain.Reset();
    m_brushTextMuted.Reset();
    m_brushTextDim.Reset();
    m_brushAccent.Reset();
    m_brushAccentHover.Reset();
    m_brushInputBg.Reset();
    m_brushHoverBg.Reset();
    m_brushActiveBg.Reset();
    m_brushToggleOn.Reset();
    m_brushToggleOff.Reset();
    m_brushSliderTrack.Reset();
    m_brushSliderFill.Reset();
    m_brushSliderThumb.Reset();
    m_brushToggleTrack.Reset();
}

void Direct2DHostWindow::Render()
{
    if (!m_fmtTitle || !m_fmtSubtitle || !m_fmtNav || !m_fmtCardTitle || !m_fmtCardSubtitle || !m_fmtLabel ||
        !m_fmtDesc || !m_fmtTextField || !m_fmtValue || !m_fmtIcon)
        return;
    // A new theme or accent colour rebuilds all brushes.
    // A new menu language rebuilds the translated settings model.
    if (m_languageVersion != g_menuLanguageVersion || m_profileVersion != ProfilePage::g_version ||
        m_shortcutsVersion != ShortcutsPage::g_version)
    {
        if (m_languageVersion != g_menuLanguageVersion)
            CreateTextFormats();
        m_languageVersion = g_menuLanguageVersion;
        m_profileVersion = ProfilePage::g_version;
        m_shortcutsVersion = ShortcutsPage::g_version;
        InitPages();
        if (!m_shaderOnly) SyncProfiles();
        // Controls and tabs may have moved: drop highlights left at old places.
        m_hoverRect = m_previousHoverRect = m_pressRect = {};
        m_hoverTab = -1;
        // Profiles come and go: open a requested profile tab, keep the index valid.
        if (m_activePage >= 0 && m_activePage < int(m_pages.size()) && m_pages[m_activePage].name == L"Profiles")
        {
            const auto tabs = CardTabs(m_pages[m_activePage]);
            const auto wanted = std::find(tabs.begin(), tabs.end(), ProfilePage::g_selectTab);
            if (wanted != tabs.end())
                m_activeCard = int(wanted - tabs.begin());
            else if (m_activeCard >= int(tabs.size()))
                m_activeCard = 0;
            m_previousCard = -1;
        }
        ProfilePage::g_selectTab.clear();
    }
    if (m_paletteVersion != g_menuPaletteVersion)
    {
        DiscardDeviceResources();
        m_paletteVersion = g_menuPaletteVersion;
        if (m_editBrush)
            DeleteObject(m_editBrush);
        m_editBrush = CreateSolidBrush(MenuColorRef(CurrentMenuPalette().input));
        // The window around the menu (standalone window or the player's
        // property frame) follows the theme as well.
        const HWND root = GetAncestor(m_hwnd, GA_ROOT);
        ApplyMenuFrameColors(root);
        if (!m_standalone)
            RedrawWindow(root, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
    }
    if (FAILED(CreateDeviceResources()))
        return;

    m_hitRegions.clear();
    m_fmtNav->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);

    D2D1_SIZE_F size = m_pRenderTarget->GetSize();
    m_pRenderTarget->BeginDraw();
    m_pRenderTarget->Clear(D2D1::ColorF(CurrentMenuPalette().app));

    const float sidebarW = m_shaderOnly ? 0.f : 60.f;

    // Draw the expanded navigation after the settings so it overlays the content.
    auto drawNavigation = [&]()
    {
        const float sidebarW = SettingsLayout::SidebarWidth;
        m_hitRegions.clear();
        // 1. Sidebar Background
        D2D1_RECT_F sidebarRect = D2D1::RectF(0, 0, sidebarW, size.height);
        const auto sidebarShape = D2D1::RoundedRect(sidebarRect, SidebarCornerRadius, SidebarCornerRadius);
        if (!DrawFrostedSidebar(m_pRenderTarget.Get(), sidebarW, size.height))
            m_pRenderTarget->FillRoundedRectangle(sidebarShape, m_brushBgSidebar.Get());
        m_pRenderTarget->DrawRoundedRectangle(sidebarShape, m_brushBorderCard.Get(), 1.f);

        // The menu button stays where the rail shows it and closes the drawer.
        for (int line = 0; line < 3; ++line)
            m_pRenderTarget->DrawLine(
                D2D1::Point2F(20, 20.f + line * 6), D2D1::Point2F(40, 20.f + line * 6), m_brushTextMain.Get(), 2);
        m_pRenderTarget->DrawText(
            L"FrankyRenderer", 14, m_fmtNav.Get(), D2D1::RectF(60, 17, sidebarW - 16, 40), m_brushTextMain.Get());

        // 3. Navigation List
        float navY = 64.0f;
        for (size_t i = 0; i < m_pages.size(); ++i)
        {
            D2D1_RECT_F itemRect = D2D1::RectF(12, navY, sidebarW - 12, navY + 28);
            D2D1_ROUNDED_RECT roundedItem = D2D1::RoundedRect(itemRect, 6.0f, 6.0f);

            bool hasMatches = false;
            if (!m_searchQuery.empty())
            {
                for (const auto& card : m_pages[i].cards)
                {
                    for (const auto& c : card.controls)
                    {
                        if (SearchShows(c, card, m_pages[i], m_searchQuery))
                        {
                            hasMatches = true;
                            break;
                        }
                    }
                    if (hasMatches)
                        break;
                }
            }

            bool isSearching = !m_searchQuery.empty();
            bool isActive = !isSearching && (static_cast<int>(i) == m_activePage);

            if (isActive)
            {
                m_pRenderTarget->FillRoundedRectangle(roundedItem, m_brushActiveBg.Get());
                m_pRenderTarget->DrawRoundedRectangle(roundedItem, m_brushBorderSubtle.Get(), 1.0f);
            }
            else if (int(i) == m_hoverPage || (isSearching && hasMatches))
            {
                m_brushHoverBg->SetOpacity(int(i) == m_hoverPage ? m_hoverProgress : 1.f);
                m_pRenderTarget->FillRoundedRectangle(roundedItem, m_brushHoverBg.Get());
                m_brushHoverBg->SetOpacity(1.f);
            }

            ID2D1SolidColorBrush* textBrush = m_brushTextMuted.Get();
            if (isActive)
                textBrush = m_brushTextMain.Get();
            else if (int(i) == m_hoverPage)
                textBrush = m_brushAccentHover.Get();
            else if (isSearching && !hasMatches)
                textBrush = m_brushTextDim.Get();
            else if (isSearching && hasMatches)
                textBrush = m_brushTextMain.Get();

            m_pRenderTarget->DrawText(m_pages[i].icon.c_str(),
                                      1,
                                      m_fmtIcon.Get(),
                                      D2D1::RectF(21, navY + 3, 43, navY + 27),
                                      isActive ? m_brushAccent.Get() : m_brushTextMuted.Get());
            D2D1_RECT_F textRect = D2D1::RectF(48, navY + 6, sidebarW - 12, navY + 26);
            const auto pageName = Tr(m_pages[i].name);
            m_pRenderTarget->DrawText(pageName.c_str(), (UINT32)pageName.length(), m_fmtNav.Get(), textRect, textBrush);

            HitRegion hitNav;
            hitNav.type = HitRegion::NavItem;
            hitNav.rect = itemRect;
            hitNav.pageIndex = static_cast<int>(i);
            m_hitRegions.push_back(hitNav);

            navY += 30.0f;
        }

        // 4. Status at the bottom of the sidebar (import and export are on
        // the Profiles page).
        if (!m_error.empty())
        {
            const float statusBottom = size.height - 16.f;
            const auto r = D2D1::RectF(16, statusBottom - 57.f, sidebarW - 16, statusBottom);
            const auto status = Tr(m_error);
            m_pRenderTarget->DrawText(status.c_str(),
                                      (UINT32)status.size(),
                                      m_fmtDesc.Get(),
                                      r,
                                      m_brushAccentHover.Get(),
                                      D2D1_DRAW_TEXT_OPTIONS_CLIP);
        }
    };

    // 5. Content Area
    const float contentX = sidebarW + 20.0f;
    const float contentW = size.width - contentX - 24.0f;

    m_pRenderTarget->PushAxisAlignedClip(D2D1::RectF(sidebarW, 0, size.width, size.height),
                                         D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);

    struct RenderCardItem
    {
        const D2DCard* pCard = nullptr;
        std::wstring pageName;
        std::vector<const D2DControl*> visibleControls;
    };

    std::vector<RenderCardItem> cardsToRender;

    bool isSearching = !ParameterOnly() && !m_searchQuery.empty();
    float currentY = ParameterOnly() ? 8.f : 16.0f;

    // Search stays at the right edge; page reset sits on the row below it.
    const float searchRight = contentX + contentW;
    auto measure = [&](const std::wstring& text) { return std::ceil(TextWidth(text, m_fmtNav.Get(), 400, 120)); };
    // The quality preset stays visible on every page; it shows Custom once a
    // setting it covers was changed by hand. In a narrow window the page title
    // keeps its room: the caption goes first, then the search narrows.
    const auto origin = Quality();
    auto presetName = Tr(origin.preset >= 0 ? QualityPresetNames[origin.preset]
                         : origin.measured  ? L"Measured"
                                            : L"Custom");
    if (m_measurement)
        presetName = Tr(L"Measuring…") + L" " + std::to_wstring(int(m_measurement->progress * 100)) + L"%";
    auto presetLabel = Tr(L"Quality") + L": " + presetName;
    // The profile the menu shows: at first the one of the playing video.
    const auto profileName = !_wcsicmp(m_selection.c_str(), ContentProfiles::DefaultName) ? Tr(L"Main") : m_selection;
    auto profileLabel = Tr(L"Profile") + L": " + profileName;
    const float saveWidth = m_standalone ? 114.f : 0.f, titleRoom = 200.f;
    float searchWidth = std::min(260.f, contentW);
    float presetWidth = measure(presetLabel) + 50, profileWidth = measure(profileLabel) + 50;
    if (contentW - searchWidth - saveWidth - presetWidth - profileWidth - 30 < titleRoom)
    {
        presetLabel = presetName;
        presetWidth = measure(presetLabel) + 50;
        profileLabel = profileName;
        profileWidth = measure(profileLabel) + 50;
    }
    searchWidth =
        std::min(searchWidth, std::max(180.f, contentW - saveWidth - presetWidth - profileWidth - 30 - titleRoom));
    // 20 px between the search box and each header button.
    float headerActionsLeft = searchRight - searchWidth - 10;
    // Left edge of Reset All / Reset Page; the first row of tabs ends before it.
    float resetLeft = searchRight;
    // Profiles have nothing to reset; Shortcuts reset only their keys.
    const std::wstring activeName =
        m_activePage >= 0 && m_activePage < int(m_pages.size()) ? m_pages[m_activePage].name : std::wstring();
    if (!ParameterOnly() && !isSearching && !activeName.empty() && activeName != L"Profiles")
    {
        // Buttons styled like the tabs and on their row, sized to the label.
        const auto button = [&](const std::wstring& label, float right, HitRegion::Type type)
        {
            const float labelWidth = std::ceil(TextWidth(label, m_fmtNav.Get(), 400, 80));
            const auto rect = D2D1::RectF(right - labelWidth - 32, currentY + (m_shaderOnly ? 42.f : 52.f), right, currentY + (m_shaderOnly ? 72.f : 82.f));
            const bool testActive=type==HitRegion::ShaderTest && m_testActive;
            m_pRenderTarget->FillRoundedRectangle(D2D1::RoundedRect(rect, 8, 8), testActive ? m_brushActiveBg.Get() : m_brushInputBg.Get());
            if(testActive) m_pRenderTarget->DrawRoundedRectangle(D2D1::RoundedRect(rect,8,8),m_brushAccent.Get(),1.5f);
            const auto paragraph = m_fmtNav->GetParagraphAlignment();
            m_fmtNav->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            m_fmtNav->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            m_pRenderTarget->DrawText(
                label.c_str(), UINT32(label.size()), m_fmtNav.Get(), rect, testActive ? m_brushAccent.Get() : m_brushTextMuted.Get());
            m_fmtNav->SetParagraphAlignment(paragraph);
            m_fmtNav->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
            HitRegion hit;
            hit.type = type;
            hit.rect = rect;
            m_hitRegions.push_back(hit);
            return rect.left;
        };
        // The shader page shows one shader at a time; reset only that one.
        const auto resetText = Tr(activeName == L"Shaders"     ? L"Reset Shader"
                                  : activeName == L"Shortcuts" ? L"Reset Shortcuts"
                                                               : L"Reset Page");
        if (m_shaderOnly)
        {
            if (HasComparison())
            {
                resetLeft = button(Tr(L"Test"), resetLeft, HitRegion::ShaderTest);
                m_pRenderTarget->DrawLine(D2D1::Point2F(resetLeft-7.f,currentY+47.f),
                    D2D1::Point2F(resetLeft-7.f,currentY+67.f),m_brushBorderCard.Get());
                resetLeft -= 15.f;
            }
            resetLeft = button(resetText, resetLeft, HitRegion::ResetBtn);
            resetLeft = button(Tr(L"All Off"), resetLeft-7.f, HitRegion::ShaderAllOff);
        }
        else
        {
            resetLeft = button(resetText, searchRight, HitRegion::ResetBtn);
            if (activeName != L"Shortcuts")
                resetLeft = button(Tr(L"Reset All"), resetLeft - 7.f, HitRegion::ResetAllBtn);
            if (activeName == L"Shaders")
            {
                resetLeft = button(Tr(L"All Off"), resetLeft - 7.f, HitRegion::ShaderAllOff);
                if(HasComparison()) resetLeft = button(Tr(L"Test"),resetLeft-7.f,HitRegion::ShaderTest);
            }
        }
    }
    if (!m_shaderOnly)
    {
    // The standalone settings window edits a draft; Save keeps it and shows
    // how many settings differ from what was last saved.
    if (m_standalone)
    {
        wchar_t label[64] = {};
        wcsncpy_s(label, Tr(L"Saved").c_str(), _TRUNCATE);
        if (m_unsaved)
            swprintf_s(label, Tr(L"Save (%d)").c_str(), m_unsaved);
        const auto save = D2D1::RectF(headerActionsLeft - 114, currentY, headerActionsLeft - 10, currentY + 32);
        m_pRenderTarget->FillRoundedRectangle(D2D1::RoundedRect(save, 5, 5),
                                              m_unsaved ? m_brushActiveBg.Get() : m_brushInputBg.Get());
        m_pRenderTarget->DrawRoundedRectangle(
            D2D1::RoundedRect(save, 5, 5), m_unsaved ? m_brushAccent.Get() : m_brushBorderCard.Get(), 1);
        m_fmtNav->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        m_pRenderTarget->DrawText(label,
                                  UINT32(wcslen(label)),
                                  m_fmtNav.Get(),
                                  D2D1::RectF(save.left, save.top + 8, save.right, save.bottom),
                                  m_unsaved ? m_brushTextMain.Get() : m_brushTextDim.Get());
        m_fmtNav->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        HitRegion saveHit;
        saveHit.type = HitRegion::ApplyBtn;
        saveHit.rect = save;
        m_hitRegions.push_back(saveHit);
        headerActionsLeft = save.left - 10;
    }
    {
        const auto& label = presetLabel;
        const auto box = D2D1::RectF(headerActionsLeft - presetWidth, currentY, headerActionsLeft - 10, currentY + 32);
        m_pRenderTarget->FillRoundedRectangle(D2D1::RoundedRect(box, 5, 5), m_brushInputBg.Get());
        m_pRenderTarget->DrawRoundedRectangle(D2D1::RoundedRect(box, 5, 5), m_brushBorderCard.Get(), 1);
        const auto paragraph = m_fmtNav->GetParagraphAlignment();
        m_fmtNav->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        m_pRenderTarget->DrawText(label.c_str(),
                                  UINT32(label.size()),
                                  m_fmtNav.Get(),
                                  D2D1::RectF(box.left + 12, box.top, box.right - 26, box.bottom),
                                  m_brushTextMain.Get(),
                                  D2D1_DRAW_TEXT_OPTIONS_CLIP);
        m_fmtNav->SetParagraphAlignment(paragraph);
        const float x = box.right - 16, y = box.top + 15;
        m_pRenderTarget->DrawLine(D2D1::Point2F(x - 4, y - 2), D2D1::Point2F(x, y + 2), m_brushTextMuted.Get(), 1.6f);
        m_pRenderTarget->DrawLine(D2D1::Point2F(x, y + 2), D2D1::Point2F(x + 4, y - 2), m_brushTextMuted.Get(), 1.6f);
        HitRegion presetHit;
        presetHit.type = HitRegion::QualityPresetBtn;
        presetHit.rect = box;
        m_hitRegions.push_back(presetHit);
        headerActionsLeft = box.left - 10;
    }
    {
        // Outlined in the accent colour while the menu edits a profile.
        const auto box = D2D1::RectF(headerActionsLeft - profileWidth, currentY, headerActionsLeft - 10, currentY + 32);
        m_pRenderTarget->FillRoundedRectangle(D2D1::RoundedRect(box, 5, 5), m_brushInputBg.Get());
        m_pRenderTarget->DrawRoundedRectangle(D2D1::RoundedRect(box, 5, 5),
                                              m_editing.empty() ? m_brushBorderCard.Get() : m_brushAccent.Get(),
                                              m_editing.empty() ? 1.f : 1.5f);
        const auto paragraph = m_fmtNav->GetParagraphAlignment();
        m_fmtNav->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        m_pRenderTarget->DrawText(profileLabel.c_str(),
                                  UINT32(profileLabel.size()),
                                  m_fmtNav.Get(),
                                  D2D1::RectF(box.left + 12, box.top, box.right - 26, box.bottom),
                                  m_brushTextMain.Get(),
                                  D2D1_DRAW_TEXT_OPTIONS_CLIP);
        m_fmtNav->SetParagraphAlignment(paragraph);
        const float x = box.right - 16, y = box.top + 15;
        m_pRenderTarget->DrawLine(D2D1::Point2F(x - 4, y - 2), D2D1::Point2F(x, y + 2), m_brushTextMuted.Get(), 1.6f);
        m_pRenderTarget->DrawLine(D2D1::Point2F(x, y + 2), D2D1::Point2F(x + 4, y - 2), m_brushTextMuted.Get(), 1.6f);
        HitRegion profileHit;
        profileHit.type = HitRegion::ProfileSelectBtn;
        profileHit.rect = box;
        m_hitRegions.push_back(profileHit);
        headerActionsLeft = box.left - 10;
    }
    DrawSearchBox(D2D1::RectF(searchRight - searchWidth, currentY, searchRight, currentY + 32));
    }

    if (ParameterOnly())
    {
        if (ShaderListed(m_parameterShader))
            for (auto& page : m_pages)
                for (auto& card : page.cards)
                    if (card.title == ShaderCatalog[m_parameterShader].label)
                    {
                        RenderCardItem item;
                        item.pCard = &card;
                        item.pageName = page.name;
                        for (auto& control : card.controls)
                        {
                            if (control.refreshChoices) control.choices = control.refreshChoices();
                            if (!control.hidden) item.visibleControls.push_back(&control);
                        }
                        cardsToRender.push_back(std::move(item));
                    }
    }
    else if (!isSearching)
    {
        if (m_activePage >= 0 && m_activePage < static_cast<int>(m_pages.size()))
        {
            const auto& page = m_pages[m_activePage];
            const auto tabs = CardTabs(page);

            // Page Header
            const float popupTitleWidth = m_shaderOnly ? std::ceil(TextWidth(Tr(page.title),m_fmtTitle.Get(),1000.f,100.f,true))+12.f : 0.f;
            D2D1_RECT_F titleRect = D2D1::RectF(contentX, currentY, m_shaderOnly ? contentX+popupTitleWidth : headerActionsLeft - 16, currentY + 28.0f);
            const auto pageTitle = Tr(page.title);
            m_pRenderTarget->DrawText(
                pageTitle.c_str(), (UINT32)pageTitle.length(), m_fmtTitle.Get(), titleRect, m_brushTextMain.Get());
            // A subtle line between the header controls and the tabs / reset row.
            const auto lineOpacity = m_brushBorderCard->GetOpacity();
            m_brushBorderCard->SetOpacity(.7f);
            m_pRenderTarget->DrawLine(D2D1::Point2F(contentX, currentY + 41.5f),
                                      D2D1::Point2F(contentX + contentW, currentY + 41.5f),
                                      m_brushBorderCard.Get(),
                                      1.f);
            m_brushBorderCard->SetOpacity(lineOpacity);

            currentY += m_shaderOnly ? 0.f : 52.f;
            if (page.name == L"Shaders")
            {
                const float available = resetLeft - contentX - 8.f;
                if (!m_shaderOnly && available < 125.f) currentY += 38.f;
                const float searchY = currentY + (m_shaderOnly ? 42.f : 0.f);
                const float searchX = contentX + (m_shaderOnly ? 0.f : popupTitleWidth);
                const float width = m_shaderOnly ? std::max(60.f, std::min(260.f, available - 38.f))
                    : std::min(260.f, std::max(60.f, (available < 125.f ? contentW : available) - 38.f));
                m_shaderSearchBox = D2D1::RectF(searchX, searchY, searchX + width, searchY + 30.f);
                DrawSearchBox(m_shaderSearchBox, true);
                const auto filter = D2D1::RectF(m_shaderSearchBox.right + 6, searchY, m_shaderSearchBox.right + 36, searchY + 30);
                const bool active = m_shaderSort || m_shaderStatus || m_shaderStages || m_shaderCategories || m_shaderHotkeyFilter || m_shaderFavoriteFilter;
                m_pRenderTarget->FillRoundedRectangle(D2D1::RoundedRect(filter, 6, 6), active ? m_brushActiveBg.Get() : m_brushInputBg.Get());
                auto brush = active ? m_brushAccent.Get() : m_brushTextMuted.Get();
                for (int line = 0; line < 3; ++line)
                    m_pRenderTarget->DrawLine(D2D1::Point2F(filter.left + 7 + line * 3, filter.top + 9 + line * 6), D2D1::Point2F(filter.right - 7 - line * 3, filter.top + 9 + line * 6), brush, 1.5f);
                HitRegion filterHit;
                filterHit.type = HitRegion::ShaderFilter;
                filterHit.rect = filter;
                m_hitRegions.push_back(filterHit);
                if (m_shaderOnly)
                {
                    const float right = contentX+contentW;
                    const float mid = currentY+15.f;
                    const auto add = [&](HitRegion::Type type,D2D1_RECT_F rect) { HitRegion hit; hit.type=type; hit.rect=rect; m_hitRegions.push_back(hit); };
                    const auto close = D2D1::RectF(right-26,currentY,right,currentY+30);
                    const auto pin = D2D1::RectF(right-56,currentY,right-30,currentY+30);
                    m_popupOpacityTrack = D2D1::RectF(right-184,mid-2,right-108,mid+2);
                    const float thumb = m_popupOpacityTrack.left+(m_popupOpacity-30)/70.f*(m_popupOpacityTrack.right-m_popupOpacityTrack.left);
                    m_pRenderTarget->FillRoundedRectangle(D2D1::RoundedRect(m_popupOpacityTrack,2,2),m_brushSliderTrack.Get());
                    m_pRenderTarget->DrawLine(D2D1::Point2F(m_popupOpacityTrack.left,mid),D2D1::Point2F(thumb,mid),m_brushSliderFill.Get(),4);
                    m_pRenderTarget->FillEllipse(D2D1::Ellipse(D2D1::Point2F(thumb,mid),5,5),m_brushSliderThumb.Get());
                    const auto percent = std::to_wstring(m_popupOpacity)+L"%";
                    m_pRenderTarget->DrawText(percent.c_str(),UINT32(percent.size()),m_fmtValue.Get(),D2D1::RectF(right-104,currentY+5,right-60,currentY+30),m_brushTextMain.Get());
                    auto pinBrush = m_popupPinned ? m_brushAccent.Get() : m_brushTextMuted.Get();
                    const float px=(pin.left+pin.right)/2;
                    m_pRenderTarget->DrawLine(D2D1::Point2F(px-5,mid-6),D2D1::Point2F(px+5,mid-6),pinBrush,2);
                    m_pRenderTarget->DrawLine(D2D1::Point2F(px,mid-6),D2D1::Point2F(px,mid+9),pinBrush,2);
                    m_pRenderTarget->DrawLine(D2D1::Point2F(px-5,mid+2),D2D1::Point2F(px+5,mid+2),pinBrush,2);
                    const float cx=(close.left+close.right)/2;
                    m_pRenderTarget->DrawLine(D2D1::Point2F(cx-5,mid-5),D2D1::Point2F(cx+5,mid+5),m_brushTextMain.Get(),1.5f);
                    m_pRenderTarget->DrawLine(D2D1::Point2F(cx+5,mid-5),D2D1::Point2F(cx-5,mid+5),m_brushTextMain.Get(),1.5f);
                    add(HitRegion::PopupOpacity,D2D1::RectF(right-190,currentY,right-106,currentY+30));
                    add(HitRegion::PopupPin,pin); add(HitRegion::PopupClose,close);
                    add(HitRegion::PopupDrag,titleRect);
                    if(contentX+popupTitleWidth<right-190) add(HitRegion::PopupDrag,D2D1::RectF(contentX+popupTitleWidth,currentY,right-190,currentY+30));
                    currentY += 42.f;
                }
            }
            if (page.name != L"Shaders" && tabs.size() > 1)
            {
                const float firstTabY = currentY;
                float tabX = contentX;
                for (size_t i = 0; i < tabs.size(); ++i)
                {
                    auto label = Tr(tabs[i]);
                    if (label.starts_with(L"Custom: "))
                        label.erase(0, 8);
                    const auto suffix = label.find(L" (Chroma / Alpha)");
                    if (suffix != std::wstring::npos)
                        label.erase(suffix);
                    // Profile tabs carry a close mark; it opens a dialog that asks first.
                    const bool closable = page.name == L"Profiles" && tabs[i] != ProfilePage::NewTab &&
                                          tabs[i] != ProfilePage::DefaultTab;
                    const float textWidth = TextWidth(label, m_fmtNav.Get(), 2000, float(label.size()) * 8.f, true);
                    const float closeWidth = closable ? 22.f : 0.f;
                    // The tab adding a profile is a small square with a drawn plus.
                    const bool adds = page.name == L"Profiles" && tabs[i] == ProfilePage::NewTab;
                    const float width =
                        adds ? 40.f : std::min(contentW, std::max(100.f, std::ceil(textWidth) + 32.f + closeWidth));
                    // Tabs share the reset row, keeping the reset buttons free; their
                    // width depends on the menu language.
                    const float tabRight = currentY == firstTabY ? resetLeft - 8.f : contentX + contentW;
                    if (tabX + width > tabRight && (tabX > contentX || currentY == firstTabY))
                    {
                        currentY += 38.f;
                        tabX = contentX;
                    }
                    const auto tab = D2D1::RectF(tabX, currentY, tabX + width, currentY + 30.f);
                    m_pRenderTarget->FillRoundedRectangle(D2D1::RoundedRect(tab, 8, 8), m_brushInputBg.Get());
                    const float selectedOpacity = int(i) == m_activeCard     ? m_contentProgress
                                                  : int(i) == m_previousCard ? 1.f - m_contentProgress
                                                                             : 0.f;
                    if (selectedOpacity > 0)
                    {
                        m_brushActiveBg->SetOpacity(selectedOpacity);
                        m_brushAccent->SetOpacity(selectedOpacity);
                        m_pRenderTarget->FillRoundedRectangle(D2D1::RoundedRect(tab, 8, 8), m_brushActiveBg.Get());
                        m_pRenderTarget->DrawRoundedRectangle(D2D1::RoundedRect(tab, 8, 8), m_brushAccent.Get(), 1);
                        m_brushActiveBg->SetOpacity(1);
                        m_brushAccent->SetOpacity(1);
                    }
                    // Centre the label in the tab, which is at least 100 pixels wide.
                    const auto wrap = m_fmtNav->GetWordWrapping();
                    const auto paragraph = m_fmtNav->GetParagraphAlignment();
                    m_fmtNav->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
                    m_fmtNav->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
                    m_fmtNav->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                    auto labelRect = tab;
                    labelRect.right -= closeWidth;
                    ID2D1Brush* textBrush = int(i) == m_activeCard ? m_brushAccentHover.Get() : m_brushTextMuted.Get();
                    if (adds)
                    {
                        const auto center = D2D1::Point2F((tab.left + tab.right) / 2, (tab.top + tab.bottom) / 2);
                        m_pRenderTarget->DrawLine(D2D1::Point2F(center.x - 6.f, center.y),
                                                  D2D1::Point2F(center.x + 6.f, center.y),
                                                  textBrush,
                                                  2.f);
                        m_pRenderTarget->DrawLine(D2D1::Point2F(center.x, center.y - 6.f),
                                                  D2D1::Point2F(center.x, center.y + 6.f),
                                                  textBrush,
                                                  2.f);
                    }
                    else
                        m_pRenderTarget->DrawText(label.c_str(),
                                                  UINT32(label.size()),
                                                  m_fmtNav.Get(),
                                                  labelRect,
                                                  textBrush,
                                                  D2D1_DRAW_TEXT_OPTIONS_CLIP);
                    if (closable)
                    {
                        const auto close =
                            D2D1::RectF(tab.right - 28.f, tab.top + 4.f, tab.right - 6.f, tab.bottom - 4.f);
                        // Drawn as two strokes: crisper and larger than a text glyph.
                        const auto center =
                            D2D1::Point2F((close.left + close.right) / 2, (close.top + close.bottom) / 2);
                        m_pRenderTarget->DrawLine(D2D1::Point2F(center.x - 4.5f, center.y - 4.5f),
                                                  D2D1::Point2F(center.x + 4.5f, center.y + 4.5f),
                                                  textBrush,
                                                  1.6f);
                        m_pRenderTarget->DrawLine(D2D1::Point2F(center.x - 4.5f, center.y + 4.5f),
                                                  D2D1::Point2F(center.x + 4.5f, center.y - 4.5f),
                                                  textBrush,
                                                  1.6f);
                        HitRegion closeHit;
                        closeHit.type = HitRegion::TabClose;
                        closeHit.pageIndex = int(i);
                        closeHit.rect = close;
                        m_hitRegions.push_back(closeHit);
                    }
                    m_fmtNav->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
                    m_fmtNav->SetParagraphAlignment(paragraph);
                    m_fmtNav->SetWordWrapping(wrap);
                    HitRegion hit;
                    hit.type = HitRegion::CardTab;
                    hit.pageIndex = int(i);
                    hit.rect = tab;
                    m_hitRegions.push_back(hit);
                    tabX += width + 7.f;
                }
                currentY += 42.f;
            }
            else
                currentY += m_shaderOnly ? 0.f : 42.f; // popup rows share the action strip

            // Parameter cards remain in the model for shortcuts and reset,
            // but the shader page itself now presents only the list.
            // The shader that was selected can have been deleted from its folder.
            if (page.name == L"Shaders" && !ShaderListed(m_selectedShader))
                if (const auto list = ShaderListOrder(); !list.empty())
                    m_selectedShader = list.front();
            for (const auto& card : page.cards)
            {
                if (page.name == L"Shaders")
                    continue;
                if (TabGroup(page, card) != tabs[size_t(m_activeCard)])
                    continue;
                if (HiddenCustomRole(page, card))
                    continue;
                RenderCardItem item;
                item.pCard = &card;
                item.pageName = page.name;
                for (const auto& c : card.controls)
                    if (!c.hidden)
                        item.visibleControls.push_back(&c);
                cardsToRender.push_back(item);
            }
        }
    }
    else
    {
        // Global Search Header
        D2D1_RECT_F titleRect = D2D1::RectF(contentX, currentY, headerActionsLeft - 16, currentY + 28.0f);
        const auto searchTitle = Tr(L"Search Results");
        m_pRenderTarget->DrawText(
            searchTitle.c_str(), UINT32(searchTitle.size()), m_fmtTitle.Get(), titleRect, m_brushTextMain.Get());

        wchar_t hint[512] = {};
        swprintf_s(hint, Tr(L"Matching settings for: \"%s\"").c_str(), m_searchQuery.c_str());
        std::wstring queryHint = hint;
        D2D1_RECT_F subRect = D2D1::RectF(contentX, currentY + 34.0f, contentX + contentW, currentY + 54.0f);
        m_pRenderTarget->DrawText(
            queryHint.c_str(), (UINT32)queryHint.length(), m_fmtSubtitle.Get(), subRect, m_brushTextMuted.Get());

        currentY += 62.0f;

        // Gather matches from ALL pages
        for (const auto& page : m_pages)
        {
            for (const auto& card : page.cards)
            {
                RenderCardItem item;
                item.pCard = &card;
                item.pageName = page.name;
                for (const auto& c : card.controls)
                {
                    if (SearchShows(c, card, page, m_searchQuery))
                    {
                        item.visibleControls.push_back(&c);
                    }
                }
                if (!item.visibleControls.empty())
                {
                    cardsToRender.push_back(item);
                }
            }
        }
    }

    if (isSearching && cardsToRender.empty())
    {
        D2D1_RECT_F emptyRect = D2D1::RectF(contentX, currentY + 40.0f, contentX + contentW, currentY + 70.0f);
        if (m_fmtNav)
            m_fmtNav->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        const auto noMatches = Tr(L"No settings matching this term found.");
        m_pRenderTarget->DrawText(
            noMatches.c_str(), UINT32(noMatches.size()), m_fmtNav.Get(), emptyRect, m_brushTextDim.Get());
        if (m_fmtNav)
            m_fmtNav->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    }

    // One shared set of responsive bounds for fixed headings and scrolling rows.
    const float rowLeft = contentX + 6.f, rowRight = contentX + contentW - 20.f;
    float stageRight = rowRight - 80.f;
    float stageLeft = stageRight - std::min(140.f, std::max(0.f,(rowRight-rowLeft-58.f)*.28f));
    // Keep Category at the visual midpoint of the Shader and Stage labels,
    // not the midpoint of a right-aligned allocation of remaining space.
    const float shaderAnchor = rowLeft + 12.f;
    const float stageCenter = (stageLeft + stageRight) * .5f;
    const float categoryCenter = (shaderAnchor + stageCenter) * .5f;
    const float halfCategory = std::max(0.f, std::min(
        (stageLeft - 8.f - categoryCenter),
        (categoryCenter - shaderAnchor) * .62f));
    // Measure every listed name so scrolling or filtering cannot shift columns.
    // Reserve the name first, retaining only a minimal ellipsis slot for Category
    // when the available width cannot accommodate both full texts.
    float nameWidth = 0.f;
    if (!ParameterOnly() && !isSearching && activeName == L"Shaders")
        for (int id : ShaderListOrder())
        {
            const auto name = ShaderDisplayName(id);
            nameWidth = std::max(nameWidth, TextWidth(name,m_fmtNav.Get(),4096.f,float(name.size())*8.f,true));
        }
    const float categoryLimit = stageLeft - 8.f;
    const float ellipsisWidth = std::max(16.f, TextWidth(L"…",m_fmtValue.Get(),200.f,16.f,true)+4.f);
    float categoryLeft = std::min(categoryLimit-ellipsisWidth,
        std::max(categoryCenter-halfCategory,shaderAnchor+std::ceil(nameWidth)+12.f));
    float categoryRight = std::min(categoryLimit,
        std::max(categoryLeft+ellipsisWidth,2.f*categoryCenter-categoryLeft));
    m_shaderHeader = {};
    if (!ParameterOnly() && !isSearching && activeName == L"Shaders")
    {
        const float span = rowRight - rowLeft;
        if (span > 0.f)
        {
            const float minimum[] = {60.f, 55.f, 50.f, 55.f, 80.f};
            const float factor = std::min(1.f,std::max(0.f,span-ShaderStarWidth)/300.f);
            const float hotkeyWidth = std::min(110.f,span*.16f);
            float d[] = {categoryLeft-4.f, stageLeft-4.f-hotkeyWidth, stageRight+4.f-hotkeyWidth, stageRight+4.f};
            float previous = rowLeft+ShaderStarWidth;
            for (int i=0;i<4;++i)
            {
                if (m_shaderFractions[i]>=0.f) d[i]=rowLeft+span*m_shaderFractions[i];
                float remaining=0.f;
                for(int j=i+1;j<5;++j) remaining+=minimum[j]*factor;
                d[i]=std::clamp(d[i],previous+minimum[i]*factor,std::max(previous+minimum[i]*factor,rowRight-remaining));
                previous=d[i];
            }
            categoryLeft=d[0]+4.f; categoryRight=d[1]-4.f;
            stageLeft=d[1]+4.f; stageRight=d[2]-4.f;
            std::copy(d,d+4,m_shaderDividers);
            const wchar_t* headings[]={L"Shader",L"Category",L"Stage",L"Hotkey"};
            for(int i=0;i<4;++i) m_shaderFitWidths[i]=TextWidth(Tr(headings[i]),m_fmtNav.Get(),4096.f,60.f,true)+24.f;
            for(int id:ShaderListOrder())
            {
                const std::wstring values[]={ShaderDisplayName(id),CategoryText(id),StageText(id),ShaderHotkeyText(id)};
                for(int i=0;i<4;++i) m_shaderFitWidths[i]=std::max(m_shaderFitWidths[i],TextWidth(values[i],i==0?m_fmtNav.Get():m_fmtValue.Get(),4096.f,0.f,true)+24.f);
            }
        }
        // The action row is followed immediately by fixed column headings.
        const float columnY = currentY + (m_shaderOnly ? 38.f : 0.f);
        const auto header = [&](const wchar_t* label, float left, float right, bool centered)
        {
            auto text = Tr(label);
            const std::wstring_view name(label);
            const int column = name == L"Shader" ? 0 : name == L"Category" ? 1 : name == L"Stage" ? 2 : name == L"Hotkey" ? 3 : 4;
            const int asc[] = {0, 2, 3, 8, 4}, desc[] = {1, 6, 7, 9, 5};
            if (name != L"☆" && name != L"★ ↑" && name != L"★ ↓" && m_shaderSort == asc[column]) text += L" ↑";
            else if (name != L"☆" && name != L"★ ↑" && name != L"★ ↓" && m_shaderSort == desc[column]) text += L" ↓";
            m_fmtNav->SetTextAlignment(centered ? DWRITE_TEXT_ALIGNMENT_CENTER : DWRITE_TEXT_ALIGNMENT_LEADING);
            m_pRenderTarget->DrawText(text.c_str(), UINT32(text.size()), m_fmtNav.Get(),
                D2D1::RectF(left,columnY+3.f,right,columnY+25.f),m_brushTextMuted.Get(),D2D1_DRAW_TEXT_OPTIONS_CLIP);
            m_fmtNav->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        };
        m_pRenderTarget->FillRectangle(D2D1::RectF(contentX,columnY,contentX+contentW,columnY+28.f),m_brushBgCard.Get());
        header(m_shaderSort==10?L"★ ↑":m_shaderSort==11?L"★ ↓":L"☆",rowLeft,rowLeft+ShaderStarWidth,true);
        header(L"Shader",rowLeft+ShaderStarWidth+12.f,std::max(rowLeft+12.f,categoryLeft-8.f),false);
        header(L"Category",categoryLeft,categoryRight,true);
        header(L"Stage",stageLeft,stageRight,true);
        header(L"Hotkey",m_shaderDividers[2]+4.f,m_shaderDividers[3]-4.f,true);
        header(L"Status",m_shaderDividers[3]+4.f,rowRight-3.f,true);
        m_shaderHeader = D2D1::RectF(rowLeft,columnY,rowRight,columnY+28.f);
        for (float x : m_shaderDividers)
            m_pRenderTarget->DrawLine(D2D1::Point2F(x,columnY+4.f),D2D1::Point2F(x,columnY+24.f),m_brushBorderCard.Get());
        m_pRenderTarget->DrawLine(D2D1::Point2F(rowLeft,columnY+27.f),D2D1::Point2F(rowRight,columnY+27.f),m_brushBorderCard.Get());
        currentY = columnY + 28.f;
    }
    const float viewportTop = currentY;
    const size_t fixedHitCount = m_hitRegions.size();
    m_pRenderTarget->PushAxisAlignedClip(D2D1::RectF(sidebarW, viewportTop, size.width, size.height),
                                         D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    m_pRenderTarget->PushLayer(D2D1::LayerParameters(D2D1::RectF(sidebarW, viewportTop, size.width, size.height),
                                                     nullptr,
                                                     D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,
                                                     D2D1::Matrix3x2F::Identity(),
                                                     .3f + .7f * m_contentProgress),
                               nullptr);
    currentY -= m_scrollY;
    m_shaderList = {};
    if (!ParameterOnly() && !isSearching && m_pages[m_activePage].name == L"Shaders")
    {
        // Fit complete rows to the remaining viewport, not a persisted row limit.
        m_scrollY = 0.f;
        currentY = viewportTop;
        m_visibleShaderRows = std::max(1, int(std::floor((size.height - currentY - 30.f) / 32.f)));
        const auto shaderList = FilteredShaders();
        const int shownRows = std::min(m_visibleShaderRows, int(shaderList.size()));
        const int layoutRows = std::max(1, shownRows);
        m_shaderList = D2D1::RectF(
            contentX, currentY, contentX + contentW, std::max(currentY + 18 + layoutRows * 32, size.height - 8.f));
        m_pRenderTarget->FillRoundedRectangle(D2D1::RoundedRect(m_shaderList, 8, 8), m_brushBgCard.Get());

        m_shaderOffset = std::clamp(m_shaderOffset, 0, std::max(0, int(shaderList.size()) - shownRows));
        for (int row = 0; row < shownRows; row++)
        {
            int pos = m_shaderOffset + row;
            if (pos >= int(shaderList.size()))
                break;
            int id = shaderList[size_t(pos)];
            auto r =
                D2D1::RectF(contentX + 6, currentY + 6 + row * 32, contentX + contentW - 20, currentY + 38 + row * 32);
            // Mark the selected shader subtly, so Reset Shader has a clear target.
            if (id == m_selectedShader)
                m_pRenderTarget->FillRoundedRectangle(D2D1::RoundedRect(r,5.f,5.f),m_brushActiveBg.Get());
            const bool on = m_pSettings->userShaders.shaders[id].enabled != 0;
            std::wstring text = ShaderDisplayName(id);
            auto label = r;
            const bool favorite = IsShaderFavorite(id);
            const wchar_t* star = favorite ? L"★" : L"☆";
            ComPtr<ID2D1SolidColorBrush> gold;
            if (favorite) m_pRenderTarget->CreateSolidColorBrush(D2D1::ColorF(0xD9A629), gold.GetAddressOf());
            const auto starRect = D2D1::RectF(r.left,r.top,r.left+ShaderStarWidth,r.bottom);
            m_fmtNav->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            m_pRenderTarget->DrawText(star,1,m_fmtNav.Get(),starRect,gold.Get() ? gold.Get() : m_brushTextMuted.Get(),D2D1_DRAW_TEXT_OPTIONS_CLIP);
            m_fmtNav->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
            HitRegion favoriteHit;
            favoriteHit.type = HitRegion::ShaderFavorite;
            favoriteHit.rect = starRect;
            favoriteHit.pageIndex = id;
            m_hitRegions.push_back(favoriteHit);
            label.left += 12 + ShaderStarWidth;
            label.top += 7;
            label.right = std::max(label.left, categoryLeft - 8.f);
            const auto oldWrap = m_fmtNav->GetWordWrapping();
            m_fmtNav->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            m_pRenderTarget->DrawText(text.c_str(),
                                      UINT32(text.size()),
                                      m_fmtNav.Get(),
                                      label,
                                      on ? m_brushTextMain.Get() : m_brushTextMuted.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
            m_fmtNav->SetWordWrapping(oldWrap);
            const auto category = CategoryText(id);
            ComPtr<IDWriteTextLayout> categoryLayout;
            if (categoryRight > categoryLeft && SUCCEEDED(m_pDWriteFactory->CreateTextLayout(
                category.c_str(), UINT32(category.size()), m_fmtValue.Get(), categoryRight-categoryLeft, r.bottom-r.top,
                categoryLayout.GetAddressOf())))
            {
                const DWRITE_TRIMMING trimming = {DWRITE_TRIMMING_GRANULARITY_CHARACTER,0,0};
                ComPtr<IDWriteInlineObject> ellipsis;
                categoryLayout->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
                if(SUCCEEDED(m_pDWriteFactory->CreateEllipsisTrimmingSign(m_fmtValue.Get(),ellipsis.GetAddressOf())))
                    categoryLayout->SetTrimming(&trimming,ellipsis.Get());
                m_pRenderTarget->DrawTextLayout(D2D1::Point2F(categoryLeft,r.top),categoryLayout.Get(),
                    m_brushTextMuted.Get(),D2D1_DRAW_TEXT_OPTIONS_CLIP);
            }
            // Small switch: enables the shader without selecting it.
            const auto track = D2D1::RectF(r.right - 46, r.top + 7, r.right - 14, r.top + 25);
            // Stage information is useful even for disabled shaders.
                if (const auto stage = StageText(id); !stage.empty())
                {
                    const auto translated = Tr(stage.c_str());
                    m_pRenderTarget->DrawText(translated.c_str(),
                                              UINT32(translated.size()),
                                              m_fmtValue.Get(),
                                              D2D1::RectF(stageLeft, r.top, stageRight, r.bottom),
                                              m_brushTextMuted.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
                }
            const auto hotkey = ShaderHotkeyText(id);
            if (!hotkey.empty())
                m_pRenderTarget->DrawText(hotkey.c_str(), UINT32(hotkey.size()), m_fmtValue.Get(),
                    D2D1::RectF(m_shaderDividers[2]+4.f,r.top,m_shaderDividers[3]-4.f,r.bottom),m_brushTextMuted.Get(),D2D1_DRAW_TEXT_OPTIONS_CLIP);
            m_pRenderTarget->FillRoundedRectangle(D2D1::RoundedRect(track, 9, 9),
                                                  on ? m_brushToggleOn.Get() : m_brushToggleOff.Get());
            m_pRenderTarget->FillEllipse(
                D2D1::Ellipse(D2D1::Point2F(on ? track.right - 9 : track.left + 9, track.top + 9), 6, 6),
                m_brushSliderThumb.Get());
            // External-window shortcut, independent of the enable switch.
            const float ix = track.left - 15.f, iy = track.top + 9.f;
            const auto line = [&](float x1,float y1,float x2,float y2)
            {
                m_pRenderTarget->DrawLine(D2D1::Point2F(ix+x1,iy+y1),
                    D2D1::Point2F(ix+x2,iy+y2),m_brushTextMain.Get(),1.5f);
            };
            line(2,1,2,4); line(2,4,-5,4); line(-5,4,-5,-3); line(-5,-3,-2,-3);
            line(-1,1,5,-5); line(1,-5,5,-5); line(5,-5,5,-1);
            HitRegion options;
            options.type = HitRegion::ShaderOptions;
            options.pageIndex = id;
            options.rect = D2D1::RectF(ix-10,iy-11,ix+10,iy+11);
            m_hitRegions.push_back(options);
            HitRegion toggle;
            toggle.type = HitRegion::ShaderToggle;
            // Hug the track so hover and press feedback draw a capsule.
            toggle.rect = D2D1::RectF(track.left - 3, track.top - 3, track.right + 3, track.bottom + 3);
            toggle.pageIndex = id;
            m_hitRegions.push_back(toggle);
            HitRegion h;
            h.type = HitRegion::ShaderItem;
            h.rect = r;
            h.pageIndex = id;
            m_hitRegions.push_back(h);
        }
        if (!shownRows)
        {
            const auto empty = Tr(L"No matching shaders");
            m_pRenderTarget->DrawText(empty.c_str(), UINT32(empty.size()), m_fmtNav.Get(),
                D2D1::RectF(contentX + 18, currentY + 6, contentX + contentW - 18, currentY + 38),
                m_brushTextMuted.Get());
        }
        DrawScrollbar(
            D2D1::RectF(contentX + contentW - 14, currentY + 6, contentX + contentW - 4, currentY + 6 + layoutRows * 32),
            float(m_shaderOffset), float(shaderList.size()), float(shownRows), -2);
        currentY = std::max(currentY + 30 + layoutRows * 32, size.height);
        m_shaderList.top = std::max(m_shaderList.top, viewportTop);
        m_shaderList.bottom = std::min(m_shaderList.bottom, size.height);
    }

    auto drawToggle = [&](D2DControl& ctrl, float x, float y)
    {
        const auto track = D2D1::RectF(x, y, x + 40.f, y + 22.f);
        const auto rounded = D2D1::RoundedRect(track, 11.f, 11.f);
        const float position = ToggleProgress(ctrl);
        const auto off = m_brushToggleOff->GetColor(), on = m_brushToggleOn->GetColor();
        const auto color = D2D1::ColorF(
            off.r + (on.r - off.r) * position, off.g + (on.g - off.g) * position, off.b + (on.b - off.b) * position);
        if (m_brushToggleTrack)
            m_brushToggleTrack->SetColor(color);
        else
            m_pRenderTarget->CreateSolidColorBrush(color, m_brushToggleTrack.GetAddressOf());
        m_pRenderTarget->FillRoundedRectangle(rounded,
                                              m_brushToggleTrack ? m_brushToggleTrack.Get() : m_brushToggleOff.Get());
        m_pRenderTarget->DrawRoundedRectangle(rounded, m_brushBorderCard.Get(), 1.f);
        m_pRenderTarget->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x + 11.f + 18.f * position, y + 11.f), 7.5f, 7.5f),
                                     m_brushSliderThumb.Get());
        if (ctrl.Enabled())
        {
            HitRegion hit;
            hit.type = HitRegion::Toggle;
            hit.rect = track;
            hit.pControl = &ctrl;
            m_hitRegions.push_back(hit);
        }
    };
    // A setting is changed when it differs from its built-in value, in Main and
    // in a profile alike; only then its reset button is shown, and its name gets a dot.
    const auto modifiedFor = [&](const D2DControl& ctrl)
    {
        if (ctrl.kind == ControlKind::SliderInt || ctrl.kind == ControlKind::SliderFloat)
            return std::abs(ctrl.Value() - ctrl.Default()) > std::max(1e-6f, ctrl.stepVal * .5f);
        if (ctrl.kind == ControlKind::Toggle || ctrl.kind == ControlKind::Choice)
            return ctrl.Value() != ctrl.Default();
        return false;
    };
    const auto textHeightFor = [&](const std::wstring& text, IDWriteTextFormat* format, float width)
    {
        if (text.empty())
            return 0.f;
        DWRITE_TEXT_METRICS metrics = {};
        const auto layout = Layout(text, format, std::max(1.f, width), 4096.f);
        return layout && SUCCEEDED(layout->GetMetrics(&metrics)) ? metrics.height : 0.f;
    };
    // A control's description.
    const auto describe = [&](const D2DControl& c)
    {
        auto text = c.detail ? c.detail() : c.desc;
        return text.empty() ? c.desc : text;
    };

    // A number's range as a chip after its name: on the name's last line when
    // it fits there, else on a line of its own below the name.
    struct RangeChip
    {
        std::wstring label, values;
        float labelWidth = 0, width = 0, x = 0, y = 0, extra = 0;
    };

    const auto rangeChip = [&](const D2DControl& c, float width)
    {
        RangeChip chip;
        if (c.kind != ControlKind::SliderInt && c.kind != ControlKind::SliderFloat)
            return chip;
        chip.label = Tr(L"Range");
        chip.values = NumberText(c, c.minVal, true) + L" – " + NumberText(c, c.maxVal, true);
        const auto measure = [&](const std::wstring& text)
        { return std::ceil(TextWidth(text, m_fmtRange.Get(), 1000, float(text.size()) * 7.f)); };
        chip.labelWidth = measure(chip.label);
        chip.width = 10.f + chip.labelWidth + 5.f + measure(chip.values) + 10.f;
        // Where the name ends.
        float endX = 0, lineTop = 0, lineHeight = 19.f;
        IDWriteTextLayout* layout =
            c.name.empty() ? nullptr : Layout(c.name, m_fmtLabel.Get(), std::max(1.f, width), 4096.f);
        if (layout)
        {
            DWRITE_HIT_TEST_METRICS end = {};
            FLOAT x = 0, y = 0;
            if (SUCCEEDED(layout->HitTestTextPosition(UINT32(c.name.size() - 1), TRUE, &x, &y, &end)))
            {
                endX = x + 8.f;
                lineTop = end.top;
                lineHeight = end.height;
            }
        }
        if (endX > 0 && endX + chip.width > width)
        {
            endX = 0;
            lineTop += lineHeight + 3.f;
            chip.extra = 21.f;
        }
        chip.x = endX;
        // The line box has room for descenders below; centre on the letters.
        chip.y = lineTop + (lineHeight - 18.f) / 2.f + 2.f;
        return chip;
    };
    float contentBottom = currentY + m_scrollY;
    // Measured rows depend on the controls' texts: measure again after an
    // edit, new pages or other settings (a profile, an import).
    if (m_cardLayoutGeneration != m_generation || memcmp(&m_cardLayoutSettings, m_pSettings, sizeof(PlaceboSettings)))
    {
        m_cardLayouts.clear();
        m_cardLayoutGeneration = m_generation;
        memcpy(&m_cardLayoutSettings, m_pSettings, sizeof(PlaceboSettings));
    }
    for (const auto& item : cardsToRender)
    {
        const auto& card = *item.pCard;
        const auto& visibleControls = item.visibleControls;

        std::wstring headerTitle = Tr(card.title);
        D2DControl* headerToggle = nullptr;
        for (const auto& control : card.controls)
            if (control.headerToggle)
                headerToggle = const_cast<D2DControl*>(&control);
        if (isSearching)
        {
            headerTitle += L"  (" + Tr(item.pageName) + L")";
        }

        // A card without a title (the shortcut tree) has no header.
        const bool noHeader = card.title.empty();
        // Row heights stay valid until the width, the texts or a setting change.
        auto& cached = m_cardLayouts[&card];
        const bool layoutCurrent =
            cached.width == contentW && cached.title == headerTitle && cached.controls == visibleControls;
        if (!layoutCurrent)
        {
            cached = {};
            cached.width = contentW;
            cached.title = headerTitle;
            cached.controls = visibleControls;
            cached.titleHeight =
                textHeightFor(headerTitle, m_fmtCardTitle.Get(), contentW - (headerToggle ? 88.f : 32.f));
            cached.headerHeight = noHeader ? 0.f : std::max(32.f, 12.f + cached.titleHeight);
        }
        auto& rowHeights = cached.rowHeights;
        auto& descriptionOffsets = cached.descriptionOffsets;
        const float titleHeight = cached.titleHeight;
        const float headerHeight = cached.headerHeight;
        float cardHeight = layoutCurrent ? cached.cardHeight : headerHeight;
        static const std::vector<const D2DControl*> measured;
        for (const auto* control : layoutCurrent ? measured : visibleControls)
        {
            if (control->headerToggle)
            {
                rowHeights.push_back(0);
                descriptionOffsets.push_back(0);
                continue;
            }
            if (control->treeLevel >= 0)
            {
                // Compact tree rows, main categories a little taller.
                const float height = control->treeLevel == 0 ? 36.f : 30.f;
                rowHeights.push_back(height);
                descriptionOffsets.push_back(0);
                cardHeight += height;
                continue;
            }
            const auto description = describe(*control);
            if (control->kind == ControlKind::Tabs)
            {
                // Tab row, then its description across the card.
                const float descriptionHeight = textHeightFor(description, m_fmtDesc.Get(), contentW - 32.f);
                const float height = 54.f + (descriptionHeight > 0 ? descriptionHeight + 8.f : 0.f);
                rowHeights.push_back(height);
                descriptionOffsets.push_back(52.f);
                cardHeight += height;
                continue;
            }
            const float indent = control->include ? 52.f : 0.f;
            const float labelHeight = textHeightFor(control->name, m_fmtLabel.Get(), contentW - 316.f - indent);
            const float descriptionTop =
                std::max(30.f, 9.f + labelHeight + 4.f) + rangeChip(*control, contentW - 316.f - indent).extra;
            const float descriptionHeight = textHeightFor(description, m_fmtDesc.Get(), contentW - 316.f - indent);
            const float height = std::max(SettingsLayout::RowHeight, descriptionTop + descriptionHeight + 8.f);
            descriptionOffsets.push_back(descriptionTop);
            rowHeights.push_back(height);
            cardHeight += height;
        }
        cached.cardHeight = cardHeight;
        // A card wholly outside the window only takes its room.
        if (currentY + cardHeight < 0 || currentY > size.height)
        {
            contentBottom = currentY + m_scrollY + cardHeight;
            currentY += cardHeight + 10.0f;
            continue;
        }
        D2D1_RECT_F cardRect = D2D1::RectF(contentX, currentY, contentX + contentW, currentY + cardHeight);
        D2D1_ROUNDED_RECT roundedCard = D2D1::RoundedRect(cardRect, 8.0f, 8.0f);

        // Card background; the border is drawn after the header so the header
        // fill cannot cover the top edge.
        m_pRenderTarget->FillRoundedRectangle(roundedCard, m_brushBgCard.Get());

        // Section headings contain only the title.
        if (!noHeader)
        {
            D2D1_RECT_F headerRect = D2D1::RectF(contentX, currentY, contentX + contentW, currentY + headerHeight);
            D2D1_ROUNDED_RECT roundedHeader = D2D1::RoundedRect(headerRect, 8.0f, 8.0f);
            m_pRenderTarget->FillRoundedRectangle(roundedHeader, m_brushBgCardHeader.Get());
            m_pRenderTarget->DrawLine(D2D1::Point2F(contentX, currentY + headerHeight),
                                      D2D1::Point2F(contentX + contentW, currentY + headerHeight),
                                      m_brushBorderCard.Get(),
                                      1.0f);
            m_pRenderTarget->DrawRoundedRectangle(roundedCard, m_brushBorderCard.Get(), 1.0f);

            m_pRenderTarget->FillRoundedRectangle(
                D2D1::RoundedRect(
                    D2D1::RectF(contentX + 5, currentY + 8, contentX + 8, currentY + headerHeight - 8), 2, 2),
                m_brushAccent.Get());
            D2D1_RECT_F cardTitleRect = D2D1::RectF(contentX + 16,
                                                    currentY + 6.f,
                                                    contentX + contentW - (headerToggle ? 72.f : 16.f),
                                                    currentY + 6.f + titleHeight);
            m_pRenderTarget->DrawText(headerTitle.c_str(),
                                      (UINT32)headerTitle.length(),
                                      m_fmtCardTitle.Get(),
                                      cardTitleRect,
                                      m_brushTextMain.Get());
            if (headerToggle)
                drawToggle(*headerToggle, contentX + contentW - 56.f, currentY + (headerHeight - 22.f) / 2.f);
        }
        else
            m_pRenderTarget->DrawRoundedRectangle(roundedCard, m_brushBorderCard.Get(), 1.0f);

        // Controls in Card
        float rowY = currentY + headerHeight;
        for (size_t ci = 0; ci < visibleControls.size(); ++ci)
        {
            auto& ctrl = const_cast<D2DControl&>(*visibleControls[ci]);
            if (ctrl.headerToggle)
                continue;
            const float rowHeight = rowHeights[ci];
            if (rowY + rowHeight < 0 || rowY > size.height)
            {
                rowY += rowHeight;
                continue;
            }
            const bool enabled = ctrl.Enabled();

            if (ci > 0)
            {
                m_pRenderTarget->DrawLine(D2D1::Point2F(contentX + 16, rowY),
                                          D2D1::Point2F(contentX + contentW - 16, rowY),
                                          m_brushBorderSubtle.Get(),
                                          1.0f);
            }

            // A key field: the keys, or a hint; an x before it removes the keys.
            const auto drawKeyField = [&](const D2D1_RECT_F& r)
            {
                const bool capturing = m_shortcutCapture == ctrl.shortcut;
                const D2D1_ROUNDED_RECT rounded = D2D1::RoundedRect(r, 6, 6);
                m_pRenderTarget->FillRoundedRectangle(rounded, m_brushInputBg.Get());
                m_pRenderTarget->DrawRoundedRectangle(
                    rounded, capturing ? m_brushAccent.Get() : m_brushBorderCard.Get(), capturing ? 1.5f : 1.0f);
                const auto keys = Shortcuts::Format(DWORD(ctrl.Value()), KeyText);
                // While waiting, the current keys stay visible: Delete removes
                // them, another combination replaces them.
                const auto shown = !keys.empty() ? keys : capturing ? Tr(L"Press the keys…") : Tr(L"None");
                auto text = r;
                text.left += 8;
                text.right -= 6;
                m_pRenderTarget->PushAxisAlignedClip(r, D2D1_ANTIALIAS_MODE_ALIASED);
                m_pRenderTarget->DrawText(shown.c_str(),
                                          (UINT32)shown.size(),
                                          m_fmtTextField.Get(),
                                          text,
                                          keys.empty() ? m_brushTextMuted.Get() : m_brushTextMain.Get(),
                                          D2D1_DRAW_TEXT_OPTIONS_CLIP,
                                          DWRITE_MEASURING_MODE_GDI_CLASSIC);
                m_pRenderTarget->PopAxisAlignedClip();
                HitRegion h;
                h.type = HitRegion::Shortcut;
                h.rect = r;
                h.pControl = &ctrl;
                if (enabled)
                    m_hitRegions.push_back(h);
                // An x in front of an assigned field removes its keys.
                if (!keys.empty() && enabled)
                {
                    const auto clear = D2D1::RectF(r.left - 34, r.top + 2, r.left - 10, r.bottom - 2);
                    const auto center = D2D1::Point2F((clear.left + clear.right) / 2, (clear.top + clear.bottom) / 2);
                    m_pRenderTarget->DrawLine(D2D1::Point2F(center.x - 4.5f, center.y - 4.5f),
                                              D2D1::Point2F(center.x + 4.5f, center.y + 4.5f),
                                              m_brushTextDim.Get(),
                                              1.6f);
                    m_pRenderTarget->DrawLine(D2D1::Point2F(center.x - 4.5f, center.y + 4.5f),
                                              D2D1::Point2F(center.x + 4.5f, center.y - 4.5f),
                                              m_brushTextDim.Get(),
                                              1.6f);
                    HitRegion x;
                    x.type = HitRegion::ShortcutClear;
                    x.rect = clear;
                    x.pControl = &ctrl;
                    m_hitRegions.push_back(x);
                }
            };

            if (ctrl.treeLevel >= 0)
            {
                const bool branch = ctrl.kind == ControlKind::Action;
                const float treeRight = contentX + contentW - 16.f;
                const bool top = ctrl.treeLevel == 0;
                const float x = contentX + 10.f + 20.f * float(ctrl.treeLevel);
                const float midY = rowY + rowHeight / 2.f;
                if (top)
                {
                    // Main categories stand out.
                    const auto band =
                        D2D1::RectF(contentX + 4, rowY + 3, contentX + contentW - 4, rowY + rowHeight - 3);
                    m_pRenderTarget->FillRoundedRectangle(D2D1::RoundedRect(band, 6, 6), m_brushBgCardHeader.Get());
                    m_pRenderTarget->FillRoundedRectangle(
                        D2D1::RoundedRect(
                            D2D1::RectF(band.left + 3, band.top + 7, band.left + 6, band.bottom - 7), 2, 2),
                        m_brushAccent.Get());
                }
                if (branch)
                {
                    // Chevron: right when closed, down when open.
                    const float cx = x + 8.f;
                    auto brush = top ? m_brushTextMain.Get() : m_brushTextDim.Get();
                    if (ctrl.treeOpen)
                    {
                        m_pRenderTarget->DrawLine(
                            D2D1::Point2F(cx - 4, midY - 2), D2D1::Point2F(cx, midY + 2), brush, 1.6f);
                        m_pRenderTarget->DrawLine(
                            D2D1::Point2F(cx, midY + 2), D2D1::Point2F(cx + 4, midY - 2), brush, 1.6f);
                    }
                    else
                    {
                        m_pRenderTarget->DrawLine(
                            D2D1::Point2F(cx - 2, midY - 4), D2D1::Point2F(cx + 2, midY), brush, 1.6f);
                        m_pRenderTarget->DrawLine(
                            D2D1::Point2F(cx + 2, midY), D2D1::Point2F(cx - 2, midY + 4), brush, 1.6f);
                    }
                }
                auto* format = top ? m_fmtNav.Get() : m_fmtLabel.Get();
                const float labelLeft = x + 22.f;
                const float labelRight = branch ? contentX + contentW - 16.f : treeRight - 220.f;
                const auto paragraph = format->GetParagraphAlignment();
                const auto wrapping = format->GetWordWrapping();
                format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
                const auto labelRect = D2D1::RectF(labelLeft, rowY, labelRight, rowY + rowHeight);
                m_pRenderTarget->DrawText(ctrl.name.c_str(),
                                          UINT32(ctrl.name.size()),
                                          format,
                                          labelRect,
                                          enabled ? m_brushTextMain.Get() : m_brushTextDim.Get(),
                                          D2D1_DRAW_TEXT_OPTIONS_CLIP);
                const auto labelWidth = [&]
                {
                    const float width = TextWidth(ctrl.name, format, 2000, float(ctrl.name.size()) * 7.f);
                    return std::ceil(width);
                };
                // How many keys a closed group holds, so they can be found again.
                if (branch && ctrl.treeCount > 0)
                {
                    const auto number = std::to_wstring(ctrl.treeCount);
                    const float left = std::min(labelLeft + labelWidth() + 8.f, labelRight - 24.f);
                    const auto pill =
                        D2D1::RectF(left, midY - 9.f, left + 12.f + 7.f * float(number.size()), midY + 9.f);
                    m_pRenderTarget->FillRoundedRectangle(D2D1::RoundedRect(pill, 9, 9), m_brushActiveBg.Get());
                    m_pRenderTarget->DrawText(
                        number.c_str(), UINT32(number.size()), m_fmtRange.Get(), pill, m_brushAccentHover.Get());
                }
                // What a key press does, beside the name.
                const auto hint = branch ? std::wstring() : ctrl.detail ? ctrl.detail() : ctrl.desc;
                if (!hint.empty())
                {
                    const float left = labelLeft + labelWidth() + 14.f;
                    if (left < labelRight - 40.f)
                    {
                        const auto hintParagraph = m_fmtDesc->GetParagraphAlignment();
                        const auto hintWrapping = m_fmtDesc->GetWordWrapping();
                        m_fmtDesc->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                        m_fmtDesc->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
                        m_pRenderTarget->DrawText(hint.c_str(),
                                                  UINT32(hint.size()),
                                                  m_fmtDesc.Get(),
                                                  D2D1::RectF(left, rowY, labelRight - 8.f, rowY + rowHeight),
                                                  m_brushTextDim.Get(),
                                                  D2D1_DRAW_TEXT_OPTIONS_CLIP);
                        m_fmtDesc->SetParagraphAlignment(hintParagraph);
                        m_fmtDesc->SetWordWrapping(hintWrapping);
                    }
                }
                format->SetParagraphAlignment(paragraph);
                format->SetWordWrapping(wrapping);
                if (branch)
                {
                    HitRegion h;
                    h.type = HitRegion::Action;
                    h.rect = D2D1::RectF(contentX + 4, rowY + 2, contentX + contentW - 4, rowY + rowHeight - 2);
                    h.pControl = &ctrl;
                    m_hitRegions.push_back(h);
                }
                else
                    drawKeyField(D2D1::RectF(treeRight - 180, rowY + 2, treeRight, rowY + rowHeight - 2));
                rowY += rowHeight;
                continue;
            }

            if (ctrl.kind == ControlKind::Tabs)
            {
                // Choices as tabs in one row, styled like the page tabs.
                float tabX = contentX + 16;
                for (const auto& choice : ctrl.choices)
                {
                    const auto label = choice.label;
                    const float textWidth = TextWidth(label, m_fmtNav.Get(), 2000, float(label.size()) * 8.f);
                    const auto tab = D2D1::RectF(tabX, rowY + 12.f, tabX + std::ceil(textWidth) + 32.f, rowY + 42.f);
                    const bool selected = int(ctrl.Value()) == choice.value;
                    m_pRenderTarget->FillRoundedRectangle(D2D1::RoundedRect(tab, 8, 8),
                                                          selected ? m_brushActiveBg.Get() : m_brushInputBg.Get());
                    if (selected)
                        m_pRenderTarget->DrawRoundedRectangle(D2D1::RoundedRect(tab, 8, 8), m_brushAccent.Get(), 1);
                    const auto paragraph = m_fmtNav->GetParagraphAlignment();
                    m_fmtNav->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
                    m_fmtNav->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                    m_pRenderTarget->DrawText(label.c_str(),
                                              UINT32(label.size()),
                                              m_fmtNav.Get(),
                                              tab,
                                              selected ? m_brushAccentHover.Get() : m_brushTextMuted.Get());
                    m_fmtNav->SetParagraphAlignment(paragraph);
                    m_fmtNav->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
                    HitRegion hit;
                    hit.type = HitRegion::ChoiceTab;
                    hit.rect = tab;
                    hit.pControl = &ctrl;
                    hit.pageIndex = choice.value;
                    m_hitRegions.push_back(hit);
                    tabX = tab.right + 7.f;
                }
                if (!ctrl.desc.empty())
                    m_pRenderTarget->DrawText(
                        ctrl.desc.c_str(),
                        UINT32(ctrl.desc.size()),
                        m_fmtDesc.Get(),
                        D2D1::RectF(
                            contentX + 16, rowY + descriptionOffsets[ci], contentX + contentW - 16, rowY + rowHeight),
                        m_brushTextDim.Get());
                rowY += rowHeight;
                continue;
            }

            // Left: Name & Description with clean gap; after the include switch if any.
            const float indent = ctrl.include ? 52.f : 0.f;
            D2D1_RECT_F labelRect = D2D1::RectF(
                contentX + 16 + indent, rowY + 9.0f, contentX + contentW - 300, rowY + descriptionOffsets[ci] - 4.f);
            if (isSearching && m_pDWriteFactory)
            {
                // Mark the matched part of the name.
                auto lowerName = ctrl.name, lowerQuery = m_searchQuery;
                CharLowerBuffW(lowerName.data(), DWORD(lowerName.size()));
                CharLowerBuffW(lowerQuery.data(), DWORD(lowerQuery.size()));
                const auto at = lowerName.find(lowerQuery);
                ComPtr<IDWriteTextLayout> layout;
                if (at != std::wstring::npos &&
                    SUCCEEDED(m_pDWriteFactory->CreateTextLayout(ctrl.name.c_str(),
                                                                 UINT32(ctrl.name.size()),
                                                                 m_fmtLabel.Get(),
                                                                 labelRect.right - labelRect.left,
                                                                 labelRect.bottom - labelRect.top,
                                                                 layout.GetAddressOf())))
                {
                    DWRITE_HIT_TEST_METRICS ranges[8];
                    UINT32 count = 0;
                    if (SUCCEEDED(layout->HitTestTextRange(
                            UINT32(at), UINT32(lowerQuery.size()), labelRect.left, labelRect.top, ranges, 8, &count)))
                    {
                        m_brushHoverBg->SetOpacity(2.2f);
                        for (UINT32 i = 0; i < count; ++i)
                            m_pRenderTarget->FillRoundedRectangle(
                                D2D1::RoundedRect(D2D1::RectF(ranges[i].left - 1,
                                                              ranges[i].top,
                                                              ranges[i].left + ranges[i].width + 1,
                                                              ranges[i].top + ranges[i].height),
                                                  3,
                                                  3),
                                m_brushHoverBg.Get());
                        m_brushHoverBg->SetOpacity(1.f);
                    }
                }
            }
            m_pRenderTarget->DrawText(
                ctrl.name.c_str(), (UINT32)ctrl.name.length(), m_fmtLabel.Get(), labelRect, m_brushTextMain.Get());
            if (modifiedFor(ctrl) && !ctrl.include)
                m_pRenderTarget->FillEllipse(D2D1::Ellipse(D2D1::Point2F(contentX + 8, rowY + 18.5f), 3, 3),
                                             m_brushAccent.Get());

            D2D1_RECT_F descRect = D2D1::RectF(contentX + 16 + indent,
                                               rowY + descriptionOffsets[ci],
                                               contentX + contentW - 300,
                                               rowY + rowHeight - 8.f);
            const auto description = describe(ctrl);
            m_pRenderTarget->DrawText(
                description.c_str(), (UINT32)description.length(), m_fmtDesc.Get(), descRect, m_brushTextDim.Get());
            if (const auto chip = rangeChip(ctrl, labelRect.right - labelRect.left); chip.width > 0)
            {
                const auto rect = D2D1::RectF(labelRect.left + chip.x,
                                              labelRect.top + chip.y,
                                              labelRect.left + chip.x + chip.width,
                                              labelRect.top + chip.y + 18.f);
                // Extra information: quieter than the name it follows.
                m_pRenderTarget->FillRoundedRectangle(D2D1::RoundedRect(rect, 9, 9), m_brushInputBg.Get());
                const auto alignment = m_fmtRange->GetTextAlignment();
                const auto paragraph = m_fmtRange->GetParagraphAlignment();
                m_fmtRange->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
                m_fmtRange->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                m_pRenderTarget->DrawText(chip.label.c_str(),
                                          UINT32(chip.label.size()),
                                          m_fmtRange.Get(),
                                          D2D1::RectF(rect.left + 10.f, rect.top, rect.right, rect.bottom),
                                          m_brushTextDim.Get());
                m_pRenderTarget->DrawText(
                    chip.values.c_str(),
                    UINT32(chip.values.size()),
                    m_fmtRange.Get(),
                    D2D1::RectF(rect.left + 15.f + chip.labelWidth, rect.top, rect.right, rect.bottom),
                    m_brushTextMuted.Get());
                m_fmtRange->SetParagraphAlignment(paragraph);
                m_fmtRange->SetTextAlignment(alignment);
            }

            // Right: Control area aligned to cardRight - 16
            const float rightEdge = contentX + contentW - 16.0f;

            // Reset arrow left of a slider's value.
            auto drawReset = [&](const D2D1_RECT_F& resetRect)
            {
                if (!ctrl.reset || !modifiedFor(ctrl))
                    return;
                // Draw the reference orientation explicitly: clockwise
                // arc with its arrowhead at the upper-right corner.
                const auto center = D2D1::Point2F(resetRect.left + 17, resetRect.top + 17);
                const auto end = D2D1::Point2F(center.x + 4.14f, center.y - 4.14f);
                ComPtr<ID2D1PathGeometry> arc;
                ComPtr<ID2D1GeometrySink> sink;
                if (SUCCEEDED(m_pD2DFactory->CreatePathGeometry(&arc)) && SUCCEEDED(arc->Open(&sink)))
                {
                    sink->BeginFigure(D2D1::Point2F(center.x + 5.85f, center.y), D2D1_FIGURE_BEGIN_HOLLOW);
                    sink->AddArc(D2D1::ArcSegment(
                        end, D2D1::SizeF(5.85f, 5.85f), 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_LARGE));
                    sink->EndFigure(D2D1_FIGURE_END_OPEN);
                    if (SUCCEEDED(sink->Close()))
                        m_pRenderTarget->DrawGeometry(arc.Get(), m_brushTextMain.Get(), 1.7f);
                    m_pRenderTarget->DrawLine(D2D1::Point2F(end.x - 4.55f, end.y + .65f),
                                              D2D1::Point2F(end.x + .65f, end.y + .65f),
                                              m_brushTextMain.Get(),
                                              1.7f);
                    m_pRenderTarget->DrawLine(D2D1::Point2F(end.x + .65f, end.y + .65f),
                                              D2D1::Point2F(end.x + .65f, end.y - 4.55f),
                                              m_brushTextMain.Get(),
                                              1.7f);
                }
                HitRegion reset;
                reset.type = HitRegion::ResetValue;
                reset.rect = resetRect;
                reset.pControl = &ctrl;
                if (enabled)
                    m_hitRegions.push_back(reset);
            };

            if (ctrl.kind == ControlKind::Toggle)
            {
                drawToggle(ctrl, rightEdge - 40.f, rowY + 16.f);
            }
            else if (ctrl.kind == ControlKind::SliderInt || ctrl.kind == ControlKind::SliderFloat)
            {
                const float numBoxW = 104.f, buttonW = 28.f, gap = 4.f;
                const float plusX = rightEdge - buttonW;
                const float numBoxX = plusX - gap - numBoxW;
                const float minusX = numBoxX - gap - buttonW;
                const auto numRect = D2D1::RectF(numBoxX, rowY + 13.f, numBoxX + numBoxW, rowY + 41.f);
                m_pRenderTarget->FillRoundedRectangle(D2D1::RoundedRect(numRect, 4, 4), m_brushInputBg.Get());
                m_pRenderTarget->DrawRoundedRectangle(D2D1::RoundedRect(numRect, 4, 4), m_brushBorderCard.Get(), 1.f);
                const auto value = NumberText(ctrl, ctrl.Value());
                m_pRenderTarget->DrawText(value.c_str(),
                                          UINT32(value.size()),
                                          m_fmtValue.Get(),
                                          D2D1::RectF(numRect.left + 4, numRect.top, numRect.right - 4, numRect.bottom),
                                          m_brushTextMain.Get());
                HitRegion number;
                number.type = HitRegion::Number;
                number.rect = numRect;
                number.pControl = &ctrl;
                if (enabled)
                    m_hitRegions.push_back(number);
                const auto drawStep = [&](float left, bool increase)
                {
                    const auto rect = D2D1::RectF(left, rowY + 13.f, left + buttonW, rowY + 41.f);
                    const bool available =
                        enabled && (increase ? ctrl.Value() < ctrl.maxVal : ctrl.Value() > ctrl.minVal);
                    m_pRenderTarget->FillRoundedRectangle(D2D1::RoundedRect(rect, 4, 4), m_brushInputBg.Get());
                    m_pRenderTarget->DrawRoundedRectangle(D2D1::RoundedRect(rect, 4, 4), m_brushBorderCard.Get(), 1.f);
                    const float cx = left + buttonW / 2.f, cy = rowY + 27.f;
                    auto brush = available ? m_brushTextMain.Get() : m_brushTextDim.Get();
                    m_pRenderTarget->DrawLine(D2D1::Point2F(cx - 4, cy), D2D1::Point2F(cx + 4, cy), brush, 1.5f);
                    if (increase)
                        m_pRenderTarget->DrawLine(D2D1::Point2F(cx, cy - 4), D2D1::Point2F(cx, cy + 4), brush, 1.5f);
                    if (available)
                    {
                        HitRegion hit;
                        hit.type = increase ? HitRegion::Increment : HitRegion::Decrement;
                        hit.rect = rect;
                        hit.pControl = &ctrl;
                        m_hitRegions.push_back(hit);
                    }
                };
                drawStep(minusX, false);
                drawStep(plusX, true);
                drawReset(D2D1::RectF(minusX - 40.f, rowY + 10.f, minusX - 6.f, rowY + 44.f));
            }
            else if (ctrl.kind == ControlKind::Choice)
            {
                const float boxW = 220.0f;
                const float boxH = 28.0f;
                float boxX = rightEdge - boxW;
                float boxY = rowY + 13.0f;

                D2D1_RECT_F dropRect = D2D1::RectF(boxX, boxY, boxX + boxW, boxY + boxH);
                D2D1_ROUNDED_RECT roundedDrop = D2D1::RoundedRect(dropRect, 6.0f, 6.0f);
                m_pRenderTarget->FillRoundedRectangle(roundedDrop, m_brushInputBg.Get());
                m_pRenderTarget->DrawRoundedRectangle(roundedDrop, m_brushBorderCard.Get(), 1.0f);

                // Find selected label
                int curChoice = int(ctrl.Value());
                std::wstring curText = L"Select...";
                for (const auto& item : ctrl.choices)
                {
                    if (item.value == curChoice)
                    {
                        curText = item.label;
                        break;
                    }
                }

                D2D1_RECT_F textRect = D2D1::RectF(boxX + 10, boxY, boxX + boxW - 28, boxY + boxH);
                m_pRenderTarget->DrawText(curText.c_str(),
                                          (UINT32)curText.length(),
                                          m_fmtChoice.Get(),
                                          textRect,
                                          m_brushTextMain.Get(),
                                          D2D1_DRAW_TEXT_OPTIONS_CLIP);

                // Draw at a fixed logical size so the arrow stays clear at every DPI.
                const auto arrowCenter = D2D1::Point2F(boxX + boxW - 16, boxY + boxH / 2);
                m_pRenderTarget->DrawLine(D2D1::Point2F(arrowCenter.x - 5, arrowCenter.y - 2.5f),
                                          D2D1::Point2F(arrowCenter.x, arrowCenter.y + 2.5f),
                                          m_brushTextDim.Get(),
                                          1.8f);
                m_pRenderTarget->DrawLine(D2D1::Point2F(arrowCenter.x, arrowCenter.y + 2.5f),
                                          D2D1::Point2F(arrowCenter.x + 5, arrowCenter.y - 2.5f),
                                          m_brushTextDim.Get(),
                                          1.8f);

                HitRegion hr;
                hr.type = HitRegion::DropdownHeader;
                hr.rect = dropRect;
                hr.pControl = &ctrl;
                if (enabled)
                    m_hitRegions.push_back(hr);
            }

            else if (ctrl.kind == ControlKind::Text)
            {
                D2D1_RECT_F r = D2D1::RectF(rightEdge - 220, rowY + 13, rightEdge, rowY + 41);
                const D2D1_ROUNDED_RECT rounded = D2D1::RoundedRect(r, 4, 4);
                m_pRenderTarget->FillRoundedRectangle(rounded, m_brushInputBg.Get());
                m_pRenderTarget->DrawRoundedRectangle(rounded, m_brushBorderCard.Get(), 1.0f);
                const auto value = ctrl.getText ? ctrl.getText() : std::wstring();
                const auto& shown = value.empty() ? ctrl.placeholder : value;
                auto text = r;
                text.left += 8;
                text.right -= 6;
                m_pRenderTarget->PushAxisAlignedClip(r, D2D1_ANTIALIAS_MODE_ALIASED);
                m_pRenderTarget->DrawText(shown.c_str(),
                                          (UINT32)shown.size(),
                                          m_fmtTextField.Get(),
                                          text,
                                          value.empty() ? m_brushTextMuted.Get() : m_brushTextMain.Get(),
                                          D2D1_DRAW_TEXT_OPTIONS_CLIP,
                                          DWRITE_MEASURING_MODE_GDI_CLASSIC);
                m_pRenderTarget->PopAxisAlignedClip();
                HitRegion h;
                h.type = HitRegion::Number;
                h.rect = r;
                h.pControl = &ctrl;
                if (enabled)
                    m_hitRegions.push_back(h);
            }
            else if (ctrl.kind == ControlKind::Action)
            {
                D2D1_RECT_F r = D2D1::RectF(rightEdge - 220, rowY + 13, rightEdge, rowY + 41);
                m_pRenderTarget->FillRoundedRectangle(D2D1::RoundedRect(r, 6, 6), m_brushInputBg.Get());
                // Same font as the choice boxes beside them.
                auto text = r;
                text.left += 10;
                m_pRenderTarget->DrawText(ctrl.actionLabel.c_str(),
                                          (UINT32)ctrl.actionLabel.size(),
                                          m_fmtChoice.Get(),
                                          text,
                                          m_brushTextMain.Get());
                HitRegion h;
                h.type = HitRegion::Action;
                h.rect = r;
                h.pControl = &ctrl;
                if (enabled)
                    m_hitRegions.push_back(h);
            }
            if (!enabled)
            {
                // A row with its own include switch keeps its text readable and
                // greys only the control.
                const float left = ctrl.include ? contentX + contentW - 300 : contentX + 8;
                auto old = m_brushBgCard->GetOpacity();
                m_brushBgCard->SetOpacity(.65f);
                m_pRenderTarget->FillRectangle(D2D1::RectF(left, rowY, rightEdge, rowY + rowHeight),
                                               m_brushBgCard.Get());
                m_brushBgCard->SetOpacity(old);
            }
            if (ctrl.include)
                drawToggle(*ctrl.include, contentX + 16, rowY + 16.f);
            rowY += rowHeight;
        }

        contentBottom = currentY + m_scrollY + cardHeight;
        currentY += cardHeight + 10.0f;
    }

    m_pRenderTarget->PopLayer();
    // Clip hit areas as well as drawing so scrolled controls cannot cover the fixed tabs.
    for (size_t i = fixedHitCount; i < m_hitRegions.size(); ++i)
    {
        auto& rect = m_hitRegions[i].rect;
        rect.top = std::max(rect.top, viewportTop);
        rect.bottom = std::min(rect.bottom, size.height);
        if (rect.bottom < rect.top)
            rect = {};
    }
    m_pRenderTarget->PopAxisAlignedClip();
    // Spacing after the final card must not make an otherwise complete page scroll.
    const float overflow = contentBottom - size.height;
    m_maxScrollY = overflow > .5f ? std::ceil(overflow + 8.f) : 0.f;
    const float clampedScroll = std::clamp(m_scrollY, 0.f, m_maxScrollY);
    if (clampedScroll != m_scrollY)
    {
        m_scrollY = clampedScroll;
        InvalidateRect(m_hwnd, nullptr, FALSE);
    }

    m_pRenderTarget->PopAxisAlignedClip();
    DrawScrollbar(D2D1::RectF(size.width - 16, 8, size.width - 5, size.height - 8),
                  m_scrollY,
                  m_maxScrollY + size.height,
                  size.height,
                  -1);

    if (m_keyboardIndex >= 0 && m_keyboardIndex < int(m_hitRegions.size()) &&
        m_hitRegions[m_keyboardIndex].type != HitRegion::PopupDrag)
        m_pRenderTarget->DrawRoundedRectangle(
            D2D1::RoundedRect(D2D1::RectF(m_hitRegions[m_keyboardIndex].rect.left - 3,
                                          m_hitRegions[m_keyboardIndex].rect.top - 3,
                                          m_hitRegions[m_keyboardIndex].rect.right + 3,
                                          m_hitRegions[m_keyboardIndex].rect.bottom + 3),
                              6,
                              6),
            m_brushAccentHover.Get(),
            2.f);
    if (!m_shaderOnly)
    {
    // Compact icon rail; its width never changes when navigation opens.
    m_pRenderTarget->FillRectangle(D2D1::RectF(0, 0, 60, size.height), m_brushBgSidebar.Get());
    for (int line = 0; line < 3; ++line)
        m_pRenderTarget->DrawLine(
            D2D1::Point2F(20, 20.f + line * 6), D2D1::Point2F(40, 20.f + line * 6), m_brushTextMain.Get(), 2);
    for (size_t i = 0; i < m_pages.size(); ++i)
    {
        const float top = 62.f + float(i) * 36.f;
        auto rect = D2D1::RectF(9, top, 51, top + 32);
        if (int(i) == m_activePage)
            m_pRenderTarget->FillRoundedRectangle(D2D1::RoundedRect(rect, 7, 7), m_brushActiveBg.Get());
        else if (int(i) == m_hoverPage)
        {
            m_brushHoverBg->SetOpacity(m_hoverProgress);
            m_pRenderTarget->FillRoundedRectangle(D2D1::RoundedRect(rect, 7, 7), m_brushHoverBg.Get());
            m_brushHoverBg->SetOpacity(1.f);
        }
        if (int(i) == m_activePage)
            m_pRenderTarget->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(2, top + 7, 5, top + 29), 2, 2),
                                                  m_brushAccent.Get());
        m_fmtIcon->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        m_pRenderTarget->DrawText(m_pages[i].icon.c_str(), 1, m_fmtIcon.Get(), rect, m_brushTextMain.Get());
        m_fmtIcon->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    }
    if (m_navigationProgress > 0.f)
    {
        m_pRenderTarget->SetTransform(
            D2D1::Matrix3x2F::Translation(-(1.f - m_navigationProgress) * SettingsLayout::SidebarWidth, 0));
        drawNavigation();
        m_pRenderTarget->SetTransform(D2D1::Matrix3x2F::Identity());
    }
    }
    DrawInteractionFeedback();
    DrawDeleteDialog(size);
    DrawToast(size);
    HRESULT hr = m_pRenderTarget->EndDraw();
    if (hr == D2DERR_RECREATE_TARGET)
    {
        DiscardDeviceResources();
        InvalidateRect(m_hwnd, nullptr, FALSE);
    }
}

void Direct2DHostWindow::Changed()
{
    ++m_generation;
    if (!m_shaderOnly && HandleProfileRequests())
        return;
    if (FAILED(ValidateSettings(*m_pSettings)))
    {
        m_error = m_pSettings->iccEnabled && !m_pSettings->iccPath[0] ? L"Select an ICC profile file first."
                  : m_pSettings->lutEnabled && !m_pSettings->lutPath[0]
                      ? L"Select a 3D LUT file first."
                  : m_pSettings->hdrLutEnabled && !m_pSettings->hdrLutPath[0]
                      ? L"Select an HDR 3D LUT file first."
                      : L"Value or combination is outside the supported range.";
        *m_pSettings = m_accepted;
        // The sidebar holding m_error is usually closed: say it where it is seen,
        // otherwise a rejected choice looks like a click that did nothing.
        ShowToast(Tr(m_error));
        InvalidateRect(m_hwnd, nullptr, FALSE);
        return;
    }
    const bool reordered =
        memcmp(m_accepted.userShaders.order, m_pSettings->userShaders.order, sizeof(m_pSettings->userShaders.order)) !=
        0;
    m_accepted = *m_pSettings;
    if (m_editing.empty())
        m_base = *m_pSettings;
    m_error.clear();
    CountUnsaved();
    if (reordered)
    {
        EndEdit();
        m_pDraggingSlider = nullptr;
        m_keyboardIndex = -1;
        InitPages();
    }
    if (!m_standalone)
        SendMessageW(GetParent(m_hwnd), WM_APP + 302, 0, 0);
    if (!m_pending)
    {
        m_pending = true;
        PostMessageW(m_hwnd, WM_APP + 301, 0, 0);
    }
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

void Direct2DHostWindow::DrawSearchBox(D2D1_RECT_F box, bool shader)
{
    if (!shader) m_searchBox = box;
    const auto& query = shader ? m_shaderQuery : m_searchQuery;
    const bool focused = shader ? m_editingShaderSearch : m_searchFocused;
    const auto rounded = D2D1::RoundedRect(box, 6, 6);
    m_pRenderTarget->FillRoundedRectangle(rounded, m_brushInputBg.Get());
    m_pRenderTarget->DrawRoundedRectangle(
        rounded, focused ? m_brushAccent.Get() : m_brushBorderCard.Get(), focused ? 1.5f : 1.f);
    // Magnifier
    const float middle = (box.top + box.bottom) / 2;
    m_pRenderTarget->DrawEllipse(
        D2D1::Ellipse(D2D1::Point2F(box.left + 16, middle - 1), 5, 5), m_brushTextMuted.Get(), 1.5f);
    m_pRenderTarget->DrawLine(D2D1::Point2F(box.left + 19.5f, middle + 2.5f),
                              D2D1::Point2F(box.left + 23, middle + 6),
                              m_brushTextMuted.Get(),
                              1.5f);
    const auto text = SearchEditRect(box);
    const bool typing = m_edit && !m_editControl && !m_renamingDisplay && m_editingShaderSearch == shader;
    if (typing)
    {
        // Keep the native field inside the box when the layout changes.
        const float scale = Scale();
        SetWindowPos(m_edit,
                     nullptr,
                     int(text.left * scale),
                     int(text.top * scale),
                     int((text.right - text.left) * scale),
                     int((text.bottom - text.top) * scale),
                     SWP_NOZORDER | SWP_NOACTIVATE);
    }
    if (!typing)
    {
        const bool empty = query.empty();
        const auto hint = Tr(shader ? L"Search shaders" : L"Search settings");
        const auto& shown = empty ? hint : query;
        const auto wrap = m_fmtNav->GetWordWrapping();
        m_fmtNav->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        // Draw on the whole pixel where the native field puts its text.
        const float scale = Scale();
        const float left = std::floor(text.left * scale) / scale;
        const float top = std::floor(text.top * scale) / scale;
        m_pRenderTarget->DrawText(shown.c_str(),
                                  UINT32(shown.size()),
                                  m_fmtNav.Get(),
                                  D2D1::RectF(left, top, text.right, text.bottom),
                                  empty ? m_brushTextDim.Get() : m_brushTextMain.Get(),
                                  D2D1_DRAW_TEXT_OPTIONS_CLIP,
                                  DWRITE_MEASURING_MODE_GDI_CLASSIC);
        m_fmtNav->SetWordWrapping(wrap);
    }
    if (!query.empty())
    {
        const auto clear = D2D1::RectF(box.right - 28, box.top, box.right - 4, box.bottom);
        m_fmtNav->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        m_pRenderTarget->DrawText(L"\u2715",
                                  1,
                                  m_fmtNav.Get(),
                                  D2D1::RectF(clear.left, clear.top + 8, clear.right, clear.bottom),
                                  m_brushTextMuted.Get());
        m_fmtNav->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        HitRegion hit;
        hit.type = shader ? HitRegion::ShaderSearchClear : HitRegion::SearchClearBtn;
        hit.rect = clear;
        m_hitRegions.push_back(hit);
    }
    HitRegion hit;
    hit.type = shader ? HitRegion::ShaderSearch : HitRegion::SearchBox;
    hit.rect = box;
    m_hitRegions.push_back(hit);
}

// Counts the settings that differ from the last loaded or saved values. The
// controls read the live settings, so they are evaluated once against each.
void Direct2DHostWindow::CountUnsaved()
{
    const auto collect = [&]()
    {
        std::vector<std::wstring> values;
        for (const auto& page : m_pages)
            for (const auto& card : page.cards)
            {
                if (card.title == CustomRoleCard || card.title == L"Menu Appearance")
                    continue; // menu-local, applies immediately
                for (const auto& c : card.controls)
                {
                    if (c.kind == ControlKind::Action || c.kind == ControlKind::Shortcut)
                        continue; // shortcuts apply at once, outside OK/Cancel
                    if (c.kind == ControlKind::Text)
                        values.push_back(c.getText ? c.getText() : std::wstring());
                    else
                        values.push_back(std::to_wstring(c.Value()));
                }
            }
        return values;
    };
    // A profile is saved at once; Save keeps the normal settings.
    if (!m_editing.empty())
    {
        m_unsaved = 0;
        return;
    }
    const auto now = collect();
    const auto current = *m_pSettings;
    *m_pSettings = m_saved;
    const auto before = collect();
    *m_pSettings = current;
    m_unsaved = 0;
    for (size_t i = 0; i < now.size() && i < before.size(); ++i)
        m_unsaved += now[i] != before[i];
}

void Direct2DHostWindow::DrawScrollbar(D2D1_RECT_F track, float offset, float extent, float viewport, int target)
{
    if (extent <= viewport || viewport <= 0)
        return;
    const float length = track.bottom - track.top;
    const float thumb = std::min(length, std::max(28.f, length * viewport / extent));
    const float top = track.top + (length - thumb) * std::clamp(offset / (extent - viewport), 0.f, 1.f);
    auto r = D2D1::RectF(track.left, top, track.right, top + thumb);
    // Thumb without a track, wider while dragged (Windows 11 style).
    const float width = m_scrollDrag == target ? 8.f : 6.f;
    const auto visible = D2D1::RectF(track.right - 2 - width, top + 2, track.right - 2, top + thumb - 2);
    const auto old = m_brushTextDim->GetOpacity();
    m_brushTextDim->SetOpacity(m_scrollDrag == target ? .8f : .5f);
    m_pRenderTarget->FillRoundedRectangle(D2D1::RoundedRect(visible, width / 2, width / 2), m_brushTextDim.Get());
    m_brushTextDim->SetOpacity(old);
    HitRegion hit;
    hit.type = HitRegion::Scrollbar;
    hit.rect = track;
    hit.trackRect = r;
    hit.pageIndex = target;
    m_hitRegions.push_back(hit);
}

void Direct2DHostWindow::Preview()
{
    m_pending = false;
    // A profile keeps what differs from Main; the renderer gets the normal
    // settings and reads the profile from disk.
    if (!m_editing.empty())
    {
        const auto profiles = ContentProfiles::Load();
        if (const auto* found = ContentProfiles::Find(profiles, m_editing))
        {
            auto profile = *found;
            profile.overrides = ContentProfiles::Differences(m_base, *m_pSettings);
            if (profile.overrides != found->overrides && !ContentProfiles::Save(profile))
                m_error = L"Could not save the profile.";
        }
    }
    if (m_preview)
    {
        auto hr = m_preview(m_base);
        if (FAILED(hr))
        {
            *m_pSettings = m_accepted = m_applied;
            wchar_t text[100];
            swprintf_s(text, L"Could not apply settings (0x%08X).", unsigned(hr));
            m_error = text;
        }
        else
            m_applied = *m_pSettings;
    }
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

void Direct2DHostWindow::TransferIni(bool importing)
{
    EndEdit();
    if (m_pending)
        Preview();
    wchar_t path[32768] = L"Settings.ini";
    OPENFILENAMEW dialog = {sizeof(dialog)};
    dialog.hwndOwner = m_hwnd;
    dialog.lpstrFile = path;
    dialog.nMaxFile = DWORD(std::size(path));
    dialog.lpstrFilter = L"INI settings (*.ini)\0*.ini\0\0";
    dialog.lpstrDefExt = L"ini";
    dialog.lpstrTitle = importing ? L"Import renderer settings" : L"Export renderer settings";
    dialog.Flags =
        OFN_EXPLORER | OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST | (importing ? OFN_FILEMUSTEXIST : OFN_OVERWRITEPROMPT);
    const auto alive = m_alive;
    const BOOL chosen = importing ? GetOpenFileNameW(&dialog) : GetSaveFileNameW(&dialog);
    if (!*alive)
        return;
    if (!chosen)
    {
        if (CommDlgExtendedError())
            m_error = L"Could not open the INI file dialog.";
        InvalidateRect(m_hwnd, nullptr, FALSE);
        return;
    }
    try
    {
        if (!importing)
        {
            // An export is the settings file itself (Settings.ini).
            if (SUCCEEDED(SettingsIni::ExportText(path, SettingsStore::Text(), m_error)))
                m_error = L"All settings exported.";
        }
        else if (const auto text = SettingsBackup::ReadFile(path); SettingsStore::IsSettingsText(text))
        {
            if (MessageBoxW(m_hwnd,
                            Tr(L"Replace all settings with the ones in this file?").c_str(),
                            Tr(L"Import Settings").c_str(),
                            MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES ||
                !*alive)
                return;
            if (!SettingsStore::ReplaceAll(text))
                throw std::runtime_error("Could not apply INI settings. Check external ICC and LUT files.");
            // The menu, its theme and shortcuts, and the playing video follow.
            LoadMenuAppearance();
            LoadMenuLanguage();
            ++g_menuPaletteVersion;
            Shortcuts::g_cachedAt = Shortcuts::g_customAt = 0;
            ++ProfilePage::g_version;
            const std::wstring selected = m_pSettings->displayProfile;
            m_devices = DisplayProfiles::All();
            if (DisplayProfiles::ValidId(selected))
            {
                const auto imported = LoadSettings(selected);
                if (m_preview)
                    m_preview(imported);
                AdoptDisplayProfile(selected);
            }
            InitPages();
            m_error = L"All settings imported.";
        }
        else
        {
            const auto entries = SettingsIni::ReadEntries(text, 16 * 1024 * 1024, 131072);
            const auto version = entries.find({"FrankyRenderer", "FormatVersion"});
            HRESULT hr;
            if (version != entries.end() && version->second == "2")
            {
                const auto profiles = SettingsBackup::Parse(text);
                for (const auto& [id, profile] : profiles)
                    LiveSettings::RememberMetadata(GetParent(m_hwnd), id);
                hr = SettingsBackup::Apply(profiles, m_preview);
                if (SUCCEEDED(hr))
                {
                    const std::wstring selected = m_pSettings->displayProfile;
                    m_devices = DisplayProfiles::All();
                    AdoptDisplayProfile(selected);
                    m_error = L"All display profiles imported.";
                }
            }
            else
            {
                hr = ApplyImported(SettingsIni::Parse(text));
                if (SUCCEEDED(hr))
                    m_error = m_standalone ? L"INI imported. Select Save to keep it." : L"INI settings imported.";
            }
            if (FAILED(hr))
                m_error = L"Could not apply INI settings. Check external ICC and LUT files.";
        }
    }
    catch (const std::exception& ex)
    {
        const std::string message = ex.what();
        m_error.assign(message.begin(), message.end());
    }
    // The sidebar holding m_error is usually closed.
    if (!m_error.empty())
        ShowToast(Tr(m_error));
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

HRESULT Direct2DHostWindow::ApplyImported(const PlaceboSettings& candidate)
{
    auto selected = candidate;
    wcscpy_s(selected.displayProfile, m_pSettings->displayProfile);
    auto hr = ValidateSettings(selected);
    if (FAILED(hr))
        return hr;
    hr = m_preview ? m_preview(selected) : S_OK;
    if (FAILED(hr))
        return hr;
    EndEdit();
    // An import replaces the normal settings; a profile shown stays on top.
    m_base = selected;
    m_pending = false;
    m_scrollY = 0;
    m_searchQuery.clear();
    m_searchFocused = false;
    LoadEditTarget();
    return S_OK;
}

void Direct2DHostWindow::SelectDisplayProfile(const D2D1_RECT_F& rect)
{
    EndEdit();
    if (m_pending)
        Preview();
    const auto result = EnsureDisplayProfiles(DisplayProfiles::Connected(), LoadSettings());
    if (FAILED(result))
    {
        m_error = L"Could not read display profiles.";
        return;
    }
    m_devices = DisplayProfiles::All();
    const auto devices = m_devices;
    ChoicePopup popup;
    for (size_t i = 0; i < devices.size(); ++i)
    {
        popup.labels.push_back(devices[i].name + (devices[i].connected ? L"" : L" (Disconnected)"));
        if (devices[i].id == m_pSettings->displayProfile)
            popup.selected = int(i);
    }
    if (devices.empty())
        return;
    RECT anchor = {
        int(rect.left * Scale()), int(rect.top * Scale()), int(rect.right * Scale()), int(rect.bottom * Scale())};
    MapWindowPoints(m_hwnd, nullptr, reinterpret_cast<POINT*>(&anchor), 2);
    const auto alive = m_alive;
    const int selected = popup.Show(m_hwnd, anchor, Scale());
    if (!*alive || selected < 0 || devices[selected].id == m_pSettings->displayProfile)
        return;
    AdoptDisplayProfile(devices[selected].id);
}

void Direct2DHostWindow::SelectQualityPreset(const D2D1_RECT_F& rect)
{
    EndEdit();
    if (m_measurement)
        return;
    ChoicePopup popup;
    for (size_t i = 0; i < std::size(QualityPresetNames); ++i)
    {
        popup.labels.push_back(Tr(QualityPresetNames[i]));
        popup.descriptions.push_back(Tr(QualityPresetDescriptions[i]));
    }
    // The last entry measures instead of applying fixed values.
    const int measure = int(popup.labels.size());
    popup.labels.push_back(Tr(L"Measure this PC"));
    popup.descriptions.push_back(Tr(L"Picks the best settings for this PC."));
    // Custom stays last: the own values from before the last preset, kept per
    // display or profile, so they can always be brought back.
    const auto key = m_editing.empty() ? std::wstring(m_base.displayProfile) : L"profile-" + m_editing;
    PlaceboSettings saved;
    const bool haveCustom = LoadCustomQuality(key, saved);
    const int custom = int(popup.labels.size());
    popup.labels.push_back(Tr(L"Custom"));
    popup.descriptions.push_back(Tr(haveCustom ? L"Your own settings." : L"None saved yet."));
    const auto origin = Quality();
    const bool isCustom = origin.preset < 0 && !origin.measured;
    popup.selected = origin.measured ? measure : isCustom ? custom : origin.preset;
    RECT anchor = {
        int(rect.left * Scale()), int(rect.top * Scale()), int(rect.right * Scale()), int(rect.bottom * Scale())};
    MapWindowPoints(m_hwnd, nullptr, reinterpret_cast<POINT*>(&anchor), 2);
    const auto alive = m_alive;
    const int selected = popup.Show(m_hwnd, anchor, Scale());
    if (!*alive || selected < 0)
        return;
    if (selected == custom)
    {
        if (isCustom || !haveCustom)
            return;
        CopyQualitySettings(saved, *m_pSettings);
        m_pSettings->measuredQuality = 0;
    }
    else
    {
        // Leaving own values keeps them for Custom.
        if (isCustom)
            SaveCustomQuality(key, *m_pSettings);
        if (selected == measure)
        {
            StartMeasurement();
            return;
        }
        ApplyQualityPreset(*m_pSettings, selected);
    }
    // Controls hold their own copies of choice lists; rebuild them for the new values.
    m_pDraggingSlider = nullptr;
    m_keyboardIndex = -1;
    m_hitRegions.clear();
    InitPages();
    Changed();
}

void Direct2DHostWindow::StartMeasurement()
{
    // The display profile being edited decides the GPU and display mode.
    HMONITOR monitor = MonitorFromWindow(m_hwnd, MONITOR_DEFAULTTONEAREST);
    for (const auto& device : m_devices)
        if (device.connected && device.id == m_pSettings->displayProfile && device.monitor)
            monitor = device.monitor;
    BenchmarkTarget target;
    if (!FindBenchmarkTarget(monitor, target) &&
        !FindBenchmarkTarget(MonitorFromWindow(m_hwnd, MONITOR_DEFAULTTONEAREST), target))
    {
        ShowToast(Tr(L"Could not measure this display."));
        return;
    }
    auto job = std::make_shared<Measurement>();
    job->profile = m_pSettings->displayProfile;
    const PlaceboSettings settings = *m_pSettings;
    m_measurement = job;
    m_measureThread = std::thread(
        [job, settings, target]
        {
            QualityBenchmark benchmark;
            job->result = benchmark.Run(settings, target, &job->progress, &job->cancel);
            job->done = true;
        });
    SetTimer(m_hwnd, 19, 100, nullptr);
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

void Direct2DHostWindow::FinishMeasurement()
{
    KillTimer(m_hwnd, 19);
    m_measureThread.join();
    const auto job = std::move(m_measurement);
    // A profile switch while measuring leaves the new profile untouched.
    if (job->profile != m_pSettings->displayProfile)
    {
        InvalidateRect(m_hwnd, nullptr, FALSE);
        return;
    }
    if (!job->result.ok)
    {
        ShowToast(Tr(L"Measurement failed."));
        return;
    }
    EndEdit();
    ApplyMeasuredQuality(*m_pSettings, job->result.upgrades);
    m_pDraggingSlider = nullptr;
    m_keyboardIndex = -1;
    m_hitRegions.clear();
    InitPages();
    Changed();
    // Name the preset when the result equals one, so an unchanged header
    // label still shows that the measurement happened.
    wchar_t summary[256] = {};
    const int same = MeasuredPresetMatch(job->result.upgrades);
    if (same >= 0)
        swprintf_s(summary,
                   Tr(L"Measured: same as %s (%.1f of %.1f ms)").c_str(),
                   Tr(QualityPresetNames[same]).c_str(),
                   job->result.milliseconds,
                   job->result.budget);
    else
        swprintf_s(summary,
                   Tr(L"Measured: %s (%.1f of %.1f ms)").c_str(),
                   DescribeMeasuredQuality(job->result.upgrades).c_str(),
                   job->result.milliseconds,
                   job->result.budget);
    ShowToast(summary);
}

void Direct2DHostWindow::ResetAll()
{
    EndEdit();
    const auto alive = m_alive;
    if (!m_editing.empty())
    {
        const int answer = MessageBoxW(
            m_hwnd,
            ProfilePage::Fill(Tr(L"Reset all settings of the profile \"%s\" to neutral values?"), m_editing).c_str(),
            Tr(L"Reset All").c_str(),
            MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2);
        if (!*alive || answer != IDYES)
            return;
        // As when the profile was created: neutral video settings, the display's from Main.
        ContentProfiles::Profile neutral;
        neutral.overrides = ContentProfiles::Neutral(m_base);
        *m_pSettings = ContentProfiles::Apply(m_base, neutral);
        m_pDraggingSlider = nullptr;
        m_keyboardIndex = -1;
        m_hitRegions.clear();
        InitPages();
        Changed();
        ShowToast(Tr(L"The profile has neutral settings again."));
        return;
    }
    const int answer =
        MessageBoxW(m_hwnd,
                    Tr(L"Reset all settings for this display to their defaults? Theme and language stay.").c_str(),
                    Tr(L"Reset All").c_str(),
                    MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2);
    if (!*alive || answer != IDYES)
        return;
    PlaceboSettings defaults;
    wcscpy_s(defaults.displayProfile, m_base.displayProfile);
    *m_pSettings = defaults;
    m_pDraggingSlider = nullptr;
    m_keyboardIndex = -1;
    m_hitRegions.clear();
    InitPages();
    Changed();
    ShowToast(Tr(L"All settings reset to defaults."));
}

void Direct2DHostWindow::ShowToast(const std::wstring& text)
{
    m_toast = text;
    SetTimer(m_hwnd, 20, 4000, nullptr);
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

void Direct2DHostWindow::DrawToast(D2D1_SIZE_F size)
{
    if (m_toast.empty())
        return;
    ComPtr<IDWriteTextLayout> layout;
    DWRITE_TEXT_METRICS metrics = {};
    const float maxWidth = std::max(120.f, size.width - 48.f);
    if (FAILED(m_pDWriteFactory->CreateTextLayout(
            m_toast.c_str(), UINT32(m_toast.size()), m_fmtNav.Get(), maxWidth - 32, 200, layout.GetAddressOf())) ||
        FAILED(layout->GetMetrics(&metrics)))
        return;
    const float w = std::ceil(metrics.width) + 32, h = std::ceil(metrics.height) + 20;
    const auto box = D2D1::RectF((size.width - w) / 2, size.height - h - 20, (size.width + w) / 2, size.height - 20);
    m_pRenderTarget->FillRoundedRectangle(D2D1::RoundedRect(box, 8, 8), m_brushBgCardHeader.Get());
    m_pRenderTarget->DrawRoundedRectangle(D2D1::RoundedRect(box, 8, 8), m_brushAccent.Get(), 1);
    m_pRenderTarget->DrawTextLayout(D2D1::Point2F(box.left + 16, box.top + 10), layout.Get(), m_brushTextMain.Get());
}

// Asks before a profile is deleted: the menu dims and a card in the theme's
// colours offers Delete and Cancel.
void Direct2DHostWindow::DrawDeleteDialog(D2D1_SIZE_F size)
{
    if (m_deleteTab.empty())
    {
        m_dialogBox = m_dialogConfirm = m_dialogCancel = {};
        return;
    }
    ComPtr<ID2D1SolidColorBrush> shade, danger;
    if (FAILED(m_pRenderTarget->CreateSolidColorBrush(D2D1::ColorF(0, .55f), shade.GetAddressOf())) ||
        FAILED(m_pRenderTarget->CreateSolidColorBrush(D2D1::ColorF(0xE5484D), danger.GetAddressOf())))
        return;
    m_pRenderTarget->FillRectangle(D2D1::RectF(0, 0, size.width, size.height), shade.Get());

    const float w = std::min(380.f, size.width - 32.f), h = 158.f;
    m_dialogBox = D2D1::RectF((size.width - w) / 2, (size.height - h) / 2, (size.width + w) / 2, (size.height + h) / 2);
    m_pRenderTarget->FillRoundedRectangle(D2D1::RoundedRect(m_dialogBox, 10, 10), m_brushBgCardHeader.Get());
    m_pRenderTarget->DrawRoundedRectangle(D2D1::RoundedRect(m_dialogBox, 10, 10), m_brushBorderCard.Get(), 1);

    const auto title = Tr(L"Delete profile?");
    m_pRenderTarget->DrawText(
        title.c_str(),
        UINT32(title.size()),
        m_fmtCardTitle.Get(),
        D2D1::RectF(m_dialogBox.left + 22, m_dialogBox.top + 18, m_dialogBox.right - 22, m_dialogBox.top + 44),
        m_brushTextMain.Get());
    auto body = Tr(L"\"%s\" and its settings will be removed.");
    if (const auto at = body.find(L"%s"); at != std::wstring::npos)
        body.replace(at, 2, m_deleteTab);
    m_pRenderTarget->DrawText(
        body.c_str(),
        UINT32(body.size()),
        m_fmtDesc.Get(),
        D2D1::RectF(m_dialogBox.left + 22, m_dialogBox.top + 52, m_dialogBox.right - 22, m_dialogBox.bottom - 56),
        m_brushTextMuted.Get());

    m_dialogConfirm =
        D2D1::RectF(m_dialogBox.right - 122, m_dialogBox.bottom - 50, m_dialogBox.right - 22, m_dialogBox.bottom - 18);
    m_dialogCancel =
        D2D1::RectF(m_dialogConfirm.left - 110, m_dialogConfirm.top, m_dialogConfirm.left - 10, m_dialogConfirm.bottom);
    const auto over = [&](const D2D1_RECT_F& r)
    {
        return m_dialogMouse.x >= r.left && m_dialogMouse.x <= r.right && m_dialogMouse.y >= r.top &&
               m_dialogMouse.y <= r.bottom;
    };
    const auto button = [&](const D2D1_RECT_F& r, const std::wstring& text, bool destructive)
    {
        const auto rounded = D2D1::RoundedRect(r, 6, 6);
        if (destructive)
        {
            danger->SetOpacity(over(r) ? 1.f : .85f);
            m_pRenderTarget->FillRoundedRectangle(rounded, danger.Get());
        }
        else
        {
            m_pRenderTarget->FillRoundedRectangle(rounded, m_brushInputBg.Get());
            if (over(r))
                m_pRenderTarget->FillRoundedRectangle(rounded, m_brushHoverBg.Get());
        }
        const auto paragraph = m_fmtChoice->GetParagraphAlignment();
        m_fmtChoice->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        m_fmtChoice->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        m_pRenderTarget->DrawText(text.c_str(), UINT32(text.size()), m_fmtChoice.Get(), r, m_brushTextMain.Get());
        m_fmtChoice->SetParagraphAlignment(paragraph);
        m_fmtChoice->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    };
    button(m_dialogCancel, Tr(L"Cancel"), false);
    button(m_dialogConfirm, Tr(L"Delete"), true);
}

void Direct2DHostWindow::CloseDeleteDialog(bool confirm)
{
    const auto name = m_deleteTab;
    m_deleteTab.clear();
    if (confirm && !name.empty())
        ProfilePage::Delete(name);
    // The tabs may move; drop highlights and ignore a following double-click.
    m_hoverRect = m_previousHoverRect = m_pressRect = {};
    m_hoverTab = -1;
    m_profileCreated = GetTickCount64();
    m_dialogMouse = {-1, -1};
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

// The profile the menu edits; empty for Main or a profile that is gone.
std::wstring Direct2DHostWindow::EditTarget() const
{
    if (m_selection.empty() || !_wcsicmp(m_selection.c_str(), ContentProfiles::DefaultName))
        return {};
    const auto profiles = ContentProfiles::Load();
    const auto* found = ContentProfiles::Find(profiles, m_selection);
    return found ? found->name : std::wstring();
}

// Shows the edited profile on top of the normal settings.
void Direct2DHostWindow::LoadEditTarget()
{
    m_editing = EditTarget();
    auto view = m_base;
    if (!m_editing.empty())
    {
        const auto profiles = ContentProfiles::Load();
        if (const auto* found = ContentProfiles::Find(profiles, m_editing))
            view = ContentProfiles::Apply(m_base, *found);
    }
    *m_pSettings = m_accepted = m_applied = view;
    m_pDraggingSlider = nullptr;
    m_keyboardIndex = -1;
    m_hitRegions.clear();
    InitPages();
    if (m_hwnd)
        InvalidateRect(m_hwnd, nullptr, FALSE);
}

// Chooses Main or a profile for the menu; the playing video previews it
// while the menu is open.
void Direct2DHostWindow::SelectProfile(const std::wstring& selection)
{
    EndEdit();
    if (m_pending)
        Preview();
    m_selection = selection;
    ContentProfiles::StartPreview(selection);
    m_previewing = true;
    LoadEditTarget();
    if (m_preview)
        m_preview(m_base);
}

void Direct2DHostWindow::SelectProfileMenu(const D2D1_RECT_F& rect)
{
    EndEdit();
    // Names only, so the list is as narrow as the box.
    const auto profiles = ContentProfiles::Load();
    std::vector<std::wstring> choices = {ContentProfiles::DefaultName};
    ChoicePopup popup;
    popup.labels = {Tr(L"Main")};
    for (const auto& profile : profiles)
    {
        choices.push_back(profile.name);
        popup.labels.push_back(profile.name);
    }
    popup.selected = 0;
    for (size_t i = 1; i < choices.size(); ++i)
        if (!_wcsicmp(choices[i].c_str(), m_selection.c_str()))
            popup.selected = int(i);
    RECT anchor = {
        int(rect.left * Scale()), int(rect.top * Scale()), int(rect.right * Scale()), int(rect.bottom * Scale())};
    MapWindowPoints(m_hwnd, nullptr, reinterpret_cast<POINT*>(&anchor), 2);
    const auto alive = m_alive;
    const int selected = popup.Show(m_hwnd, anchor, Scale());
    if (!*alive || selected < 0)
        return;
    SelectProfile(choices[size_t(selected)]);
}

// After the Profiles page changed profiles: follow a renamed profile, fall
// back to Default for a deleted one, and let the renderer read them again.
void Direct2DHostWindow::SyncProfiles()
{
    if (m_pending)
        Preview();
    if (!ProfilePage::g_renamedFrom.empty() && !_wcsicmp(m_selection.c_str(), ProfilePage::g_renamedFrom.c_str()))
    {
        m_selection = ProfilePage::g_renamedTo;
        if (m_previewing)
            ContentProfiles::StartPreview(m_selection);
    }
    ProfilePage::g_renamedFrom.clear();
    if (_wcsicmp(m_selection.c_str(), ContentProfiles::DefaultName) && EditTarget().empty())
    {
        m_selection = ContentProfiles::DefaultName;
        if (m_previewing)
            ContentProfiles::StartPreview(m_selection);
    }
    if (EditTarget() != m_editing)
        LoadEditTarget();
    if (m_preview)
        m_preview(m_base);
}

// A reset returns to the built-in value, in Main and in a profile alike.
void Direct2DHostWindow::ResetControl(D2DControl& c)
{
    if (c.reset)
        c.reset();
}

// Carries out what a Profiles page control asked for; true when the settings
// shown were replaced and the change needs no further handling.
bool Direct2DHostWindow::HandleProfileRequests()
{
    if (ProfilePage::g_requestTransfer)
    {
        const bool importing = ProfilePage::g_requestTransfer == 1;
        ProfilePage::g_requestTransfer = 0;
        TransferIni(importing);
        return true;
    }
    if (!ProfilePage::g_notice.empty())
    {
        ShowToast(ProfilePage::g_notice);
        ProfilePage::g_notice.clear();
    }
    if (!ProfilePage::g_requestDisplay.empty())
    {
        const auto id = ProfilePage::g_requestDisplay;
        ProfilePage::g_requestDisplay.clear();
        if (id != m_base.displayProfile)
        {
            if (m_pending)
                Preview();
            if (SUCCEEDED(EnsureDisplayProfiles(DisplayProfiles::Connected(), LoadSettings())))
            {
                m_devices = DisplayProfiles::All();
                AdoptDisplayProfile(id);
            }
            else
                m_error = L"Could not read display profiles.";
        }
        return true;
    }
    if (ProfilePage::g_selectionRequested)
    {
        ProfilePage::g_selectionRequested = false;
        const auto name = ProfilePage::g_requestSelection;
        // A new profile starts as after a fresh install, except for the display.
        if (std::exchange(ProfilePage::g_selectionCreated, false))
        {
            if (m_pending)
                Preview();
            const auto profiles = ContentProfiles::Load();
            if (const auto* found = ContentProfiles::Find(profiles, name))
            {
                auto created = *found;
                created.overrides = ContentProfiles::Neutral(m_base);
                if (!ContentProfiles::Save(created))
                    m_error = L"Could not save the profile.";
            }
        }
        SelectProfile(name);
        ShowToast(ProfilePage::Fill(Tr(L"The menu now shows \"%s\". Changes on all pages go into the profile."), name));
        return true;
    }
    return false;
}

void Direct2DHostWindow::AdoptDisplayProfile(const std::wstring& id)
{
    if (!DisplayProfiles::ValidId(id))
        return;
    EndEdit();
    m_base = m_saved = LoadSettings(id);
    m_pending = false;
    LoadEditTarget();
}

// Parses an edited number; rejects partial input and values outside the control.
static bool ParseEditNumber(const D2DControl& c, std::wstring number, float& out)
{
    std::replace(number.begin(), number.end(), L',', L'.');
    if (number.empty())
        return false;
    wchar_t* end = nullptr;
    errno = 0;
    const double v = wcstod(number.c_str(), &end);
    if (end == number.c_str() || *end || errno == ERANGE || !std::isfinite(v) || v < c.minVal || v > c.maxVal ||
        (c.kind == ControlKind::SliderInt && std::floor(v) != v))
        return false;
    out = float(v);
    return true;
}

void Direct2DHostWindow::EndEdit(bool accept)
{
    if (m_edit)
    {
        HWND edit = m_edit;
        wchar_t text[256];
        GetWindowTextW(edit, text, 256);
        if (m_renamingDisplay && accept)
        {
            if (SUCCEEDED(DisplayProfiles::Rename(m_pSettings->displayProfile, text)))
                m_devices = DisplayProfiles::All();
            else
                m_error = L"Enter a display name (1 to 80 characters).";
            InvalidateRect(m_hwnd, nullptr, FALSE);
        }
        // Clear the edit state first: committing can rebuild the pages.
        auto control = m_editControl;
        m_edit = nullptr;
        m_editControl = nullptr;
        m_renamingDisplay = false;
        m_editingShaderSearch = false;
        DestroyWindow(edit);
        if (!control)
            return;
        float value = 0;
        if (control->kind == ControlKind::Text)
        {
            if (!accept || (control->getText && control->getText() == text))
                return;
            if (!control->setText || !control->setText(text))
            {
                m_error = control->invalidText.empty() ? L"Invalid text." : control->invalidText;
                InvalidateRect(m_hwnd, nullptr, FALSE);
                return;
            }
            Changed();
        }
        else if (!accept)
        {
            if (m_editAdjusted)
            {
                control->set(m_editOriginal);
                Changed();
            }
        }
        else if (!ParseEditNumber(*control, text, value))
        {
            if (m_editAdjusted)
            {
                control->set(m_editOriginal);
                Changed();
            }
            m_error = L"Enter a number within the supported range.";
            InvalidateRect(m_hwnd, nullptr, FALSE);
        }
        else if (value != control->Value())
        {
            control->set(value);
            Changed();
        }
    }
}

void Direct2DHostWindow::BeginEdit(D2DControl* control, const D2D1_RECT_F& r, bool renameDisplay)
{
    EndEdit();
    m_editControl = control;
    m_renamingDisplay = renameDisplay;
    m_editOriginal = control ? control->Value() : 0;
    m_editAdjusted = false;
    float scale = Scale();
    wchar_t text[64] = {};
    if (control)
    {
        if (control->kind == ControlKind::SliderInt || control->kind == ControlKind::SliderFloat)
            swprintf_s(text, L"%s", NumberText(*control, control->Value()).c_str());
        else
            swprintf_s(text, L"%.9g", double(control->Value()));
    }
    // Numbers are centred in their box; keep them in place while typing.
    const bool number =
        control && (control->kind == ControlKind::SliderInt || control->kind == ControlKind::SliderFloat);
    m_edit = CreateWindowExW(0,
                             L"EDIT",
                             text,
                             WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL | (number ? ES_CENTER : 0),
                             int(r.left * scale),
                             int(r.top * scale),
                             int((r.right - r.left) * scale),
                             int((r.bottom - r.top) * scale),
                             m_hwnd,
                             reinterpret_cast<HMENU>(7001),
                             nullptr,
                             nullptr);
    SendMessageW(m_edit, EM_SETLIMITTEXT, 127, 0);
    if (control && control->kind == ControlKind::Text)
    {
        SendMessageW(m_edit, EM_SETLIMITTEXT, 255, 0);
        SetWindowTextW(m_edit, control->getText ? control->getText().c_str() : L"");
    }
    else if (renameDisplay)
    {
        SendMessageW(m_edit, EM_SETLIMITTEXT, 80, 0);
        for (const auto& device : m_devices)
            if (device.id == m_pSettings->displayProfile)
                SetWindowTextW(m_edit, device.name.c_str());
    }
    else if (!control)
        SetWindowTextW(m_edit, m_searchQuery.c_str());
    if (m_editFont)
        DeleteObject(m_editFont);
    // Text controls and the search box keep the 14 DIP font they are drawn
    // with; DirectWrite draws both as Segoe UI Semibold. GDI turns Segoe UI
    // semibold into bold, so the semibold face is named directly.
    // Numbers are drawn at 13 DIP with grayscale smoothing; GDI regular with
    // grayscale smoothing matches their stroke, ClearType makes them look thinner.
    const bool matchDrawn = (control && control->kind == ControlKind::Text) || (!control && !renameDisplay);
    const std::wstring gdiFace = MenuGdiFont();
    const wchar_t* face = matchDrawn && gdiFace == L"Segoe UI" ? L"Segoe UI Semibold" : gdiFace.c_str();
    m_editFont = CreateFontW(-int((matchDrawn ? 14 : 13) * scale + .5f),
                             0,
                             0,
                             0,
                             matchDrawn ? FW_SEMIBOLD : FW_NORMAL,
                             FALSE,
                             FALSE,
                             FALSE,
                             DEFAULT_CHARSET,
                             0,
                             0,
                             number ? ANTIALIASED_QUALITY : CLEARTYPE_QUALITY,
                             0,
                             face);
    SendMessageW(m_edit, WM_SETFONT, reinterpret_cast<WPARAM>(m_editFont), TRUE);
    if (matchDrawn || number)
        SendMessageW(m_edit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, 0);
    if (number)
    {
        // A one-line edit draws its text at the top. Make it one line high and
        // centre it in the box, where the number is drawn, so it does not jump.
        // GDI sets the glyphs 1 DIP lower than DirectWrite in the same line.
        TEXTMETRICW metrics = {};
        if (HDC dc = GetDC(m_edit))
        {
            const auto old = SelectObject(dc, m_editFont);
            GetTextMetricsW(dc, &metrics);
            SelectObject(dc, old);
            ReleaseDC(m_edit, dc);
        }
        if (metrics.tmHeight > 0)
        {
            const int middle = int((r.top + r.bottom) * .5f * scale + .5f);
            SetWindowPos(m_edit,
                         nullptr,
                         int(r.left * scale),
                         middle - metrics.tmHeight / 2 - int(scale + .5f),
                         int((r.right - r.left) * scale),
                         metrics.tmHeight,
                         SWP_NOZORDER | SWP_NOACTIVATE);
        }
    }
    SetWindowSubclass(m_edit, EditProc, 1, reinterpret_cast<DWORD_PTR>(this));
    SetFocus(m_edit);
    SendMessageW(m_edit, EM_SETSEL, 0, -1);
}

void Direct2DHostWindow::EditChanged()
{
    if (!m_edit)
        return;
    wchar_t text[128];
    GetWindowTextW(m_edit, text, 128);
    if (m_renamingDisplay)
        return;
    if (m_editingShaderSearch)
    {
        SetShaderQuery(text);
        return;
    }
    if (!m_editControl)
    {
        m_searchQuery = text;
        const auto first = m_searchQuery.find_first_not_of(L" \t\r\n");
        if (first == std::wstring::npos)
            m_searchQuery.clear();
        else
            m_searchQuery = m_searchQuery.substr(first, m_searchQuery.find_last_not_of(L" \t\r\n") - first + 1);
        m_scrollY = 0;
        m_keyboardIndex = -1;
        InvalidateRect(m_hwnd, nullptr, FALSE);
        return;
    }
    // Numbers apply on Enter, Tab or leaving the field; partial input such as
    // "10" on the way to "1000" must not reach the renderer.
}

LRESULT CALLBACK Direct2DHostWindow::EditProc(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data)
{
    auto p = reinterpret_cast<Direct2DHostWindow*>(data);
    if (msg == WM_GETDLGCODE)
        return DLGC_WANTALLKEYS;
    // Leaving the field (for example to the host's OK button) commits it.
    if (msg == WM_KILLFOCUS && (p->m_renamingDisplay || p->m_editControl))
    {
        p->EndEdit();
        return 0;
    }
    if (msg == WM_KEYDOWN)
    {
        if (p->m_renamingDisplay && (w == VK_RETURN || w == VK_ESCAPE))
        {
            p->EndEdit(w == VK_RETURN);
            InvalidateRect(p->m_hwnd, nullptr, FALSE);
            SetFocus(p->m_hwnd);
            return 0;
        }
        if (w == VK_ESCAPE && p->m_editingShaderSearch)
            p->SetShaderQuery(L"");
        if (w == VK_ESCAPE && !p->m_editControl && !p->m_editingShaderSearch)
        {
            p->m_searchQuery.clear();
            p->m_scrollY = 0;
            p->m_searchFocused = false;
            InvalidateRect(p->m_hwnd, nullptr, FALSE);
        }
        if (w == VK_RETURN || w == VK_ESCAPE || w == VK_TAB)
        {
            p->EndEdit(w != VK_ESCAPE);
            SetFocus(p->m_hwnd);
            return 0;
        }
        if (p->m_editControl && p->m_editControl->kind != ControlKind::Text && (w == VK_UP || w == VK_DOWN))
        {
            // Arrow steps preview immediately; Escape still restores the opening value.
            auto c = p->m_editControl;
            wchar_t current[128];
            GetWindowTextW(h, current, 128);
            float v = c->Value();
            ParseEditNumber(*c, current, v);
            v = std::clamp(v + (w == VK_UP ? NumberStep(*c) : -NumberStep(*c)), c->minVal, c->maxVal);
            c->set(v);
            p->m_editAdjusted = true;
            p->Changed();
            wchar_t text[64];
            swprintf_s(text, L"%s", NumberText(*c, c->Value()).c_str());
            SetWindowTextW(h, text);
            SendMessageW(h, EM_SETSEL, 0, -1);
            return 0;
        }
    }
    return DefSubclassProc(h, msg, w, l);
}

void Direct2DHostWindow::OnLButtonDown(float x, float y)
{
    HideShaderTooltip();
    StopNumberRepeat();
    // Any click ends waiting for keys; a click on the same field only ends it.
    const int capturing = m_shortcutCapture;
    StopShortcutCapture();
    const auto alive = m_alive;
    EndEdit();
    SetFocus(m_hwnd);
    // The delete dialog takes every click; outside it counts as Cancel.
    if (!m_deleteTab.empty())
    {
        const auto inside = [&](const D2D1_RECT_F& r)
        { return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom; };
        if (inside(m_dialogConfirm))
            CloseDeleteDialog(true);
        else if (inside(m_dialogCancel) || !inside(m_dialogBox))
            CloseDeleteDialog(false);
        return;
    }
    if (m_navigationProgress > 0.f && m_navigationProgress < 1.f)
        return;
    if (!m_shaderOnly && !m_navigationOpen && x < 60)
    {
        if (y >= 62 && y < 62 + float(m_pages.size()) * 36)
        {
            SelectPage(int((y - 62) / 36));
        }
        if (y < 54)
            SetNavigationOpen(true);
        InvalidateRect(m_hwnd, nullptr, FALSE);
        return;
    }
    if (m_navigationOpen && (x > SettingsLayout::SidebarWidth || (x < 60 && y < 54)))
    {
        SetNavigationOpen(false);
        InvalidateRect(m_hwnd, nullptr, FALSE);
        return;
    }
    if (m_shaderHeader.right > m_shaderHeader.left && x >= m_shaderHeader.left && x <= m_shaderHeader.right && y >= m_shaderHeader.top && y <= m_shaderHeader.bottom)
    {
        if (x < m_shaderHeader.left + ShaderStarWidth) { SortShaderFavorites(); return; }
        const int divider = ShaderDivider(x,y);
        if (divider >= 0) { m_shaderColumnDrag = divider; SetCapture(m_hwnd); }
        else SortShaderColumn(x < m_shaderDividers[0] ? 0 : x < m_shaderDividers[1] ? 1 : x < m_shaderDividers[2] ? 2 : x < m_shaderDividers[3] ? 3 : 4);
        return;
    }
    for (const auto& h : m_hitRegions)
        if (h.type == HitRegion::Scrollbar && x >= h.rect.left && x <= h.rect.right && y >= h.rect.top &&
            y <= h.rect.bottom)
        {
            m_scrollDrag = h.pageIndex;
            m_scrollTrack = h.rect;
            m_scrollThumb = h.trackRect;
            m_scrollGrab = y >= h.trackRect.top && y <= h.trackRect.bottom ? y - h.trackRect.top
                                                                           : (h.trackRect.bottom - h.trackRect.top) / 2;
            SetCapture(m_hwnd);
            OnMouseMove(x, y, MK_LBUTTON);
            return;
        }
    // Copy the region: popup/file dialogs can cause paint and rebuild the list.
    for (const auto region : m_hitRegions)
    {
        const auto& h = region;
        if (x < h.rect.left || x > h.rect.right || y < h.rect.top || y > h.rect.bottom)
            continue;
        // The search field shows focus with its border instead of a highlight;
        // a tab's close mark has no highlight of its own.
        m_pressRect = h.type == HitRegion::SearchBox || h.type == HitRegion::TabClose ? D2D1_RECT_F{} : h.rect;
        m_pressSlider = h.type == HitRegion::Slider;
        if (m_pressSlider && h.pControl)
        {
            const float center = h.trackRect.left + SliderFraction(*h.pControl, h.pControl->Value()) *
                                                        (h.trackRect.right - h.trackRect.left);
            const float middle = (h.trackRect.top + h.trackRect.bottom) / 2;
            m_pressRect = D2D1::RectF(center - 9, middle - 9, center + 9, middle + 9);
        }
        m_pressedAt = GetTickCount64();
        SetTimer(m_hwnd, 17, AnimationTick, nullptr);
        if (h.type == HitRegion::NavItem)
        {
            SetNavigationOpen(false);
            SelectPage(h.pageIndex);
        }
        else if (h.type == HitRegion::ChoiceTab && h.pControl)
        {
            if (int(h.pControl->Value()) != h.pageIndex)
            {
                h.pControl->set(float(h.pageIndex));
                Changed();
            }
            InvalidateRect(m_hwnd, nullptr, FALSE);
            return;
        }
        else if (h.type == HitRegion::TabClose)
        {
            // Opens the dialog that asks before deleting.
            const auto tabs = CardTabs(m_pages[size_t(m_activePage)]);
            if (size_t(h.pageIndex) < tabs.size())
            {
                m_deleteTab = tabs[size_t(h.pageIndex)];
                m_hoverRect = m_previousHoverRect = m_pressRect = {};
                m_hoverTab = -1;
                POINT cursor = {};
                GetCursorPos(&cursor);
                ScreenToClient(m_hwnd, &cursor);
                m_dialogMouse = D2D1::Point2F(float(cursor.x) / Scale(), float(cursor.y) / Scale());
            }
            InvalidateRect(m_hwnd, nullptr, FALSE);
            return;
        }
        else if (h.type == HitRegion::CardTab)
        {
            // The "+" tab adds a profile at once and opens its tab.
            if (m_pages[m_activePage].name == L"Profiles")
                if (const auto tabs = CardTabs(m_pages[m_activePage]);
                    size_t(h.pageIndex) < tabs.size() && tabs[size_t(h.pageIndex)] == ProfilePage::NewTab)
                {
                    ProfilePage::Create();
                    HandleProfileRequests();
                    m_profileCreated = GetTickCount64();
                    // The tabs move; drop the highlight left on the old "+" place.
                    m_hoverRect = m_previousHoverRect = m_pressRect = {};
                    m_hoverTab = -1;
                    InvalidateRect(m_hwnd, nullptr, FALSE);
                    return;
                }
            if (m_activeCard != h.pageIndex)
            {
                m_previousCard = m_activeCard;
                m_activeCard = h.pageIndex;
                ContentTransition();
            }
            m_scrollY = 0;
            InvalidateRect(m_hwnd, nullptr, FALSE);
            return;
        }
        else if (h.type == HitRegion::SearchBox)
        {
            m_searchFocused = true;
            BeginEdit(nullptr, SearchEditRect(m_searchBox));
        }
        else if (h.type == HitRegion::SearchClearBtn)
        {
            m_searchQuery.clear();
            m_scrollY = 0;
            m_searchFocused = true;
            BeginEdit(nullptr, SearchEditRect(m_searchBox));
        }
        else if (h.type == HitRegion::PopupOpacity)
        {
            m_popupOpacityDrag=true; SetCapture(m_hwnd); PopupOpacityAt(x); return;
        }
        else if (h.type == HitRegion::PopupPin)
        {
            m_popupPinned=!m_popupPinned;
            SetWindowPos(GetAncestor(m_hwnd,GA_ROOT),m_popupPinned?HWND_TOPMOST:HWND_NOTOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
            StatisticsWindowPreferences::Write(L"PopupShaderPinned",DWORD(m_popupPinned));
            InvalidateRect(m_hwnd,nullptr,FALSE); return;
        }
        else if (h.type == HitRegion::PopupClose)
        {
            PostMessageW(GetAncestor(m_hwnd,GA_ROOT),WM_CLOSE,0,0); return;
        }
        else if (h.type == HitRegion::PopupDrag)
        {
            m_hoverRect = m_previousHoverRect = m_pressRect = {};
            InvalidateRect(m_hwnd,nullptr,FALSE);
            POINT cursor{}; GetCursorPos(&cursor);
            ReleaseCapture(); SendMessageW(GetAncestor(m_hwnd,GA_ROOT),WM_NCLBUTTONDOWN,HTCAPTION,MAKELPARAM(cursor.x,cursor.y)); return;
        }
        else if (h.type == HitRegion::ShaderFilter)
        {
            ShaderFilterMenu(h.rect);
            return;
        }
        else if (h.type == HitRegion::ShaderTest)
        {
            BOOL active=FALSE;
            if(HasComparison() && SUCCEEDED(m_readBypass(&active)))
                m_writeBypass(!active);
            RefreshShaderTest();
            return;
        }
        else if (h.type == HitRegion::ShaderAllOff)
        {
            for (auto& shader : m_pSettings->userShaders.shaders) shader.enabled = 0;
            Changed();
            return;
        }
        else if (h.type == HitRegion::ShaderSearch || h.type == HitRegion::ShaderSearchClear)
        {
            if (h.type == HitRegion::ShaderSearchClear) SetShaderQuery(L"");
            m_searchFocused = false;
            const auto global = m_searchQuery;
            BeginEdit(nullptr, SearchEditRect(m_shaderSearchBox));
            m_searchQuery = global;
            m_editingShaderSearch = true;
            if (m_edit)
            {
                SetWindowTextW(m_edit, m_shaderQuery.c_str());
                SendMessageW(m_edit, EM_SETSEL, 0, -1);
            }
            return;
        }
        else if (h.type == HitRegion::ShaderOptions)
        {
            m_selectedShader = h.pageIndex;
            InvalidateRect(m_hwnd,nullptr,FALSE);
            OpenShaderParameters(h.pageIndex);
            return;
        }
        else if (h.type == HitRegion::ShaderFavorite)
        {
            ToggleShaderFavorite(h.pageIndex);
            return;
        }
        else if (h.type == HitRegion::ShaderToggle)
        {
            auto& shader = m_pSettings->userShaders.shaders[h.pageIndex];
            if (ShaderCatalog[h.pageIndex].usable)
                shader.enabled = !shader.enabled;
            Changed();
        }
        else if (h.type == HitRegion::ShaderItem)
        {
            m_selectedShader = h.pageIndex;
            m_keyboardIndex = -1;
            InvalidateRect(m_hwnd, nullptr, FALSE);
        }
        else if (h.type == HitRegion::ResetBtn)
        {
            // Every key at once: ask first.
            if (m_pages[m_activePage].name == L"Shortcuts" &&
                MessageBoxW(m_hwnd,
                            Tr(L"Remove all shortcuts? Ctrl+J stays for the statistics.").c_str(),
                            Tr(L"Reset Shortcuts").c_str(),
                            MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
                return;
            if (!*alive)
                return;
            const bool shaders = m_pages[m_activePage].name == L"Shaders";
            for (auto& card : m_pages[m_activePage].cards)
            {
                if (shaders && card.title != ShaderCatalog[m_selectedShader].label)
                    continue;
                for (auto& c : card.controls)
                    // The chain order belongs to all shaders, not the selected one.
                    if (c.reset && !(shaders && c.id == L"Chain Position"))
                        ResetControl(c);
            }
            Changed();
        }
        else if (h.type == HitRegion::RenameDisplay)
        {
            auto rect = m_displayRect;
            rect.left += 10;
            rect.right -= 10;
            rect.top += 6;
            rect.bottom -= 5;
            BeginEdit(nullptr, rect, true);
            return;
        }
        else if (h.type == HitRegion::DisplayProfile)
        {
            const auto rect = h.rect;
            SelectDisplayProfile(rect);
            return;
        }
        else if (h.type == HitRegion::ResetAllBtn)
        {
            ResetAll();
            return;
        }
        else if (h.type == HitRegion::QualityPresetBtn)
        {
            const auto rect = h.rect;
            SelectQualityPreset(rect);
            return;
        }
        else if (h.type == HitRegion::ProfileSelectBtn)
        {
            const auto rect = h.rect;
            SelectProfileMenu(rect);
            return;
        }
        else if (h.type == HitRegion::ApplyBtn)
        {
            const auto hr = SaveSettings(m_base);
            m_error = SUCCEEDED(hr) ? L"Settings saved." : L"Could not save settings.";
            if (SUCCEEDED(hr))
            {
                m_saved = m_base;
                CountUnsaved();
            }
        }
        else if (h.pControl)
        {
            auto c = h.pControl;
            m_searchFocused = false;
            if (h.type == HitRegion::Toggle)
            {
                c->set(c->Value() ? 0 : 1);
                Changed();
            }
            else if (h.type == HitRegion::ResetValue)
            {
                ResetControl(*c);
                Changed();
            }
            else if (h.type == HitRegion::Increment || h.type == HitRegion::Decrement)
            {
                const int direction = h.type == HitRegion::Increment ? 1 : -1;
                const float value = AdjustedNumber(*c, direction);
                if (value != c->Value())
                {
                    m_stepControl = c;
                    m_stepDirection = direction;
                    m_stepStarted = GetTickCount64();
                    SetCapture(m_hwnd);
                    SetTimer(m_hwnd, 18, 350, nullptr);
                    c->set(value);
                    Changed();
                }
            }
            else if (h.type == HitRegion::Number && c->kind == ControlKind::Text)
            {
                // Edit exactly where the drawn text sits, so it does not jump.
                auto r = h.rect;
                r.left += 8;
                r.right -= 6;
                r.top += 4;
                r.bottom -= 4;
                BeginEdit(c, r);
            }
            else if (h.type == HitRegion::ShortcutClear)
            {
                if (ParameterOnly() && c->shortcut == ParameterShortcut)
                {
                    m_parameterHotkey = 0;
                    m_parameterHotkeyEdited = true;
                }
                else if (c->shortcut >= Shortcuts::Count)
                {
                    const size_t leaf = size_t(c->shortcut - Shortcuts::Count);
                    if (leaf < m_shortcutLeaves.size())
                        Shortcuts::AssignTarget(m_shortcutLeaves[leaf], 0);
                    ++ShortcutsPage::g_version; // counts in the groups
                }
                else
                    Shortcuts::Assign(Shortcuts::Action(c->shortcut), 0);
                InvalidateRect(m_hwnd, nullptr, FALSE);
            }
            else if (h.type == HitRegion::Shortcut)
            {
                if (capturing != c->shortcut)
                    StartShortcutCapture(c->shortcut);
            }
            else if (h.type == HitRegion::Number)
            {
                auto rect = h.rect;
                rect.left += 4;
                rect.right -= 4;
                rect.top += 4;
                rect.bottom -= 4;
                BeginEdit(c, rect);
            }
            else if (h.type == HitRegion::Slider)
            {
                m_pDraggingSlider = c;
                m_draggingTrackRect = h.trackRect;
                SetCapture(m_hwnd);
                OnMouseMove(x, y, MK_LBUTTON);
            }
            else if (h.type == HitRegion::Action)
            {
                if (c->action)
                    c->action(m_hwnd);
                if (!*alive)
                    return;
                Changed();
            }
            else if (h.type == HitRegion::DropdownHeader)
            {
                ChoicePopup popup;
                const auto choices = c->choices;
                for (size_t i = 0; i < choices.size(); ++i)
                {
                    popup.labels.push_back(choices[i].label);
                    popup.descriptions.push_back(choices[i].description);
                    if (int(c->Value()) == choices[i].value)
                        popup.selected = int(i);
                }
                RECT anchor = {int(h.rect.left * Scale()),
                               int(h.rect.top * Scale()),
                               int(h.rect.right * Scale()),
                               int(h.rect.bottom * Scale())};
                MapWindowPoints(m_hwnd, nullptr, reinterpret_cast<POINT*>(&anchor), 2);
                const int selected = popup.Show(m_hwnd, anchor, Scale());
                if (!*alive)
                    return;
                if (selected >= 0)
                {
                    c->set(float(choices[selected].value));
                    Changed();
                }
            }
        }
        InvalidateRect(m_hwnd, nullptr, FALSE);
        return;
    }
    m_searchFocused = false;
}

void Direct2DHostWindow::OnMouseMove(float x, float y, WPARAM flags)
{
    if (m_shaderColumnDrag >= 0)
    {
        SetShaderDivider(m_shaderColumnDrag,x);
        SetCursor(LoadCursorW(nullptr,IDC_SIZEWE)); return;
    }
    if (ShaderDivider(x,y) >= 0) { SetCursor(LoadCursorW(nullptr,IDC_SIZEWE)); return; }
    if (m_popupOpacityDrag) { PopupOpacityAt(x); return; }
    TRACKMOUSEEVENT tracking = {sizeof(tracking), TME_LEAVE, m_hwnd, 0};
    TrackMouseEvent(&tracking);
    HoverShaderTooltip(x,y,flags);
    if (!m_deleteTab.empty())
    {
        m_dialogMouse = D2D1::Point2F(x, y);
        InvalidateRect(m_hwnd, nullptr, FALSE);
        return;
    }
    int hovered = -1;
    if (m_navigationOpen && m_navigationProgress >= 1.f)
    {
        for (const auto& hit : m_hitRegions)
            if (hit.type == HitRegion::NavItem && x >= hit.rect.left && x <= hit.rect.right && y >= hit.rect.top &&
                y <= hit.rect.bottom)
                hovered = hit.pageIndex;
    }
    else if (!m_shaderOnly && !m_navigationOpen && x >= 9 && x <= 51 && y >= 62)
    {
        const int index = int((y - 62) / 36);
        if (index < int(m_pages.size()) && y < 62 + index * 36 + 32)
            hovered = index;
    }
    int tab = -1;
    bool slider = false;
    D2D1_RECT_F interactive = {};
    for (const auto& hit : m_hitRegions)
        if (x >= hit.rect.left && x <= hit.rect.right && y >= hit.rect.top && y <= hit.rect.bottom &&
            hit.type != HitRegion::Scrollbar && hit.type != HitRegion::NavItem && hit.type != HitRegion::SearchBox &&
            hit.type != HitRegion::TabClose && hit.type != HitRegion::PopupDrag)
        {
            if (hit.type == HitRegion::CardTab)
                tab = hit.pageIndex;
            interactive = hit.rect;
            if (hit.type == HitRegion::Slider && hit.pControl)
            {
                const float center = hit.trackRect.left + SliderFraction(*hit.pControl, hit.pControl->Value()) *
                                                              (hit.trackRect.right - hit.trackRect.left);
                const float middle = (hit.trackRect.top + hit.trackRect.bottom) / 2;
                if (std::abs(x - center) <= 12.f && std::abs(y - middle) <= 12.f)
                {
                    interactive = D2D1::RectF(center - 9, middle - 9, center + 9, middle + 9);
                    slider = true;
                }
                else
                    interactive = {};
            }
            break;
        }
    Hover(hovered, tab, interactive, slider);

    if (m_scrollDrag && (flags & MK_LBUTTON))
    {
        float thumb = m_scrollThumb.bottom - m_scrollThumb.top;
        float travel = m_scrollTrack.bottom - m_scrollTrack.top - thumb;
        float f = travel > 0 ? std::clamp((y - m_scrollTrack.top - m_scrollGrab) / travel, 0.f, 1.f) : 0;
        EndEdit();
        if (m_scrollDrag == -2)
            m_shaderOffset = int(std::round(f * std::max(0, int(FilteredShaders().size()) - m_visibleShaderRows)));
        else
            m_scrollY = f * m_maxScrollY;
        InvalidateRect(m_hwnd, nullptr, FALSE);
        return;
    }
    if (m_pDraggingSlider && (flags & MK_LBUTTON))
    {
        auto c = m_pDraggingSlider;
        float fraction = std::clamp(
            (x - m_draggingTrackRect.left) / (m_draggingTrackRect.right - m_draggingTrackRect.left), 0.f, 1.f);
        float value = SliderValue(*c, fraction);
        if (c->stepVal > 0)
            value = std::round(value / c->stepVal) * c->stepVal;
        c->set(std::clamp(value, c->minVal, c->maxVal));
        Changed();
    }
}

void Direct2DHostWindow::OnLButtonUp(float x, float y)
{
    if (m_shaderColumnDrag >= 0) { SaveShaderWidths(); m_shaderColumnDrag = -1; if (GetCapture() == m_hwnd) ReleaseCapture(); return; }
    if (m_popupOpacityDrag) { m_popupOpacityDrag=false; if(GetCapture()==m_hwnd) ReleaseCapture(); return; }
    if (m_stepControl)
    {
        StopNumberRepeat();
        if (GetCapture() == m_hwnd)
            ReleaseCapture();
    }
    if (m_scrollDrag)
    {
        m_scrollDrag = 0;
        ReleaseCapture();
    }
    if (m_pDraggingSlider)
    {
        m_pDraggingSlider = nullptr;
        ReleaseCapture();
        InvalidateRect(m_hwnd, nullptr, FALSE);
    }
}

void Direct2DHostWindow::OnMouseWheel(short delta, float x, float y)
{
    HideShaderTooltip();
    if (!m_deleteTab.empty())
        return;
    if (m_shaderList.right > m_shaderList.left && x >= m_shaderList.left && x <= m_shaderList.right &&
        y >= m_shaderList.top && y <= m_shaderList.bottom)
    {
        const int offset =
            std::clamp(m_shaderOffset - int(delta / 120) * 3, 0, std::max(0, int(FilteredShaders().size()) - m_visibleShaderRows));
        if (offset != m_shaderOffset)
        {
            m_shaderOffset = offset;
            InvalidateRect(m_hwnd, nullptr, FALSE);
            return;
        }
        // Let the page scroll when the list reaches its boundary.
    }
    EndEdit();
    m_scrollY = std::clamp(m_scrollY - static_cast<float>(delta) * 0.45f, 0.0f, m_maxScrollY);
    RehoverAfterScroll();
}

// The hover highlight is kept in window coordinates. After the content moved,
// draw it at the new scroll position and highlight what is now under the
// mouse, instead of leaving the old highlight where the control used to be.
void Direct2DHostWindow::RehoverAfterScroll()
{
    m_hoverRect = m_previousHoverRect = m_pressRect = {};
    m_hoverTab = -1;
    InvalidateRect(m_hwnd, nullptr, FALSE);
    UpdateWindow(m_hwnd); // rebuilds the hit regions
    POINT cursor = {};
    RECT client = {};
    if (GetCursorPos(&cursor) && ScreenToClient(m_hwnd, &cursor) && GetClientRect(m_hwnd, &client) &&
        PtInRect(&client, cursor))
        OnMouseMove(float(cursor.x) / Scale(), float(cursor.y) / Scale(), 0);
}

void Direct2DHostWindow::OnChar(wchar_t ch)
{
    if (!m_searchFocused)
        return;
    if (ch == VK_BACK)
    {
        if (!m_searchQuery.empty())
            m_searchQuery.pop_back();
    }
    else if (ch >= 32)
    {
        m_searchQuery.push_back(ch);
    }
    m_scrollY = 0;
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

// While a key field waits, key presses for this window are taken before the
// player's accelerators (Ctrl+O would open a file) and reach OnShortcutKey.
LRESULT CALLBACK Direct2DHostWindow::CaptureProc(int code, WPARAM w, LPARAM l)
{
    auto& message = *reinterpret_cast<MSG*>(l);
    if (code >= 0 && w == PM_REMOVE && s_captureWindow &&
        (message.message == WM_KEYDOWN || message.message == WM_SYSKEYDOWN) &&
        GetAncestor(message.hwnd, GA_ROOT) == GetAncestor(s_captureWindow, GA_ROOT))
    {
        const LPARAM modifiers = ((GetKeyState(VK_CONTROL) & 0x8000) ? 1 : 0) |
                                 ((GetKeyState(VK_MENU) & 0x8000) ? 2 : 0) | ((GetKeyState(VK_SHIFT) & 0x8000) ? 4 : 0);
        PostMessageW(s_captureWindow, CaptureKeyMessage, message.wParam, modifiers);
        message.message = WM_NULL;
        message.wParam = message.lParam = 0;
    }
    return CallNextHookEx(nullptr, code, w, l);
}

void Direct2DHostWindow::StartShortcutCapture(int action)
{
    StopShortcutCapture();
    const bool parameter = ParameterOnly() && action == ParameterShortcut;
    if (action < 0 || (!parameter && action >= Shortcuts::Count + int(m_shortcutLeaves.size())))
        return;
    if (parameter) m_captureTarget = ParameterTarget();
    else if (action >= Shortcuts::Count) m_captureTarget = m_shortcutLeaves[size_t(action - Shortcuts::Count)];
    HMODULE module = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&CaptureProc),
                       &module);
    m_captureHook = SetWindowsHookExW(WH_GETMESSAGE, CaptureProc, module, GetCurrentThreadId());
    if (!m_captureHook)
        return;
    s_captureWindow = m_hwnd;
    m_shortcutCapture = action;
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

void Direct2DHostWindow::StopShortcutCapture()
{
    if (m_captureHook)
        UnhookWindowsHookEx(m_captureHook);
    m_captureHook = nullptr;
    if (s_captureWindow == m_hwnd)
        s_captureWindow = nullptr;
    if (m_shortcutCapture >= 0 && m_hwnd)
        InvalidateRect(m_hwnd, nullptr, FALSE);
    m_shortcutCapture = -1;
}

// A key name as Windows shows it in the menu language ("Strg" in German);
// English, and keys without a translation, keep their own name.
static std::wstring KeyText(const std::wstring& name)
{
    const auto id = L"Key name: " + name;
    const auto text = Tr(id);
    return text == id ? name : text;
}

// The name of a fixed action or custom entry, for messages.
static std::wstring ShortcutName(int index)
{
    if (index < Shortcuts::Count)
        return Tr(Shortcuts::Actions[index].name);
    const auto list = Shortcuts::LoadCustom();
    const size_t custom = size_t(index - Shortcuts::Count);
    return custom < list.size() ? ShortcutsPage::CustomLabel(list[custom]) : std::wstring();
}

bool Direct2DHostWindow::CommitParameterHotkey()
{
    if (!ParameterOnly() || !m_parameterHotkeyEdited) return true;
    const auto target = ParameterTarget();
    const int other = Shortcuts::AssignTarget(target, m_parameterHotkey);
    if (other >= 0)
    {
        wchar_t text[256];
        swprintf_s(text, Tr(L"%s is already used by \"%s\".").c_str(),
                   Shortcuts::Format(m_parameterHotkey, KeyText).c_str(), ShortcutName(other).c_str());
        ShowToast(text);
        return false;
    }
    if (Shortcuts::CustomCombo(target) != m_parameterHotkey)
    {
        ShowToast(Tr(L"Could not save hotkey."));
        return false;
    }
    m_parameterHotkeyEdited = false;
    ++ShortcutsPage::g_version;
    return true;
}

void Direct2DHostWindow::OnShortcutKey(UINT key, bool control, bool alt, bool shift)
{
    const int action = m_shortcutCapture;
    if (action < 0 || Shortcuts::ModifierKey(key))
        return; // wait for the key that goes with the modifiers
    if (key == VK_ESCAPE && !control && !alt && !shift)
    {
        StopShortcutCapture();
        return;
    }
    const DWORD combo = (key == VK_DELETE || key == VK_BACK) && !control && !alt && !shift
                            ? 0
                            : Shortcuts::Combo(key, control, alt, shift);
    const bool parameter = ParameterOnly() && action == ParameterShortcut;
    const int other = parameter ? Shortcuts::TargetConflict(m_captureTarget, combo)
                      : action < Shortcuts::Count ? Shortcuts::Assign(Shortcuts::Action(action), combo)
                                                : Shortcuts::AssignTarget(m_captureTarget, combo);
    if (other < 0)
    {
        if (parameter) { m_parameterHotkey = combo; m_parameterHotkeyEdited = true; }
        else ++ShortcutsPage::g_version;
    }
    if (other < 0 && !combo)
    {
        // Removed: keep waiting, so new keys can follow right away.
        InvalidateRect(m_hwnd, nullptr, FALSE);
        return;
    }
    else if (other >= 0)
    {
        // Keep waiting: another combination can be pressed right away.
        wchar_t text[256];
        swprintf_s(text,
                   Tr(L"%s is already used by \"%s\".").c_str(),
                   Shortcuts::Format(combo, KeyText).c_str(),
                   ShortcutName(other).c_str());
        ShowToast(text);
        return;
    }
    StopShortcutCapture();
}

void Direct2DHostWindow::OnKeyDown(WPARAM key)
{
    if (!m_deleteTab.empty())
    {
        if (key == VK_ESCAPE || key == VK_RETURN)
            CloseDeleteDialog(key == VK_RETURN);
        return;
    }
    if (key == VK_ESCAPE && m_navigationOpen)
    {
        EndEdit();
        SetNavigationOpen(false);
        InvalidateRect(m_hwnd, nullptr, FALSE);
        return;
    }
    if (!ParameterOnly() && key == 'F' && (GetKeyState(VK_CONTROL) & 0x8000))
    {
        if (m_shaderOnly)
        {
            for (const auto& hit : m_hitRegions)
                if (hit.type == HitRegion::ShaderSearch)
                {
                    const auto r=hit.rect;
                    OnLButtonDown((r.left+r.right)/2,(r.top+r.bottom)/2);
                    return;
                }
            return;
        }
        SetNavigationOpen(false);
        m_searchFocused = true;
        BeginEdit(nullptr, SearchEditRect(m_searchBox));
        return;
    }
    if (m_shaderList.right > m_shaderList.left && !m_navigationOpen && m_keyboardIndex < 0 && (key == VK_UP || key == VK_DOWN || key == VK_RETURN || key == VK_SPACE || key == VK_HOME || key == VK_END || key == VK_PRIOR || key == VK_NEXT))
    {
        const auto ids = FilteredShaders();
        if (ids.empty()) return;
        const auto it = std::find(ids.begin(), ids.end(), m_selectedShader);
        int pos = it == ids.end() ? -1 : int(it - ids.begin());
        if (key == VK_RETURN || key == VK_SPACE)
        {
            if (pos >= 0 && ShaderCatalog[m_selectedShader].usable) { auto& shader = m_pSettings->userShaders.shaders[m_selectedShader]; shader.enabled = !shader.enabled; Changed(); }
            return;
        }
        pos = key == VK_HOME ? 0 : key == VK_END ? int(ids.size())-1 : pos < 0 ? 0 : std::clamp(pos + (key == VK_UP ? -1 : key == VK_DOWN ? 1 : key == VK_PRIOR ? -m_visibleShaderRows : m_visibleShaderRows),0,int(ids.size())-1);
        m_selectedShader = ids[pos];
        m_shaderOffset = std::clamp(m_shaderOffset, std::max(0,pos-m_visibleShaderRows+1),pos);
        InvalidateRect(m_hwnd,nullptr,FALSE); return;
    }
    if (key == VK_NEXT || key == VK_PRIOR || key == VK_HOME || key == VK_END)
    {
        EndEdit();
        if (m_shaderList.right > m_shaderList.left)
        {
            const int limit = std::max(0, int(FilteredShaders().size()) - m_visibleShaderRows);
            m_shaderOffset = key == VK_HOME ? 0 : key == VK_END ? limit :
                std::clamp(m_shaderOffset + (key == VK_NEXT ? 1 : -1) * m_visibleShaderRows, 0, limit);
            RehoverAfterScroll();
            return;
        }
        m_scrollY = key == VK_HOME ? 0
                    : key == VK_END
                        ? m_maxScrollY
                        : std::clamp(m_scrollY + (key == VK_NEXT ? 1 : -1) * m_pRenderTarget->GetSize().height * .8f,
                                     0.f,
                                     m_maxScrollY);
        RehoverAfterScroll();
        return;
    }
    if (key == VK_TAB && !m_hitRegions.empty())
    {
        const int n = int(m_hitRegions.size());
        do {
            m_keyboardIndex = (m_keyboardIndex + ((GetKeyState(VK_SHIFT) & 0x8000) ? n - 1 : 1) + n) % n;
        } while (m_hitRegions[m_keyboardIndex].type == HitRegion::PopupDrag);
        InvalidateRect(m_hwnd, nullptr, FALSE);
        return;
    }
    if (m_keyboardIndex >= 0 && m_keyboardIndex < int(m_hitRegions.size()))
    {
        const auto h = m_hitRegions[m_keyboardIndex];
        if (key == VK_SPACE || key == VK_RETURN)
        {
            const auto alive = m_alive;
            OnLButtonDown((h.rect.left + h.rect.right) / 2, (h.rect.top + h.rect.bottom) / 2);
            if (*alive)
                OnLButtonUp(0, 0);
            return;
        }
        if ((key == VK_UP || key == VK_DOWN) && h.pControl &&
            (h.pControl->kind == ControlKind::SliderInt || h.pControl->kind == ControlKind::SliderFloat))
        {
            auto c = h.pControl;
            c->set(AdjustedNumber(*c, key == VK_UP ? 1 : -1));
            Changed();
            return;
        }
    }
    if (key == VK_ESCAPE)
    {
        if (m_searchFocused)
        {
            m_searchFocused = false;
            m_searchQuery.clear();
            InvalidateRect(m_hwnd, nullptr, FALSE);
        }
    }
}

LRESULT CALLBACK Direct2DHostWindow::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    Direct2DHostWindow* pThis = reinterpret_cast<Direct2DHostWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));

    switch (msg)
    {
    case WM_GETDLGCODE:
        return DLGC_WANTTAB | DLGC_WANTARROWS | DLGC_WANTCHARS;
    case WM_NCCREATE:
    {
        CREATESTRUCTW* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        static_cast<Direct2DHostWindow*>(cs->lpCreateParams)->m_hwnd = hwnd;
        SetTimer(hwnd, 23, 250, nullptr);
        return TRUE;
    }
    case WM_APP + 301:
        if (pThis && pThis->m_pending)
            pThis->Preview();
        return 0;
    case WM_DISPLAYCHANGE:
        if (pThis && pThis->m_displayProfiles)
        {
            EnsureDisplayProfiles(DisplayProfiles::Connected(), LoadSettings());
            pThis->m_devices = DisplayProfiles::All();
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    case WM_COMMAND:
        if (pThis && LOWORD(wParam) == 7001 && HIWORD(wParam) == EN_CHANGE)
            pThis->EditChanged();
        return 0;
    case WM_CTLCOLOREDIT:
        if (pThis)
        {
            const auto palette = CurrentMenuPalette();
            SetTextColor(reinterpret_cast<HDC>(wParam), MenuColorRef(palette.textMain));
            SetBkColor(reinterpret_cast<HDC>(wParam), MenuColorRef(palette.input));
            return reinterpret_cast<LRESULT>(pThis->m_editBrush);
        }
        break;
    case WM_CAPTURECHANGED:
        if (pThis)
        {
            pThis->StopNumberRepeat();
            pThis->m_pDraggingSlider = nullptr;
            pThis->m_popupOpacityDrag = false;
            pThis->m_shaderColumnDrag = -1;
            pThis->m_scrollDrag = 0;
        }
        return 0;
    case WM_DPICHANGED_AFTERPARENT:
        if (pThis)
        {
            pThis->EndEdit();
            pThis->DiscardDeviceResources();
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    case WM_PAINT:
    {
        PAINTSTRUCT ps;
        BeginPaint(hwnd, &ps);
        if (pThis)
            pThis->Render();
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_SIZE:
    {
        if (pThis && pThis->m_pRenderTarget)
        {
            RECT rc;
            GetClientRect(hwnd, &rc);
            D2D1_SIZE_U size = D2D1::SizeU(rc.right - rc.left, rc.bottom - rc.top);
            const auto previous = pThis->m_pRenderTarget->GetPixelSize();
            if (!size.width || !size.height || (previous.width == size.width && previous.height == size.height))
                return 0;
            pThis->EndEdit();
            // Layouts measured for the old width are of no further use; while
            // the window is dragged larger they would only pile up.
            pThis->m_layouts.clear();
            if (FAILED(pThis->m_pRenderTarget->Resize(size)))
                pThis->DiscardDeviceResources();
            // Resize discards the back buffer; paint it before the frame can
            // present the newly exposed area with stale or empty contents.
            InvalidateRect(hwnd, nullptr, FALSE);
            UpdateWindow(hwnd);
        }
        return 0;
    }
    case WM_LBUTTONDOWN:
    {
        if (pThis)
            pThis->OnLButtonDown(float(GET_X_LPARAM(lParam)) / pThis->Scale(),
                                 float(GET_Y_LPARAM(lParam)) / pThis->Scale());
        return 0;
    }
    case WM_RBUTTONUP:
        if (pThis)
        {
            const float x = float(GET_X_LPARAM(lParam)) / pThis->Scale(), y = float(GET_Y_LPARAM(lParam)) / pThis->Scale();
            for (const auto& h : pThis->m_hitRegions)
                if (h.type == HitRegion::ShaderItem && x >= h.rect.left && x <= h.rect.right && y >= h.rect.top && y <= h.rect.bottom)
                {
                    const int id = h.pageIndex;
                    pThis->HideShaderTooltip();
                    const auto alive=pThis->m_alive;
                    const std::string file=ShaderCatalog[id].file;
                    POINT p={GET_X_LPARAM(lParam),GET_Y_LPARAM(lParam)}; ClientToScreen(hwnd,&p);
                    RECT anchor={p.x,p.y,p.x+1,p.y+1};
                    ChoicePopup menu;
                    menu.labels={L"Show Customizable Options",L"Edit Shader Information",L"Open File Location",L"Search Online",L"Search GitHub",L"Copy Shader Filename",L"Assign / Edit Hotkey"};
                    menu.externalWindowRow=0;
                    const int cmd=menu.Show(hwnd,anchor,pThis->Scale());
                    if(!*alive) return 0;
                    if(cmd==0)
                    {
                        pThis->m_selectedShader=id;
                        InvalidateRect(hwnd,nullptr,FALSE);
                        pThis->OpenShaderParameters(id);
                    }
                    else if(cmd==1) pThis->EditShaderMetadata(id);
                    else if(cmd==2)
                    {
                        const auto& info = ShaderCatalog[id];
                        const auto path = info.parts && !info.parts->empty() ? std::filesystem::path(info.parts->front()) : CustomShaders::Folder().parent_path() / L"PlayKit" / CustomShaders::Wide(file);
                        if (info.parts && info.parts->size() > 1)
                            ShellExecuteW(hwnd,L"open",path.parent_path().c_str(),nullptr,nullptr,SW_SHOWNORMAL);
                        else { const auto args = L"/select,\"" + path.wstring() + L"\""; ShellExecuteW(hwnd,L"open",L"explorer.exe",args.c_str(),nullptr,SW_SHOWNORMAL); }
                    }
                    else if(cmd==3||cmd==4) SearchShaderFile(hwnd,file,cmd==4);
                    else if(cmd==5) CopyShaderFile(hwnd,file);
                    else if(cmd==6 && ShaderCatalog[id].usable)
                    {
                        pThis->m_shortcutLeaves.push_back(ShaderHotkeyTarget(id));
                        pThis->StartShortcutCapture(Shortcuts::Count + int(pThis->m_shortcutLeaves.size())-1);
                        pThis->m_shortcutLeaves.pop_back();
                        pThis->ShowToast(L"Press shortcut keys; Delete clears, Escape cancels.");
                    }
                    break;
                }
        }
        return 0;
    case WM_LBUTTONDBLCLK:
    {
        if (pThis)
        {
            // A double-click on "+" creates one profile, not two or a rename.
            if (!pThis->m_deleteTab.empty() || GetTickCount64() - pThis->m_profileCreated <= GetDoubleClickTime())
                return 0;
            float x = float(GET_X_LPARAM(lParam)) / pThis->Scale(), y = float(GET_Y_LPARAM(lParam)) / pThis->Scale();
            if (const int divider = pThis->ShaderDivider(x,y); divider >= 0)
            {
                pThis->SetShaderDivider(divider,(divider==0?pThis->m_shaderHeader.left+ShaderStarWidth:pThis->m_shaderDividers[divider-1])+pThis->m_shaderFitWidths[divider]);
                pThis->SaveShaderWidths();
                InvalidateRect(hwnd,nullptr,FALSE); return 0;
            }
            bool toggled = false;
            for (const auto& h : pThis->m_hitRegions)
                if ((h.type == HitRegion::ShaderOptions || h.type == HitRegion::ShaderFavorite) && x >= h.rect.left && x <= h.rect.right &&
                    y >= h.rect.top && y <= h.rect.bottom)
                    return 0;
            for (const auto& h : pThis->m_hitRegions)
                if (h.type == HitRegion::ShaderItem && x >= h.rect.left && x <= h.rect.right && y >= h.rect.top &&
                    y <= h.rect.bottom)
                {
                    auto& shader = pThis->m_pSettings->userShaders.shaders[h.pageIndex];
                    if (ShaderCatalog[h.pageIndex].usable)
                        shader.enabled = !shader.enabled;
                    pThis->Changed();
                    toggled = true;
                    break;
                }
            // A profile tab is renamed in place; its close mark keeps its clicks.
            const auto& active = pThis->m_pages[size_t(pThis->m_activePage)];
            const auto inside = [&](const HitRegion& h)
            { return x >= h.rect.left && x <= h.rect.right && y >= h.rect.top && y <= h.rect.bottom; };
            const bool onClose =
                std::any_of(pThis->m_hitRegions.begin(),
                            pThis->m_hitRegions.end(),
                            [&](const HitRegion& h) { return h.type == HitRegion::TabClose && inside(h); });
            for (const auto& h : pThis->m_hitRegions)
                if (!toggled && !onClose && h.type == HitRegion::CardTab && active.name == L"Profiles" && inside(h))
                {
                    const auto tabs = CardTabs(active);
                    if (size_t(h.pageIndex) < tabs.size() && tabs[size_t(h.pageIndex)] != ProfilePage::NewTab &&
                        tabs[size_t(h.pageIndex)] != ProfilePage::DefaultTab)
                    {
                        // The field takes the label's place inside the tab.
                        pThis->m_tabRename = ProfilePage::RenameControl(tabs[size_t(h.pageIndex)]);
                        pThis->m_hoverRect = pThis->m_previousHoverRect = pThis->m_pressRect = {};
                        pThis->BeginEdit(
                            &pThis->m_tabRename,
                            D2D1::RectF(
                                h.rect.left + 12.f, h.rect.top + 6.f, h.rect.right - 30.f, h.rect.bottom - 6.f));
                        toggled = true;
                    }
                    break;
                }
            // Elsewhere a quick second click is an ordinary click (e.g. the menu button).
            if (!toggled)
                pThis->OnLButtonDown(x, y);
        }
        return 0;
    }
    case WM_TIMER:
        if (pThis && wParam == 23)
        {
            if (pThis->m_shortcutsVersion != ShortcutsPage::g_version)
                InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        if (pThis && wParam == 22) { pThis->RefreshShaderTest(); return 0; }
        if (pThis && wParam == 21) { pThis->ShowShaderTooltip(); return 0; }
        if (pThis && wParam == 18)
        {
            auto control = pThis->m_stepControl;
            if (!control || !control->Enabled() || GetCapture() != hwnd)
            {
                pThis->StopNumberRepeat();
                return 0;
            }
            const auto held = GetTickCount64() - pThis->m_stepStarted;
            const int multiplier = held >= 4500 ? 1000 : held >= 3000 ? 100 : held >= 1500 ? 10 : 1;
            const float value = AdjustedNumber(*control, pThis->m_stepDirection, multiplier);
            if (value == control->Value())
            {
                pThis->StopNumberRepeat();
                ReleaseCapture();
                return 0;
            }
            SetTimer(hwnd, 18, 75, nullptr);
            control->set(value);
            pThis->Changed();
            return 0;
        }
        if (pThis && wParam == 17)
        {
            pThis->Animate();
            return 0;
        }
        if (pThis && wParam == 20)
        {
            KillTimer(hwnd, 20);
            pThis->m_toast.clear();
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        if (pThis && wParam == 19)
        {
            if (pThis->m_measurement && pThis->m_measurement->done)
                pThis->FinishMeasurement();
            else
                InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        break;
    case WM_MOUSELEAVE:
        if (pThis) { pThis->HideShaderTooltip(); pThis->Hover(-1); }
        return 0;
    case WM_MOUSEMOVE:
    {
        if (pThis)
            pThis->OnMouseMove(
                float(GET_X_LPARAM(lParam)) / pThis->Scale(), float(GET_Y_LPARAM(lParam)) / pThis->Scale(), wParam);
        return 0;
    }
    case WM_LBUTTONUP:
    {
        if (pThis)
            pThis->OnLButtonUp(float(GET_X_LPARAM(lParam)) / pThis->Scale(),
                               float(GET_Y_LPARAM(lParam)) / pThis->Scale());
        return 0;
    }
    case WM_MOUSEWHEEL:
    {
        if (pThis)
        {
            POINT pt = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            ScreenToClient(hwnd, &pt);
            pThis->OnMouseWheel(
                GET_WHEEL_DELTA_WPARAM(wParam), float(pt.x) / pThis->Scale(), float(pt.y) / pThis->Scale());
        }
        return 0;
    }
    case WM_CHAR:
    {
        if (pThis)
            pThis->OnChar(static_cast<wchar_t>(wParam));
        return 0;
    }
    case WM_KEYDOWN:
    {
        if (pThis)
            pThis->OnKeyDown(wParam);
        return 0;
    }
    case WM_SETFOCUS:
    {
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    case Direct2DHostWindow::CaptureKeyMessage:
    {
        if (pThis)
            pThis->OnShortcutKey(UINT(wParam), lParam & 1, lParam & 2, lParam & 4);
        return 0;
    }
    case WM_KILLFOCUS:
    {
        if (pThis)
        {
            pThis->StopShortcutCapture();
            pThis->StopNumberRepeat();
            pThis->m_searchFocused = false;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_ERASEBKGND:
        return 1; // Prevent flicker
    case WM_NCDESTROY:
    {
        if (pThis)
        {
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            delete pThis;
        }
        return 0;
    }
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

HWND Direct2DSettingsHost::Create(HWND parent,
                                  const RECT& bounds,
                                  PlaceboSettings* settings,
                                  bool standalone,
                                  std::function<HRESULT(const PlaceboSettings&)> preview,
                                  bool displayProfiles,
                                  IShaderComparison* comparison,
                                  bool shaderOnly,
                                  std::function<HRESULT(BOOL*)> readBypass,
                                  std::function<HRESULT(BOOL)> writeBypass)
{
    LoadMenuAppearance();
    LoadMenuLanguage();
    HMODULE hInstance = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&Direct2DSettingsHost::Create),
                       &hInstance);

    WNDCLASSEXW wc = {sizeof(wc)};
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = Direct2DHostWindow::WndProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = L"FrankyDirect2DSettingsHost";
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    RegisterClassExW(&wc);

    int w = bounds.right - bounds.left;
    int h = bounds.bottom - bounds.top;

    Direct2DHostWindow* pHost = new Direct2DHostWindow(nullptr, settings, standalone, shaderOnly);

    pHost->m_preview = std::move(preview);
    if (!shaderOnly) pHost->m_ownedComparison = comparison;
    pHost->m_readBypass = std::move(readBypass);
    pHost->m_writeBypass = std::move(writeBypass);
    if (comparison) {
        pHost->m_readBypass = [comparison](BOOL* out) { return comparison->GetShaderBypass(out); };
        pHost->m_writeBypass = [comparison](BOOL value) { return comparison->SetShaderBypass(value); };
    }
    pHost->m_displayProfiles = displayProfiles;
    if (displayProfiles)
        pHost->m_devices = DisplayProfiles::All();

    DWORD style = WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_CLIPSIBLINGS | WS_TABSTOP;
    if (standalone)
        style = WS_CHILD | WS_VISIBLE;

    HWND hwnd = CreateWindowExW(
        0, L"FrankyDirect2DSettingsHost", L"", style, bounds.left, bounds.top, w, h, parent, nullptr, hInstance, pHost);

    if (hwnd)
    {
        pHost->m_hwnd = hwnd;
        if(pHost->HasComparison()) { pHost->RefreshShaderTest(); SetTimer(hwnd,22,200,nullptr); }
    }

    return hwnd;
}

void Direct2DSettingsHost::Destroy(HWND hwnd)
{
    if (hwnd && IsWindow(hwnd))
    {
        auto instance = reinterpret_cast<HINSTANCE>(GetWindowLongPtrW(hwnd, GWLP_HINSTANCE));
        DestroyWindow(hwnd);
        UnregisterClassW(L"FrankyDirect2DSettingsHost", instance);
    }
}

void Direct2DSettingsHost::Resize(HWND hwnd, const RECT& bounds)
{
    if (hwnd && IsWindow(hwnd))
    {
        SetWindowPos(hwnd,
                     nullptr,
                     bounds.left,
                     bounds.top,
                     bounds.right - bounds.left,
                     bounds.bottom - bounds.top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

void Direct2DHostWindow::RefreshShaders(const PlaceboSettings& next)
{
    if (!m_shaderOnly || ParameterOnly() || m_pending || m_edit || GetCapture()==m_hwnd) return;
    const auto playing = ContentProfiles::PlayingProfile();
    const auto selection = playing.empty() ? ContentProfiles::DefaultName : playing;
    auto view = next;
    const auto profiles = ContentProfiles::Load();
    if (const auto* profile = ContentProfiles::Find(profiles, selection))
        view = ContentProfiles::Apply(next,*profile);
    if (selection == m_selection && !memcmp(&view.userShaders,&m_applied.userShaders,sizeof(view.userShaders)))
    {
        m_base = next;
        return;
    }
    m_base = next;
    m_selection = selection;
    LoadEditTarget();
}

void Direct2DSettingsHost::RefreshShaders(HWND hwnd, const PlaceboSettings& settings)
{
    if (hwnd)
        if (auto* host = reinterpret_cast<Direct2DHostWindow*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA)))
            host->RefreshShaders(settings);
}

void Direct2DSettingsHost::Save(HWND hwnd, PlaceboSettings* outSettings)
{
    if (!hwnd || !outSettings)
        return;
    Direct2DHostWindow* pThis = reinterpret_cast<Direct2DHostWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (pThis)
        *outSettings = pThis->m_base;
}

std::vector<std::pair<std::wstring, std::wstring>> Direct2DSettingsHost::TranslatableTexts()
{
    std::vector<std::pair<std::wstring, std::wstring>> out;
    auto add = [&](const std::wstring& text, const std::wstring& note)
    {
        // Technical names (filter ids such as ewa_lanczos) and plain numbers stay as they are.
        const bool technical =
            std::all_of(text.begin(),
                        text.end(),
                        [](wchar_t c) { return iswlower(c) || iswdigit(c) || c == L'_' || c == L'.' || c == L'-'; });
        if (!text.empty() && !technical && std::any_of(text.begin(), text.end(), iswalpha))
            out.emplace_back(text, note);
    };
    PlaceboSettings draft;
    ProfilePage::g_template = true; // no user profiles or folders in the template
    const auto pages = PreviewPages(draft);
    ProfilePage::g_template = false;
    for (const auto& page : pages)
    {
        add(page.name, L"Category");
        add(page.title, L"Category heading");
        add(page.subtitle, L"Category description");
        for (const auto& tab : CardTabs(page))
            add(tab, L"Tab (" + page.name + L")");
        for (const auto& card : page.cards)
        {
            const auto where = page.name + L" > " + card.title;
            add(card.title, L"Section heading (" + page.name + L")");
            add(card.subtitle, L"Section description (" + where + L")");
            for (const auto& c : card.controls)
            {
                add(c.name, L"Setting name (" + where + L")");
                add(c.desc, L"Setting description (" + where + L" > " + c.name + L")");
                add(c.placeholder, L"Input hint (" + where + L" > " + c.name + L")");
                add(c.invalidText, L"Input error (" + where + L" > " + c.name + L")");
                add(c.actionLabel, L"Button (" + where + L" > " + c.name + L")");
                for (const auto& choice : c.choices)
                {
                    add(choice.label, L"Choice (" + where + L" > " + c.name + L")");
                    add(choice.description, L"Choice description (" + where + L" > " + c.name + L")");
                }
            }
        }
    }
    for (const auto* text : MenuTexts)
        add(text,
            std::wstring_view(text).starts_with(L"Key name: ")
                ? L"Keyboard key: translate only the key's name, without \"Key name:\" (German \"Strg\" for Ctrl)"
                : L"Menu text; keep %d and %s placeholders");
    for (size_t i = 0; i < std::size(QualityPresetNames); ++i)
    {
        add(QualityPresetNames[i], L"Quality preset (header)");
        add(QualityPresetDescriptions[i], L"Quality preset description (header)");
    }
    return out;
}
