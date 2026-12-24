#include "overlay.hpp"
#include "runtime.hpp"
#include "version.hpp"
#include <gdiplus.h>
#include <malloc.h>
#include <windowsx.h>
#include <shellapi.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <cwchar>
#include <cwctype>
#include <string>
#include <vector>

namespace au {

namespace {

constexpr wchar_t kMenuClass[] = L"AuCheatMenuWnd";
constexpr int kWinW = 728;
constexpr int kWinH = 540;
constexpr int kQuickW = 300;
constexpr int kQuickH = 296;
constexpr UINT kTrayMsg = WM_APP + 77;
constexpr UINT kTrayId = 1;
constexpr DWORD kBootMs = 1400;
constexpr DWORD kAnimMs = 180;

using Gdiplus::Color;
using Gdiplus::Font;
using Gdiplus::Graphics;
using Gdiplus::GraphicsPath;
using Gdiplus::PointF;
using Gdiplus::RectF;
using Gdiplus::StringAlignment;
using Gdiplus::StringAlignmentCenter;
using Gdiplus::StringAlignmentFar;
using Gdiplus::StringAlignmentNear;

// --- Config bindings -------------------------------------------------------------

struct Toggle {
    const wchar_t* label;
    bool Config::* member;
};

const Toggle kMainToggles[] = {
    {L"Master Switch",          &Config::master},
    {L"Player Boxes",           &Config::boxes},
    {L"Player Names",           &Config::names},
    {L"Player Roles",           &Config::roles},
    {L"Distance Display",       &Config::distance},
    {L"Player Tracers",         &Config::tracers},
    {L"Dead Player Indicators", &Config::dead},
    {L"Box Fill",               &Config::fill},
    {L"Show Local Player",      &Config::showLocal},
    {L"Off-screen Arrows",      &Config::arrows},
    {L"Status HUD",             &Config::hud},
    {L"Label Plates",           &Config::plates},
    {L"Impostor Glow",          &Config::glow},
    {L"Player List",            &Config::playerList},
    {L"No Clip",                &Config::noclip},
    {L"Wall Visibility",        &Config::wallVisibility},
};
constexpr int kMainToggleCount = static_cast<int>(sizeof(kMainToggles) / sizeof(kMainToggles[0]));

const Toggle kVisualToggles[] = {
    {L"2D Boxes",               &Config::boxes},
    {L"3D Boxes",               &Config::box3d},
    {L"Corner Boxes",           &Config::cornerBoxes},
    {L"Skeleton Display",       &Config::skeleton},
    {L"Player Outlines",        &Config::outlines},
    {L"Adjustable Glow",        &Config::glow},
    {L"Health/Status Bars",     &Config::healthStatus},
    {L"Distance Labels",        &Config::distance},
    {L"Player Tracers",         &Config::tracers},
    {L"Custom Tracer Colors",   &Config::tracerCustomColor},
    {L"Off-screen Indicators",  &Config::arrows},
    {L"Screen Effects",         &Config::screenEffects},
    {L"FPS Counter",            &Config::fpsCounter},
    {L"Ping Counter",           &Config::pingCounter},
    {L"Player Names",           &Config::names},
    {L"Player Roles",           &Config::roles},
    {L"Dead Player Indicators", &Config::dead},
    {L"Player List",            &Config::playerList},
    {L"Wall Visibility",        &Config::wallVisibility},
};
constexpr int kVisualToggleCount = static_cast<int>(sizeof(kVisualToggles) / sizeof(kVisualToggles[0]));

const Toggle kPlayerToggles[] = {
    {L"Player Colors",          &Config::playerColors},
    {L"Player Status",          &Config::playerStatus},
    {L"Local Player Highlight", &Config::localHighlight},
    {L"Friend Markers",         &Config::friendMarkers},
    {L"Host Indicator",         &Config::hostIndicator},
};
constexpr int kPlayerToggleCount = static_cast<int>(sizeof(kPlayerToggles) / sizeof(kPlayerToggles[0]));

const Toggle kMarkerToggles[] = {
    {L"Player Count",           &Config::playerCount},
    {L"Lobby Information",      &Config::lobbyInfo},
    {L"Custom Player Labels",   &Config::customLabels},
};
constexpr int kMarkerToggleCount = static_cast<int>(sizeof(kMarkerToggles) / sizeof(kMarkerToggles[0]));

const Toggle kModeToggles[] = {
    {L"Live Match Dashboard",   &Config::dashboard},
    {L"Performance Monitor",    &Config::perfMonitor},
    {L"Debug Information",      &Config::debugInfo},
    {L"Auto Complete Tasks",    &Config::autoTasks},
};
constexpr int kModeToggleCount = static_cast<int>(sizeof(kModeToggles) / sizeof(kModeToggles[0]));

const Toggle kNotifyToggles[] = {
    {L"Event Notifications",    &Config::notifications},
    {L"Joins",                  &Config::notifyJoins},
    {L"Deaths",                 &Config::notifyDeaths},
    {L"Meetings",               &Config::notifyMeetings},
    {L"Roles",                  &Config::notifyRoles},
    {L"Tasks",                  &Config::notifyTasks},
};
constexpr int kNotifyToggleCount = static_cast<int>(sizeof(kNotifyToggles) / sizeof(kNotifyToggles[0]));

const Toggle kHostToggles[] = {
    {L"Host Indicator",         &Config::hostIndicator},
    {L"Lobby Information",      &Config::lobbyInfo},
    {L"Player Count",           &Config::playerCount},
    {L"Custom Player Labels",   &Config::customLabels},
    {L"Friend Markers",         &Config::friendMarkers},
};
constexpr int kHostToggleCount = static_cast<int>(sizeof(kHostToggles) / sizeof(kHostToggles[0]));

const Toggle kQuickToggles[] = {
    {L"Master Switch",          &Config::master},
    {L"Player Boxes",           &Config::boxes},
    {L"Player Names",           &Config::names},
    {L"Player Roles",           &Config::roles},
    {L"Player List",            &Config::playerList},
    {L"No Clip",                &Config::noclip},
};
constexpr int kQuickToggleCount = static_cast<int>(sizeof(kQuickToggles) / sizeof(kQuickToggles[0]));

struct Bind {
    const wchar_t* label;
    int Config::* member;
};
const Bind kKeyBinds[] = {
    {L"Menu Toggle",            &Config::menuKey},
    {L"Master Switch",          &Config::masterKey},
    {L"Panic Hide",             &Config::panicKey},
    {L"Quick Access Panel",     &Config::quickKey},
    {L"Quick Toggle",           &Config::quickToggleKey},
};
constexpr int kKeyBindCount = static_cast<int>(sizeof(kKeyBinds) / sizeof(kKeyBinds[0]));

// Settings rows (left card on the Settings tab).
enum SettingsRow {
    kRowSaveCfg = 0,
    kRowLoadCfg,
    kRowResetCfg,
    kRowProfiles,
    kRowKeybinds,
    kRowMenuPos,
    kRowMenuAnim,
    kRowStartupAnim,
    kRowLoadingScreen,
    kRowMinimize,
    kRowPanic,
    kRowPerfMode,
    kRowVersion,
    kRowDebug,
    kRowCount
};

struct Feature {
    const wchar_t* name;
    int tab;
};
const Feature kFeatures[] = {
    {L"Master Switch", 0}, {L"Quick Toggle", 0}, {L"Quick Access Panel", 0}, {L"Panic Hide", 0},
    {L"Maximum Distance Slider", 0}, {L"ORTHO Slider", 0}, {L"Feature Search", 0},
    {L"No Clip", 0}, {L"Wall Visibility", 0},
    {L"2D Boxes", 1}, {L"3D Boxes", 1}, {L"Corner Boxes", 1}, {L"Skeleton Display", 1},
    {L"Player Outlines", 1}, {L"Adjustable Glow", 1}, {L"Health/Status Indicators", 1},
    {L"Distance Labels", 1}, {L"Custom Tracer Styles", 1}, {L"Tracer Thickness", 1},
    {L"Tracer Colors", 1}, {L"Box Thickness", 1}, {L"Box Opacity", 1}, {L"Name Text Size", 1},
    {L"Off-screen Indicators", 1}, {L"Adjustable HUD Scale", 1}, {L"Camera Zoom", 1},
    {L"Screen Effects", 1}, {L"FPS Counter", 1}, {L"Ping Counter", 1},
    {L"Player Names", 1}, {L"Player Roles", 1}, {L"Dead Player Indicators", 1},
    {L"Player Tracers", 1}, {L"Player List", 1}, {L"Wall Visibility", 1},
    {L"Box Fill", 0}, {L"Show Local Player", 0}, {L"Status HUD", 0}, {L"Label Plates", 0}, {L"Player Boxes", 0},
    {L"Live Player List", 2}, {L"Player Colors", 2}, {L"Player Status", 2}, {L"Player Sorting", 2},
    {L"Local Player Highlight", 2}, {L"Friend Markers", 2}, {L"Host Indicator", 2},
    {L"Player Count", 2}, {L"Search Players", 2}, {L"Custom Player Labels", 2},
    {L"Live Match Dashboard", 3}, {L"Event Notifications", 3}, {L"Notification Settings", 3},
    {L"Match History", 3}, {L"Performance Monitor", 3}, {L"Debug Information", 3},
    {L"Make me impostor", 3}, {L"Kill all", 3}, {L"Auto Complete Tasks", 3}, {L"Walk Speed", 3},
    {L"Lobby Information", 4},
    {L"Save Configurations", 5}, {L"Load Configurations", 5}, {L"Reset Settings", 5},
    {L"Config Profiles", 5}, {L"Custom Keybinds", 5}, {L"UI Scale", 5}, {L"UI Transparency", 5},
    {L"Blur Strength", 5}, {L"Menu Position", 5}, {L"Menu Animations", 5}, {L"Theme Editor", 5},
    {L"Performance Mode", 5}, {L"FPS Limit", 5}, {L"Startup Animation", 5},
    {L"Custom Loading Screen", 5}, {L"Minimize Menu", 5}, {L"Mod Version Display", 5},
    {L"Update Checker", 5},
};
constexpr int kFeatureCount = static_cast<int>(sizeof(kFeatures) / sizeof(kFeatures[0]));

const uint32_t kThemeSwatches[] = {
    0x5AA0FF, 0x6EE7A8, 0xFF7AC8, 0xFFB454, 0xB58CFF, 0xFF6B6B, 0x4FD8E8, 0xF2F4FA,
};
constexpr int kThemeSwatchCount = static_cast<int>(sizeof(kThemeSwatches) / sizeof(kThemeSwatches[0]));

// --- Menu state ------------------------------------------------------------------

struct MenuState {
    Config* cfg = nullptr;
    std::wstring* cfgPath = nullptr;
    HWND hwnd = nullptr;

    // GDI+ layered surface.
    int w = 0, h = 0;
    uint32_t* argb = nullptr;
    Gdiplus::Bitmap* bmp = nullptr;
    Graphics* gfx = nullptr;
    HDC memDc = nullptr;
    HBITMAP dib = nullptr;
    HBITMAP oldBmp = nullptr;
    void* dibBits = nullptr;

    Gdiplus::FontFamily* family = nullptr;
    Font* fTitle = nullptr;
    Font* fHead = nullptr;
    Font* fTab = nullptr;
    Font* fTabSel = nullptr;
    Font* fSliderTitle = nullptr;
    Font* fBtn = nullptr;
    Font* fBigBtn = nullptr;
    Font* fRow = nullptr;
    Font* fSmall = nullptr;
    Font* fSmallBold = nullptr;
    Font* fTiny = nullptr;
    Font* fPill = nullptr;

    int tab = 0;
    int hover = 0;
    int draggingSlider = -1;
    int panel = 0;              // 0 none, 1 keybinds, 2 config profiles
    int rebind = -1;            // keybind row waiting for a key
    int inputFocus = 0;         // 0 none, 1 feature search, 2 player search, 3 profile name
    std::wstring status = L"starting";
    int players = 0;
    bool attached = false;
    Snapshot snap;
    RuntimeStats stats;
    std::vector<MatchRecord> history;
    std::vector<std::wstring> profiles;
    int profileSel = -1;
    std::wstring profileName;
    std::wstring confirmDelete;
    std::wstring updateStatus = L"not checked";
    bool updateAvail = false;
    std::wstring search;
    std::wstring playerQuery;
    std::wstring toast;
    DWORD toastUntil = 0;
    DWORD animStart = 0;
    DWORD bootStart = 0;
    bool bootPlayed = false;
    bool bootDone = false;
    bool trayAdded = false;
    int caretPhase = -1;
};

MenuState g_menu;

// Single-producer / single-consumer queue from the menu WndProc to the main loop.
constexpr int kActionQueue = 8;
std::atomic<int> g_actions[kActionQueue]{};
std::atomic<uint32_t> g_actionHead{0}, g_actionTail{0};

void pushAction(int action) {
    const uint32_t h = g_actionHead.load(std::memory_order_relaxed);
    if (h - g_actionTail.load(std::memory_order_acquire) >= kActionQueue) return;
    g_actions[h % kActionQueue].store(action, std::memory_order_relaxed);
    g_actionHead.store(h + 1, std::memory_order_release);
}

// --- GDI+ primitives -------------------------------------------------------------

Color col(uint32_t rgb, BYTE a = 255) {
    return Color(a, (rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF);
}

uint32_t blendRgb(uint32_t a, uint32_t b, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    const uint32_t r = static_cast<uint32_t>(((a >> 16) & 0xFF) * (1 - t) + ((b >> 16) & 0xFF) * t);
    const uint32_t g = static_cast<uint32_t>(((a >> 8) & 0xFF) * (1 - t) + ((b >> 8) & 0xFF) * t);
    const uint32_t bl = static_cast<uint32_t>((a & 0xFF) * (1 - t) + (b & 0xFF) * t);
    return (r << 16) | (g << 8) | bl;
}

uint32_t accentRgb(const Config* cfg) {
    return cfg ? (cfg->themeAccent & 0xFFFFFFu) : 0x5AA0FFu;
}

void addRound(GraphicsPath& p, const RectF& r, float rad) {
    const float d = std::min({rad * 2.0f, r.Width, r.Height});
    if (d <= 0.5f) { p.AddRectangle(r); return; }
    p.AddArc(r.X, r.Y, d, d, 180.0f, 90.0f);
    p.AddArc(r.GetRight() - d, r.Y, d, d, 270.0f, 90.0f);
    p.AddArc(r.GetRight() - d, r.GetBottom() - d, d, d, 0.0f, 90.0f);
    p.AddArc(r.X, r.GetBottom() - d, d, d, 90.0f, 90.0f);
    p.CloseFigure();
}

void fillRound(Graphics& g, const RectF& r, float rad, const Color& c) {
    GraphicsPath p;
    addRound(p, r, rad);
    Gdiplus::SolidBrush b(c);
    g.FillPath(&b, &p);
}

void strokeRound(Graphics& g, const RectF& r, float rad, const Color& c, float width) {
    GraphicsPath p;
    addRound(p, r, rad);
    Gdiplus::Pen pen(c, width);
    pen.SetLineJoin(Gdiplus::LineJoinRound);
    g.DrawPath(&pen, &p);
}

void fillRoundStroke(Graphics& g, const RectF& r, float rad, uint32_t fillRgb, const Color& stroke, float width) {
    GraphicsPath p;
    addRound(p, r, rad);
    Gdiplus::SolidBrush b(col(fillRgb));
    g.FillPath(&b, &p);
    Gdiplus::Pen pen(stroke, width);
    pen.SetLineJoin(Gdiplus::LineJoinRound);
    g.DrawPath(&pen, &p);
}

void softGlow(Graphics& g, float cx, float cy, float rx, float ry, const Color& center, const Color& edge) {
    GraphicsPath p;
    p.AddEllipse(cx - rx, cy - ry, rx * 2.0f, ry * 2.0f);
    Gdiplus::PathGradientBrush br(&p);
    br.SetCenterColor(center);
    Color surround[1] = { edge };
    INT count = 1;
    br.SetSurroundColors(surround, &count);
    g.FillPath(&br, &p);
}

void drawText(Graphics& g, Font* f, const std::wstring& s, const RectF& r, const Color& c,
              StringAlignment h = StringAlignmentCenter, StringAlignment v = StringAlignmentCenter,
              bool trim = false) {
    Gdiplus::StringFormat fmt;
    fmt.SetAlignment(h);
    fmt.SetLineAlignment(v);
    fmt.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
    if (trim) fmt.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
    Gdiplus::SolidBrush br(c);
    g.DrawString(s.c_str(), static_cast<INT>(s.size()), f, r, &fmt, &br);
}

Gdiplus::SizeF measure(Graphics& g, Font* f, const std::wstring& s) {
    Gdiplus::RectF box;
    g.MeasureString(s.c_str(), static_cast<INT>(s.size()), f, PointF(0, 0), &box);
    return Gdiplus::SizeF(box.Width, box.Height);
}

bool inRect(const RectF& r, float x, float y) {
    return x >= r.X && x < r.GetRight() && y >= r.Y && y < r.GetBottom();
}

std::wstring lowerW(std::wstring s) {
    for (auto& c : s) c = static_cast<wchar_t>(towlower(c));
    return s;
}

bool containsI(const std::wstring& hay, const std::wstring& needle) {
    if (needle.empty()) return true;
    return lowerW(hay).find(lowerW(needle)) != std::wstring::npos;
}

void drawCard(Graphics& g, const RectF& r, float rad) {
    GraphicsPath p;
    addRound(p, r, rad);
    Gdiplus::LinearGradientBrush br(PointF(0, r.Y), PointF(0, r.GetBottom()),
                                    Color(255, 37, 41, 55), Color(255, 23, 26, 36));
    g.FillPath(&br, &p);
    Gdiplus::Pen pen(Color(170, 76, 82, 104), 1.2f);
    g.DrawPath(&pen, &p);
    Gdiplus::Pen hi(Color(26, 255, 255, 255), 1.0f);
    g.DrawLine(&hi, r.X + rad, r.Y + 1.2f, r.GetRight() - rad, r.Y + 1.2f);
}

void drawToggle(Graphics& g, const RectF& r, bool on, uint32_t accent) {
    if (on) {
        GraphicsPath p;
        addRound(p, r, r.Height * 0.5f);
        const uint32_t top = blendRgb(0xE6E9F2, accent, 0.35f);
        const uint32_t bottom = blendRgb(0xF6F8FC, accent, 0.12f);
        Gdiplus::LinearGradientBrush br(PointF(0, r.Y), PointF(0, r.GetBottom()), col(top), col(bottom));
        g.FillPath(&br, &p);
        Gdiplus::Pen pen(Color(160, 255, 255, 255), 1.0f);
        g.DrawPath(&pen, &p);
        const float kx = r.GetRight() - 8.0f, ky = r.Y + r.Height * 0.5f;
        Gdiplus::SolidBrush sh(Color(70, 0, 0, 0));
        g.FillEllipse(&sh, kx - 6.0f + 0.6f, ky - 6.0f + 1.0f, 12.0f, 12.0f);
        Gdiplus::SolidBrush kb(Color(255, 255, 255, 255));
        g.FillEllipse(&kb, kx - 6.0f, ky - 6.0f, 12.0f, 12.0f);
        Gdiplus::Pen kp(Color(120, 160, 170, 190), 1.0f);
        g.DrawEllipse(&kp, kx - 6.0f, ky - 6.0f, 12.0f, 12.0f);
    } else {
        fillRoundStroke(g, r, r.Height * 0.5f, 0x323746, Color(190, 80, 86, 104), 1.0f);
        const float kx = r.X + 8.0f, ky = r.Y + r.Height * 0.5f;
        Gdiplus::SolidBrush kb(Color(255, 140, 148, 168));
        g.FillEllipse(&kb, kx - 5.5f, ky - 5.5f, 11.0f, 11.0f);
        Gdiplus::Pen kp(Color(190, 170, 176, 194), 1.0f);
        g.DrawEllipse(&kp, kx - 5.5f, ky - 5.5f, 11.0f, 11.0f);
    }
}

void drawSlider(Graphics& g, float x1, float x2, float y, float t, bool active) {
    fillRound(g, RectF(x1, y - 2.0f, x2 - x1, 4.0f), 2.0f, Color(255, 74, 80, 98));
    const float kx = x1 + (x2 - x1) * std::clamp(t, 0.0f, 1.0f);
    if (kx > x1 + 1.0f) fillRound(g, RectF(x1, y - 2.0f, kx - x1, 4.0f), 2.0f, Color(255, 226, 230, 240));
    Gdiplus::SolidBrush sh(Color(80, 0, 0, 0));
    g.FillEllipse(&sh, kx - 7.5f, y - 7.0f, 17.0f, 17.0f);
    Gdiplus::SolidBrush kb(Color(255, 250, 251, 254));
    g.FillEllipse(&kb, kx - 8.5f, y - 8.5f, 17.0f, 17.0f);
    Gdiplus::Pen kp(active ? Color(255, 140, 200, 255) : Color(190, 158, 166, 188), active ? 1.8f : 1.2f);
    g.DrawEllipse(&kp, kx - 8.5f, y - 8.5f, 17.0f, 17.0f);
}

// --- Vector icons ----------------------------------------------------------------

void drawHome(Graphics& g, float cx, float cy, float s, const Color& c, const Color& cut) {
    PointF pts[5] = {
        {cx - 11.0f * s, cy - 1.0f * s}, {cx, cy - 12.0f * s},
        {cx + 11.0f * s, cy - 1.0f * s}, {cx + 11.0f * s, cy + 10.0f * s},
        {cx - 11.0f * s, cy + 10.0f * s},
    };
    Gdiplus::SolidBrush b(c);
    g.FillPolygon(&b, pts, 5);
    Gdiplus::Pen pen(c, 2.6f * s);
    pen.SetLineJoin(Gdiplus::LineJoinRound);
    g.DrawPolygon(&pen, pts, 5);
    fillRound(g, RectF(cx - 3.2f * s, cy + 2.0f * s, 6.4f * s, 8.0f * s), 1.8f * s, cut);
}

void drawEye(Graphics& g, float cx, float cy, float s, const Color& c) {
    Gdiplus::Pen pen(c, 2.3f * s);
    pen.SetLineJoin(Gdiplus::LineJoinRound);
    GraphicsPath p;
    p.AddBezier(cx - 13.0f * s, cy, cx - 6.0f * s, cy - 9.0f * s,
                cx + 6.0f * s, cy - 9.0f * s, cx + 13.0f * s, cy);
    p.AddBezier(cx + 13.0f * s, cy, cx + 6.0f * s, cy + 9.0f * s,
                cx - 6.0f * s, cy + 9.0f * s, cx - 13.0f * s, cy);
    g.DrawPath(&pen, &p);
    Gdiplus::SolidBrush b(c);
    g.FillEllipse(&b, cx - 4.5f * s, cy - 4.5f * s, 9.0f * s, 9.0f * s);
}

void drawPersonSil(Graphics& g, float cx, float cy, float s, const Color& c) {
    Gdiplus::SolidBrush b(c);
    g.FillEllipse(&b, cx - 4.5f * s, cy - 10.0f * s, 9.0f * s, 9.0f * s);
    GraphicsPath p;
    p.AddArc(cx - 9.0f * s, cy - 1.0f * s, 18.0f * s, 18.0f * s, 180.0f, 180.0f);
    p.CloseFigure();
    g.FillPath(&b, &p);
}

void drawPeople(Graphics& g, float cx, float cy, float s, const Color& c) {
    drawPersonSil(g, cx + 5.5f * s, cy + 1.0f * s, 0.82f * s, c);
    drawPersonSil(g, cx - 4.5f * s, cy - 1.0f * s, 1.0f * s, c);
}

void drawGear(Graphics& g, float cx, float cy, float s, const Color& c) {
    Gdiplus::Pen ring(c, 2.4f * s);
    g.DrawEllipse(&ring, cx - 5.5f * s, cy - 5.5f * s, 11.0f * s, 11.0f * s);
    Gdiplus::Pen tooth(c, 3.0f * s);
    tooth.SetStartCap(Gdiplus::LineCapRound);
    tooth.SetEndCap(Gdiplus::LineCapRound);
    for (int i = 0; i < 8; ++i) {
        const float a = static_cast<float>(i) * 3.14159265f / 4.0f;
        const float ca = std::cos(a), sa = std::sin(a);
        g.DrawLine(&tooth, cx + ca * 7.2f * s, cy + sa * 7.2f * s,
                   cx + ca * 9.6f * s, cy + sa * 9.6f * s);
    }
}

void drawRocket(Graphics& g, float cx, float cy, float s, const Color& c, const Color& cut) {
    Gdiplus::GraphicsState st = g.Save();
    g.TranslateTransform(cx, cy);
    g.RotateTransform(-45.0f);
    Gdiplus::SolidBrush b(c);
    Gdiplus::SolidBrush flame(Color(255, 246, 180, 72));
    PointF fl[3] = {{-3.2f * s, 9.0f * s}, {0.0f, 16.0f * s}, {3.2f * s, 9.0f * s}};
    g.FillPolygon(&flame, fl, 3);
    PointF finL[3] = {{-5.0f * s, 2.0f * s}, {-10.5f * s, 9.5f * s}, {-5.0f * s, 8.5f * s}};
    PointF finR[3] = {{5.0f * s, 2.0f * s}, {10.5f * s, 9.5f * s}, {5.0f * s, 8.5f * s}};
    g.FillPolygon(&b, finL, 3);
    g.FillPolygon(&b, finR, 3);
    fillRound(g, RectF(-5.2f * s, -8.0f * s, 10.4f * s, 17.5f * s), 5.2f * s, c);
    PointF nose[3] = {{-4.6f * s, -6.5f * s}, {0.0f, -16.0f * s}, {4.6f * s, -6.5f * s}};
    g.FillPolygon(&b, nose, 3);
    Gdiplus::SolidBrush w(cut);
    g.FillEllipse(&w, -2.4f * s, -4.8f * s, 4.8f * s, 4.8f * s);
    g.Restore(st);
}

void drawSpark(Graphics& g, float cx, float cy, float s, const Color& c) {
    PointF pts[6] = {
        {cx + 2.0f * s, cy - 13.0f * s}, {cx - 8.0f * s, cy + 1.0f * s}, {cx - 1.0f * s, cy + 1.0f * s},
        {cx - 3.0f * s, cy + 13.0f * s}, {cx + 8.0f * s, cy - 2.0f * s}, {cx + 1.0f * s, cy - 2.0f * s},
    };
    Gdiplus::SolidBrush b(c);
    g.FillPolygon(&b, pts, 6);
}

void drawStar(Graphics& g, float cx, float cy, float s, const Color& c) {
    PointF pts[10]{};
    for (int i = 0; i < 10; ++i) {
        const float a = -3.14159265f * 0.5f + static_cast<float>(i) * 3.14159265f / 5.0f;
        const float rr = (i % 2 == 0) ? 11.5f : 5.0f;
        pts[i] = {cx + std::cos(a) * rr * s, cy + std::sin(a) * rr * s};
    }
    Gdiplus::SolidBrush b(c);
    g.FillPolygon(&b, pts, 10);
}

void drawMinIcon(Graphics& g, float cx, float cy, const Color& c) {
    Gdiplus::Pen pen(c, 2.2f);
    pen.SetStartCap(Gdiplus::LineCapRound);
    pen.SetEndCap(Gdiplus::LineCapRound);
    g.DrawLine(&pen, cx - 8.0f, cy, cx + 8.0f, cy);
}

void drawCloseIcon(Graphics& g, float cx, float cy, const Color& c) {
    Gdiplus::Pen pen(c, 2.2f);
    pen.SetStartCap(Gdiplus::LineCapRound);
    pen.SetEndCap(Gdiplus::LineCapRound);
    g.DrawLine(&pen, cx - 7.0f, cy - 7.0f, cx + 7.0f, cy + 7.0f);
    g.DrawLine(&pen, cx + 7.0f, cy - 7.0f, cx - 7.0f, cy + 7.0f);
}

void drawSearchIcon(Graphics& g, float cx, float cy, const Color& c) {
    Gdiplus::Pen pen(c, 1.8f);
    pen.SetStartCap(Gdiplus::LineCapRound);
    pen.SetEndCap(Gdiplus::LineCapRound);
    g.DrawEllipse(&pen, cx - 5.0f, cy - 5.0f, 8.5f, 8.5f);
    g.DrawLine(&pen, cx + 2.5f, cy + 2.5f, cx + 6.5f, cy + 6.5f);
}

std::wstring keyName(int vk) {
    switch (vk) {
        case VK_LBUTTON: return L"Mouse L";
        case VK_RBUTTON: return L"Mouse R";
        case VK_MBUTTON: return L"Mouse M";
        case VK_BACK: return L"Backspace";
        case VK_TAB: return L"Tab";
        case VK_RETURN: return L"Enter";
        case VK_SHIFT: return L"Shift";
        case VK_CONTROL: return L"Ctrl";
        case VK_MENU: return L"Alt";
        case VK_PAUSE: return L"Pause";
        case VK_CAPITAL: return L"Caps Lock";
        case VK_ESCAPE: return L"Esc";
        case VK_SPACE: return L"Space";
        case VK_PRIOR: return L"Page Up";
        case VK_NEXT: return L"Page Down";
        case VK_END: return L"End";
        case VK_HOME: return L"Home";
        case VK_LEFT: return L"Left";
        case VK_UP: return L"Up";
        case VK_RIGHT: return L"Right";
        case VK_DOWN: return L"Down";
        case VK_INSERT: return L"Insert";
        case VK_DELETE: return L"Delete";
        case VK_LSHIFT: return L"Left Shift";
        case VK_RSHIFT: return L"Right Shift";
        case VK_LCONTROL: return L"Left Ctrl";
        case VK_RCONTROL: return L"Right Ctrl";
        case VK_LMENU: return L"Left Alt";
        case VK_RMENU: return L"Right Alt";
        case VK_OEM_1: return L";";
        case VK_OEM_PLUS: return L"=";
        case VK_OEM_COMMA: return L",";
        case VK_OEM_MINUS: return L"-";
        case VK_OEM_PERIOD: return L".";
        case VK_OEM_2: return L"/";
        case VK_OEM_3: return L"`";
        case VK_OEM_4: return L"[";
        case VK_OEM_5: return L"\\";
        case VK_OEM_6: return L"]";
        case VK_OEM_7: return L"'";
        default: break;
    }
    if (vk >= VK_F1 && vk <= VK_F24) return L"F" + std::to_wstring(vk - VK_F1 + 1);
    if (vk >= 'A' && vk <= 'Z') return std::wstring(1, static_cast<wchar_t>(vk));
    if (vk >= '0' && vk <= '9') return std::wstring(1, static_cast<wchar_t>(vk));
    if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) return L"Num " + std::to_wstring(vk - VK_NUMPAD0);
    wchar_t buf[16]{};
    swprintf(buf, 16, L"VK %02X", vk & 0xFF);
    return buf;
}

// --- Layered surface -------------------------------------------------------------

void freeSurface(MenuState& m) {
    delete m.gfx; m.gfx = nullptr;
    delete m.bmp; m.bmp = nullptr;
    if (m.argb) { _aligned_free(m.argb); m.argb = nullptr; }
    if (m.memDc) {
        if (m.oldBmp) SelectObject(m.memDc, m.oldBmp);
        DeleteDC(m.memDc);
    }
    if (m.dib) DeleteObject(m.dib);
    m.memDc = nullptr; m.dib = nullptr; m.oldBmp = nullptr; m.dibBits = nullptr;
    m.w = m.h = 0;
}

void freeFonts(MenuState& m) {
    delete m.fTitle; delete m.fHead; delete m.fTab; delete m.fTabSel;
    delete m.fSliderTitle; delete m.fBtn; delete m.fBigBtn; delete m.fRow;
    delete m.fSmall; delete m.fSmallBold; delete m.fTiny; delete m.fPill;
    delete m.family;
    m.fTitle = m.fHead = m.fTab = m.fTabSel = nullptr;
    m.fSliderTitle = m.fBtn = m.fBigBtn = m.fRow = nullptr;
    m.fSmall = m.fSmallBold = m.fTiny = m.fPill = nullptr;
    m.family = nullptr;
}

Font* makeFont(Gdiplus::FontFamily* fam, float px, int style) {
    return new Font(fam, px, style, Gdiplus::UnitPixel);
}

bool ensureFonts(MenuState& m) {
    if (m.family) return true;
    m.family = new Gdiplus::FontFamily(L"Segoe UI");
    if (m.family->GetLastStatus() != Gdiplus::Ok) {
        delete m.family;
        m.family = new Gdiplus::FontFamily(L"Arial");
    }
    m.fTitle       = makeFont(m.family, 46.0f, Gdiplus::FontStyleBold);
    m.fHead        = makeFont(m.family, 18.0f, Gdiplus::FontStyleBold);
    m.fTab         = makeFont(m.family, 11.8f, Gdiplus::FontStyleBold);
    m.fTabSel      = makeFont(m.family, 13.4f, Gdiplus::FontStyleBold);
    m.fSliderTitle = makeFont(m.family, 16.0f, Gdiplus::FontStyleBold);
    m.fBtn         = makeFont(m.family, 15.0f, Gdiplus::FontStyleBold);
    m.fBigBtn      = makeFont(m.family, 19.0f, Gdiplus::FontStyleBold);
    m.fRow         = makeFont(m.family, 14.0f, Gdiplus::FontStyleRegular);
    m.fSmall       = makeFont(m.family, 13.0f, Gdiplus::FontStyleRegular);
    m.fSmallBold   = makeFont(m.family, 13.5f, Gdiplus::FontStyleBold);
    m.fTiny        = makeFont(m.family, 11.5f, Gdiplus::FontStyleRegular);
    m.fPill        = makeFont(m.family, 13.0f, Gdiplus::FontStyleBold);
    return m.fTitle && m.fHead && m.fTab && m.fTabSel && m.fSliderTitle && m.fBtn &&
           m.fBigBtn && m.fRow && m.fSmall && m.fSmallBold && m.fTiny && m.fPill;
}

bool ensureSurface(MenuState& m, int w, int h) {
    if (m.gfx && m.w == w && m.h == h) return true;
    freeSurface(m);
    if (!ensureFonts(m)) return false;
    m.argb = static_cast<uint32_t*>(_aligned_malloc(static_cast<size_t>(w) * h * 4, 16));
    if (!m.argb) return false;
    std::memset(m.argb, 0, static_cast<size_t>(w) * h * 4);
    m.bmp = new Gdiplus::Bitmap(w, h, w * 4, PixelFormat32bppARGB, reinterpret_cast<BYTE*>(m.argb));
    m.gfx = new Graphics(m.bmp);
    m.gfx->SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    m.gfx->SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
    m.gfx->SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
    m.gfx->SetCompositingQuality(Gdiplus::CompositingQualityHighQuality);

    HDC screen = GetDC(nullptr);
    m.memDc = CreateCompatibleDC(screen);
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    m.dib = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &m.dibBits, nullptr, 0);
    ReleaseDC(nullptr, screen);
    if (!m.memDc || !m.dib || !m.dibBits) { freeSurface(m); return false; }
    m.oldBmp = static_cast<HBITMAP>(SelectObject(m.memDc, m.dib));
    m.w = w;
    m.h = h;
    return true;
}

void present(HWND hwnd, MenuState& m, uint32_t opacity, uint32_t alphaMul) {
    if (!m.argb || !m.dibBits || m.w <= 0 || m.h <= 0) return;
    const uint32_t op = std::clamp<uint32_t>(opacity, 100, 255);
    const uint32_t am = std::clamp<uint32_t>(alphaMul, 0, 255);
    const size_t n = static_cast<size_t>(m.w) * static_cast<size_t>(m.h);
    const uint32_t* src = m.argb;
    uint32_t* dst = static_cast<uint32_t*>(m.dibBits);
    for (size_t i = 0; i < n; ++i) {
        const uint32_t c = src[i];
        const uint32_t a0 = c >> 24;
        if (a0 == 0) { dst[i] = 0; continue; }
        uint32_t a = (a0 * op + 127) / 255;
        a = (a * am + 127) / 255;
        const uint32_t r = (c >> 16) & 0xFF, gg = (c >> 8) & 0xFF, b = c & 0xFF;
        dst[i] = (a << 24) | ((((r * a + 127) / 255)) << 16) | ((((gg * a + 127) / 255)) << 8) | ((b * a + 127) / 255);
    }
    HDC screen = GetDC(nullptr);
    SIZE size{m.w, m.h};
    POINT srcPt{0, 0};
    BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    UpdateLayeredWindow(hwnd, screen, nullptr, &size, m.memDc, &srcPt, 0, &blend, ULW_ALPHA);
    ReleaseDC(nullptr, screen);
}

// --- Layout ----------------------------------------------------------------------

RectF tabRect(int i) {
    return RectF(16.0f, 112.0f + 52.0f * static_cast<float>(i), 131.0f, 48.0f);
}
const RectF kBtnMin{634.0f, 10.0f, 36.0f, 36.0f};
const RectF kBtnClose{680.0f, 10.0f, 38.0f, 36.0f};
const RectF kSearchRect{286.0f, 42.0f, 256.0f, 36.0f};
const RectF kBtnApply{439.0f, 474.0f, 276.0f, 44.0f};
const RectF kBtnImpostor{180.0f, 146.0f, 231.0f, 42.0f};
const RectF kBtnKillAll{180.0f, 196.0f, 231.0f, 42.0f};
const RectF kMaxCard{439.0f, 100.0f, 276.0f, 114.0f};
const RectF kOrthoCard{439.0f, 222.0f, 276.0f, 92.0f};
const RectF kHintsCard{439.0f, 322.0f, 276.0f, 142.0f};
const RectF kAdjustCard{439.0f, 98.0f, 276.0f, 412.0f};
constexpr float kVisFirstCenter = 142.0f;
constexpr float kVisRowStep = 19.5f;
// Visuals Adjustments card: 9 compact slider rows, then tracer style + color.
const int kAdjustSliderIdx[9] = {0, 1, 7, 8, 9, 10, 11, 12, 13};
const wchar_t* const kAdjustSliderName[9] = {
    L"Max Distance", L"ORTHO", L"Box Thickness", L"Box Opacity", L"Name Text Size",
    L"Tracer Thickness", L"Glow Strength", L"HUD Scale", L"Camera Zoom",
};
const wchar_t* const kAdjustSliderLo[9] = {L"0m", L"1.5", L"1px", L"10%", L"8px", L"0.5", L"0", L"0.6x", L"0.5x"};
const wchar_t* const kAdjustSliderHi[9] = {L"200m", L"6.0", L"6px", L"100%", L"24px", L"6.0", L"2.0", L"1.6x", L"3.0x"};
constexpr float kAdjustRowTop = 134.0f;
constexpr float kAdjustRowStep = 32.0f;
const wchar_t* const kTracerStyleNames[4] = {L"Line", L"Beam", L"Arrow", L"Dash"};
const RectF kTracerStyleLabel{456.0f, 424.0f, 44.0f, 22.0f};
const RectF kTracerColorLabel{456.0f, 452.0f, 62.0f, 22.0f};
RectF tracerStyleBtn(int k) {
    return RectF(502.0f + 50.0f * static_cast<float>(k), 424.0f, 46.0f, 22.0f);
}
RectF tracerColorSwatch(int k) {
    return RectF(522.0f + 22.0f * static_cast<float>(k), 454.0f, 18.0f, 18.0f);
}
const RectF kSettingsSliderCard{439.0f, 100.0f, 276.0f, 218.0f};
const RectF kThemeCard{439.0f, 326.0f, 276.0f, 66.0f};
const RectF kUpdateCard{439.0f, 400.0f, 276.0f, 64.0f};
const RectF kNotifyCard{439.0f, 100.0f, 276.0f, 214.0f};
const RectF kHistoryCard{439.0f, 324.0f, 276.0f, 140.0f};
const RectF kProfilePanelRect{165.0f, 98.0f, 550.0f, 412.0f};
// Quick Access Panel (window is resized to 300x296 in quick mode).
const RectF kQuickPanel{0.0f, 0.0f, static_cast<float>(kQuickW), static_cast<float>(kQuickH)};
const RectF kQuickOpen{14.0f, 248.0f, 112.0f, 32.0f};
const RectF kQuickPanic{134.0f, 248.0f, 82.0f, 32.0f};
const RectF kQuickClose{224.0f, 248.0f, 62.0f, 32.0f};

const wchar_t* kTabNames[6] = {L"Main", L"Visuals", L"Players", L"Game Modes", L"Host", L"Settings"};

RectF mainRowRect(int i) {
    return RectF(175.0f, 148.0f + 23.2f * static_cast<float>(i) - 11.0f, 241.0f, 22.0f);
}
RectF visRowRect(int i) {
    const float cy = kVisFirstCenter + kVisRowStep * static_cast<float>(i);
    return RectF(174.0f, cy - 9.75f, 243.0f, 19.5f);
}
RectF adjustRowRect(int row) {
    return RectF(kAdjustCard.X + 6.0f, kAdjustRowTop + kAdjustRowStep * static_cast<float>(row),
                 kAdjustCard.Width - 12.0f, 30.0f);
}
float adjustTrackY(int row) {
    return kAdjustRowTop + kAdjustRowStep * static_cast<float>(row) + 22.0f;
}
RectF sliderHit(const RectF& card) {
    return RectF(card.X + 6.0f, card.Y + 62.0f, card.Width - 12.0f, 32.0f);
}
RectF settingsSliderRow(int i) {
    const float top = kSettingsSliderCard.Y + 36.0f + 44.0f * static_cast<float>(i);
    return RectF(kSettingsSliderCard.X + 8.0f, top, kSettingsSliderCard.Width - 16.0f, 40.0f);
}
RectF notifySliderRect() {
    return RectF(kNotifyCard.X + 8.0f, kNotifyCard.Y + 166.0f, kNotifyCard.Width - 16.0f, 40.0f);
}
RectF settingsRowRect(int i) {
    return RectF(175.0f, 144.0f + 24.2f * static_cast<float>(i) - 11.0f, 241.0f, 22.0f);
}
RectF quickRowRect(int i) {
    return RectF(8.0f, 62.0f + 30.0f * static_cast<float>(i) - 13.0f, 284.0f, 26.0f);
}

void sliderTrack(int idx, float& x1, float& x2, float& y) {
    if (idx == 0) { x1 = kMaxCard.X + 17.0f; x2 = kMaxCard.GetRight() - 17.0f; y = kMaxCard.Y + 78.0f; }
    else if (idx == 1) { x1 = kOrthoCard.X + 17.0f; x2 = kOrthoCard.GetRight() - 17.0f; y = kOrthoCard.Y + 78.0f; }
    else if (idx >= 2 && idx <= 5) {
        const int row = idx - 2;
        x1 = kSettingsSliderCard.X + 17.0f; x2 = kSettingsSliderCard.GetRight() - 17.0f;
        y = kSettingsSliderCard.Y + 36.0f + 44.0f * static_cast<float>(row) + 30.0f;
    } else if (idx >= 7 && idx <= 13) {
        const int row = (idx - 7) + 2;
        x1 = kAdjustCard.X + 17.0f; x2 = kAdjustCard.GetRight() - 17.0f;
        y = adjustTrackY(row);
    } else if (idx == 14) {
        x1 = 182.0f; x2 = 409.0f; y = 402.0f; // Game Modes tools card
    } else {
        x1 = kNotifyCard.X + 17.0f; x2 = kNotifyCard.GetRight() - 17.0f; y = kNotifyCard.Y + 196.0f;
    }
}

float sliderT(const Config& cfg, int idx) {
    switch (idx) {
        case 0: return std::clamp(cfg.maxDistance / 200.0f, 0.0f, 1.0f);
        case 1: return std::clamp((cfg.orthoSize - 1.5f) / 4.5f, 0.0f, 1.0f);
        case 2: return std::clamp((cfg.uiScale - 0.75f) / 0.75f, 0.0f, 1.0f);
        case 3: return std::clamp((cfg.menuOpacity - 100) / 155.0f, 0.0f, 1.0f);
        case 4: return std::clamp(cfg.blurStrength / 10.0f, 0.0f, 1.0f);
        case 5: return std::clamp(cfg.fpsLimit / 240.0f, 0.0f, 1.0f);
        case 6: return std::clamp((cfg.notifyDuration - 1.0f) / 9.0f, 0.0f, 1.0f);
        case 7: return std::clamp((cfg.boxThickness - 1.0f) / 5.0f, 0.0f, 1.0f);
        case 8: return std::clamp((cfg.boxOpacity - 10.0f) / 90.0f, 0.0f, 1.0f);
        case 9: return std::clamp((cfg.nameSize - 8.0f) / 16.0f, 0.0f, 1.0f);
        case 10: return std::clamp((cfg.tracerThickness - 0.5f) / 5.5f, 0.0f, 1.0f);
        case 11: return std::clamp(cfg.glowStrength / 2.0f, 0.0f, 1.0f);
        case 12: return std::clamp((cfg.hudScale - 0.6f) / 1.0f, 0.0f, 1.0f);
        case 13: return std::clamp((cfg.cameraZoom - 0.5f) / 2.5f, 0.0f, 1.0f);
        case 14: return std::clamp((cfg.walkSpeed - 0.5f) / 2.5f, 0.0f, 1.0f);
        default: return 0.0f;
    }
}

std::wstring sliderValueText(const Config& cfg, int idx) {
    wchar_t buf[48]{};
    switch (idx) {
        case 0: swprintf(buf, 48, L"%.0f m", cfg.maxDistance); break;
        case 1: swprintf(buf, 48, L"%.1f", cfg.orthoSize); break;
        case 2: swprintf(buf, 48, L"%.2fx", cfg.uiScale); break;
        case 3: swprintf(buf, 48, L"%d / 255", cfg.menuOpacity); break;
        case 4: swprintf(buf, 48, L"%.1f", cfg.blurStrength); break;
        case 5:
            if (cfg.fpsLimit <= 0) wcscpy(buf, L"Unlimited");
            else swprintf(buf, 48, L"%d fps", cfg.fpsLimit);
            break;
        case 6: swprintf(buf, 48, L"%.1f s", cfg.notifyDuration); break;
        case 7: swprintf(buf, 48, L"%.1f px", cfg.boxThickness); break;
        case 8: swprintf(buf, 48, L"%.0f %%", cfg.boxOpacity); break;
        case 9: swprintf(buf, 48, L"%.0f px", cfg.nameSize); break;
        case 10: swprintf(buf, 48, L"%.1f px", cfg.tracerThickness); break;
        case 11: swprintf(buf, 48, L"%.2fx", cfg.glowStrength); break;
        case 12: swprintf(buf, 48, L"%.2fx", cfg.hudScale); break;
        case 13: swprintf(buf, 48, L"%.2fx", cfg.cameraZoom); break;
        case 14: swprintf(buf, 48, L"%.2fx", cfg.walkSpeed); break;
        default: break;
    }
    return buf;
}

void applySlider(MenuState& m, int idx, float x) {
    if (!m.cfg) return;
    float x1 = 0, x2 = 1, y = 0;
    sliderTrack(idx, x1, x2, y);
    const float t = std::clamp((x - x1) / (x2 - x1), 0.0f, 1.0f);
    Config& c = *m.cfg;
    switch (idx) {
        case 0: c.maxDistance = t * 200.0f; break;
        case 1: c.orthoSize = 1.5f + t * 4.5f; break;
        case 2: c.uiScale = 0.75f + t * 0.75f; break;
        case 3: c.menuOpacity = static_cast<int>(100.0f + t * 155.0f + 0.5f); break;
        case 4: c.blurStrength = t * 10.0f; break;
        case 5: c.fpsLimit = static_cast<int>(t * 8.0f + 0.5f) * 30; break;
        case 6: c.notifyDuration = 1.0f + t * 9.0f; break;
        case 7: c.boxThickness = 1.0f + t * 5.0f; break;
        case 8: c.boxOpacity = 10.0f + t * 90.0f; break;
        case 9: c.nameSize = 8.0f + t * 16.0f; break;
        case 10: c.tracerThickness = 0.5f + t * 5.5f; break;
        case 11: c.glowStrength = t * 2.0f; break;
        case 12: c.hudScale = 0.6f + t * 1.0f; break;
        case 13: c.cameraZoom = 0.5f + t * 2.5f; break;
        case 14: c.walkSpeed = 0.5f + t * 2.5f; break;
        default: break;
    }
}

std::vector<int> searchMatches(const std::wstring& q) {
    std::vector<int> out;
    if (q.empty()) return out;
    for (int i = 0; i < kFeatureCount && out.size() < 8; ++i) {
        if (containsI(kFeatures[i].name, q)) out.push_back(i);
    }
    return out;
}

void jumpToFeature(MenuState& m, int featureIdx) {
    if (featureIdx < 0 || featureIdx >= kFeatureCount) return;
    const Feature& f = kFeatures[featureIdx];
    m.tab = f.tab;
    m.panel = 0;
    m.search.clear();
    m.inputFocus = 0;
    m.hover = 0;
    m.animStart = GetTickCount();
    m.toast = std::wstring(L"Jumped to ") + f.name;
    m.toastUntil = GetTickCount() + 1800;
}

// --- Hit testing -----------------------------------------------------------------

int hitTest(const MenuState& m, float x, float y) {
    const Config* cfg = m.cfg;
    if (!cfg) return 0;
    if (cfg->quickPanel) {
        for (int i = 0; i < kQuickToggleCount; ++i) {
            if (inRect(quickRowRect(i), x, y)) return 700 + i;
        }
        if (inRect(kQuickOpen, x, y)) return 710;
        if (inRect(kQuickPanic, x, y)) return 711;
        if (inRect(kQuickClose, x, y)) return 712;
        return 0;
    }
    if (m.inputFocus == 1 && !m.search.empty()) {
        const std::vector<int> matches = searchMatches(m.search);
        const int n = static_cast<int>(matches.size());
        if (n > 0) {
            const RectF drop(kSearchRect.X, kSearchRect.GetBottom() + 6.0f, kSearchRect.Width,
                             8.0f + 26.0f * static_cast<float>(n));
            for (int i = 0; i < n; ++i) {
                const RectF item(drop.X, drop.Y + 4.0f + 26.0f * static_cast<float>(i), drop.Width, 26.0f);
                if (inRect(item, x, y)) return 400 + i;
            }
        }
    }
    if (inRect(kSearchRect, x, y)) return 25;
    if (inRect(kBtnMin, x, y)) return 1;
    if (inRect(kBtnClose, x, y)) return 2;
    for (int i = 0; i < 6; ++i) {
        if (inRect(tabRect(i), x, y)) return 10 + i;
    }
    if (m.panel == 1) {
        for (int i = 0; i < kKeyBindCount; ++i) {
            if (inRect(RectF(185.0f, 182.0f + 48.0f * static_cast<float>(i) - 19.0f, 510.0f, 38.0f), x, y)) return 600 + i;
        }
        if (inRect(RectF(589.0f, 462.0f, 108.0f, 34.0f), x, y)) return 650;
        return 0;
    }
    if (m.panel == 2) {
        const int n = std::min<int>(static_cast<int>(m.profiles.size()), 8);
        for (int i = 0; i < n; ++i) {
            if (inRect(RectF(185.0f, 170.0f + 26.0f * static_cast<float>(i), 300.0f, 26.0f), x, y)) return 660 + i;
        }
        if (inRect(RectF(185.0f, 388.0f, 300.0f, 30.0f), x, y)) return 27;
        if (inRect(RectF(185.0f, 430.0f, 92.0f, 32.0f), x, y)) return 670;
        if (inRect(RectF(285.0f, 430.0f, 92.0f, 32.0f), x, y)) return 671;
        if (inRect(RectF(385.0f, 430.0f, 92.0f, 32.0f), x, y)) return 672;
        if (inRect(RectF(589.0f, 462.0f, 108.0f, 34.0f), x, y)) return 673;
        return 0;
    }
    if (inRect(kBtnApply, x, y)) return 20;
    switch (m.tab) {
        case 0:
            for (int i = 0; i < kMainToggleCount; ++i) {
                if (inRect(mainRowRect(i), x, y)) return 200 + i;
            }
            if (inRect(sliderHit(kMaxCard), x, y)) return 300;
            if (inRect(sliderHit(kOrthoCard), x, y)) return 301;
            if (inRect(RectF(448.0f, 357.0f, 258.0f, 22.0f), x, y)) return 216;
            if (inRect(RectF(448.0f, 379.0f, 258.0f, 22.0f), x, y)) return 217;
            break;
        case 1:
            for (int i = 0; i < kVisualToggleCount; ++i) {
                if (inRect(visRowRect(i), x, y)) return 220 + i;
            }
            for (int row = 0; row < 9; ++row) {
                if (inRect(adjustRowRect(row), x, y)) return 300 + kAdjustSliderIdx[row];
            }
            for (int k = 0; k < 4; ++k) {
                if (inRect(tracerStyleBtn(k), x, y)) return 330 + k;
            }
            for (int k = 0; k < kThemeSwatchCount; ++k) {
                if (inRect(tracerColorSwatch(k), x, y)) return 334 + k;
            }
            break;
        case 2:
            if (inRect(RectF(177.0f, 142.0f, 237.0f, 26.0f), x, y)) return 26;
            for (int i = 0; i < kPlayerToggleCount; ++i) {
                if (inRect(RectF(455.0f, 190.0f + 24.0f * static_cast<float>(i) - 12.0f, 244.0f, 24.0f), x, y)) return 240 + i;
            }
            if (inRect(RectF(455.0f, 140.0f, 78.0f, 26.0f), x, y)) return 250;
            if (inRect(RectF(538.0f, 140.0f, 78.0f, 26.0f), x, y)) return 251;
            if (inRect(RectF(621.0f, 140.0f, 78.0f, 26.0f), x, y)) return 252;
            for (int i = 0; i < kMarkerToggleCount; ++i) {
                if (inRect(RectF(455.0f, 350.0f + 24.0f * static_cast<float>(i) - 12.0f, 244.0f, 24.0f), x, y)) return 245 + i;
            }
            break;
        case 3:
            if (inRect(kBtnImpostor, x, y)) return 22;
            if (inRect(kBtnKillAll, x, y)) return 23;
            for (int i = 0; i < kModeToggleCount; ++i) {
                if (inRect(RectF(175.0f, 272.0f + 26.0f * static_cast<float>(i) - 12.0f, 241.0f, 24.0f), x, y)) return 270 + i;
            }
            for (int i = 0; i < kNotifyToggleCount; ++i) {
                if (inRect(RectF(kNotifyCard.X + 9.0f, kNotifyCard.Y + 42.0f + 22.0f * static_cast<float>(i) - 10.5f, 258.0f, 21.0f), x, y)) return 280 + i;
            }
            if (inRect(notifySliderRect(), x, y)) return 306;
            if (inRect(RectF(171.0f, 370.0f, 249.0f, 42.0f), x, y)) return 314;
            break;
        case 4:
            for (int i = 0; i < kHostToggleCount; ++i) {
                if (inRect(RectF(455.0f, 142.0f + 25.0f * static_cast<float>(i) - 12.0f, 244.0f, 24.0f), x, y)) return 290 + i;
            }
            break;
        case 5:
            for (int i = 0; i < kRowCount; ++i) {
                if (inRect(settingsRowRect(i), x, y)) return 500 + i;
            }
            for (int i = 0; i < 4; ++i) {
                if (inRect(settingsSliderRow(i), x, y)) return 302 + i;
            }
            for (int i = 0; i < kThemeSwatchCount; ++i) {
                const RectF sw(kThemeCard.X + 16.0f + 31.43f * static_cast<float>(i), kThemeCard.Y + 34.0f, 24.0f, 20.0f);
                if (inRect(sw, x, y)) return 420 + i;
            }
            if (inRect(RectF(kUpdateCard.GetRight() - 84.0f, kUpdateCard.Y + 16.0f, 68.0f, 26.0f), x, y)) return 430;
            break;
        default:
            break;
    }
    return 0;
}

// --- Render: chrome --------------------------------------------------------------

void renderBackground(Graphics& g, const Config& cfg) {
    GraphicsPath win;
    addRound(win, RectF(0.0f, 0.0f, static_cast<float>(kWinW), static_cast<float>(kWinH)), 18.0f);
    g.SetClip(&win);
    Gdiplus::LinearGradientBrush bg(PointF(0, 0),
                                    PointF(static_cast<float>(kWinW) * 0.35f, static_cast<float>(kWinH)),
                                    Color(255, 30, 33, 45), Color(255, 12, 14, 20));
    g.FillRectangle(&bg, 0, 0, kWinW, kWinH);

    const float blur = std::clamp(cfg.blurStrength / 10.0f, 0.0f, 1.0f);
    const uint32_t ac = accentRgb(&cfg);
    const uint32_t glowA = blendRgb(0x4A7CE2, ac, 0.55f);
    const uint32_t glowB = blendRgb(0x268496, ac, 0.45f);
    softGlow(g, 120.0f, 30.0f, 290.0f + 90.0f * blur, 190.0f + 60.0f * blur,
             col(glowA, static_cast<BYTE>(52 + 36 * blur)), col(glowA, 0));
    softGlow(g, 660.0f, 530.0f, 320.0f + 70.0f * blur, 210.0f + 50.0f * blur,
             col(glowB, static_cast<BYTE>(38 + 30 * blur)), col(glowB, 0));
    softGlow(g, 390.0f, 290.0f, 340.0f + 100.0f * blur, 270.0f + 70.0f * blur,
             Color(static_cast<BYTE>(18 + 24 * blur), 44, 66, 96), Color(0, 44, 66, 96));
    if (blur > 0.01f) {
        // Frosted wash: heavier blur strength lifts the dark base toward glass.
        Gdiplus::SolidBrush wash(Color(static_cast<BYTE>(blur * 26.0f), 200, 214, 255));
        g.FillRectangle(&wash, 0, 0, kWinW, kWinH);
    }
    g.ResetClip();
    const uint32_t edge = blendRgb(0x60667E, ac, 0.25f);
    strokeRound(g, RectF(0.8f, 0.8f, static_cast<float>(kWinW) - 1.6f, static_cast<float>(kWinH) - 1.6f),
                18.0f, col(edge, 185), 1.6f);
}

void renderHeader(Graphics& g, const MenuState& m) {
    const Config& cfg = *m.cfg;
    const uint32_t ac = accentRgb(m.cfg);
    drawText(g, m.fTitle, kModName, RectF(28.0f, 26.0f, 250.0f, 66.0f),
             Color(255, 245, 246, 252), StringAlignmentNear, StringAlignmentCenter);

    // Feature Search pill.
    const bool focused = m.inputFocus == 1;
    fillRound(g, kSearchRect, 12.0f, Color(210, 27, 30, 42));
    strokeRound(g, kSearchRect, 12.0f,
                focused ? col(ac, 235) : Color(190, 74, 80, 102), focused ? 1.5f : 1.2f);
    drawSearchIcon(g, kSearchRect.X + 17.0f, kSearchRect.Y + kSearchRect.Height * 0.5f,
                   focused ? col(ac, 255) : Color(200, 160, 168, 184));
    std::wstring shown = m.search;
    Color textCol(255, 240, 243, 250);
    if (shown.empty() && !focused) {
        shown = L"Search features...";
        textCol = Color(170, 150, 158, 178);
    } else if (shown.empty()) {
        shown = L"";
    }
    drawText(g, m.fSmall, shown, RectF(kSearchRect.X + 31.0f, kSearchRect.Y, kSearchRect.Width - 40.0f, kSearchRect.Height),
             textCol, StringAlignmentNear, StringAlignmentCenter, true);
    if (focused && ((GetTickCount64() / 500) & 1) == 0) {
        const float tx = kSearchRect.X + 31.0f + (m.search.empty() ? 0.0f : measure(g, m.fSmall, m.search).Width);
        Gdiplus::Pen caret(col(ac, 255), 1.6f);
        g.DrawLine(&caret, tx + 1.0f, kSearchRect.Y + 9.0f, tx + 1.0f, kSearchRect.GetBottom() - 9.0f);
    }

    // Connection / version pill.
    const RectF pill(552.0f, 46.0f, 144.0f, 50.0f);
    fillRound(g, pill, 14.0f, Color(210, 27, 30, 42));
    strokeRound(g, pill, 14.0f, Color(190, 74, 80, 102), 1.2f);
    const Color dot = m.attached ? Color(255, 56, 211, 132) : Color(255, 255, 92, 84);
    softGlow(g, pill.X + 17.0f, pill.Y + 21.0f, 12.0f, 12.0f,
             Color(90, dot.GetR(), dot.GetG(), dot.GetB()),
             Color(0, dot.GetR(), dot.GetG(), dot.GetB()));
    Gdiplus::SolidBrush db(dot);
    g.FillEllipse(&db, pill.X + 13.0f, pill.Y + 17.0f, 8.0f, 8.0f);
    drawText(g, m.fPill, m.attached ? L"Connected" : L"Disconnected",
             RectF(pill.X + 27.0f, pill.Y + 6.0f, pill.Width - 34.0f, 23.0f),
             Color(255, 244, 246, 251), StringAlignmentNear, StringAlignmentCenter);
    drawText(g, m.fTiny, kModVersion, RectF(pill.X + 27.0f, pill.Y + 27.0f, pill.Width - 34.0f, 20.0f),
             Color(230, 174, 182, 200), StringAlignmentNear, StringAlignmentCenter);

    if (m.hover == 1) {
        fillRound(g, RectF(640.0f, 16.0f, 24.0f, 24.0f), 12.0f, Color(30, 255, 255, 255));
    }
    if (m.hover == 2) {
        fillRound(g, RectF(686.0f, 14.0f, 25.0f, 24.0f), 12.0f, Color(150, 210, 62, 56));
    }
    drawMinIcon(g, 652.0f, 27.0f, Color(240, 240, 243, 250));
    drawCloseIcon(g, 699.0f, 27.0f, Color(240, 240, 243, 250));
    (void)cfg;
}

void renderSidebar(Graphics& g, const MenuState& m) {
    const uint32_t ac = accentRgb(m.cfg);
    drawCard(g, RectF(10.0f, 96.0f, 142.0f, 336.0f), 16.0f);
    for (int i = 0; i < 6; ++i) {
        const RectF r = tabRect(i);
        const bool sel = m.tab == i;
        const uint32_t selTop = blendRgb(0xF9FAFC, ac, 0.34f);
        const uint32_t selBot = blendRgb(0xD8DFF0, ac, 0.42f);
        if (sel) {
            GraphicsPath p;
            addRound(p, r, 12.0f);
            Gdiplus::LinearGradientBrush br(PointF(0, r.Y), PointF(0, r.GetBottom()), col(selTop), col(selBot));
            g.FillPath(&br, &p);
            Gdiplus::Pen sp(Color(150, 255, 255, 255), 1.0f);
            g.DrawPath(&sp, &p);
        }
        const Color ink = sel ? Color(255, 18, 20, 28) : Color(240, 236, 239, 247);
        const float ix = 36.0f, iy = r.Y + r.Height * 0.5f;
        if (i == 0) drawHome(g, ix, iy, 0.82f, ink, col(selBot));
        else if (i == 1) drawEye(g, ix, iy, 0.82f, ink);
        else if (i == 2) drawPeople(g, ix, iy, 0.82f, ink);
        else if (i == 3) drawSpark(g, ix, iy, 0.78f, ink);
        else if (i == 4) drawStar(g, ix, iy, 0.78f, ink);
        else drawGear(g, ix, iy, 0.86f, ink);
        drawText(g, sel ? m.fTabSel : m.fTab, kTabNames[i], RectF(51.0f, r.Y, 96.0f, r.Height),
                 ink, StringAlignmentNear, StringAlignmentCenter, true);
    }
}

void renderSearchDropdown(Graphics& g, const MenuState& m) {
    if (m.inputFocus != 1 || m.search.empty()) return;
    const std::vector<int> matches = searchMatches(m.search);
    const int n = static_cast<int>(matches.size());
    const float h = n == 0 ? 30.0f : 8.0f + 26.0f * static_cast<float>(n);
    const RectF drop(kSearchRect.X, kSearchRect.GetBottom() + 6.0f, kSearchRect.Width, h);
    const uint32_t ac = accentRgb(m.cfg);
    fillRound(g, RectF(drop.X + 1, drop.Y + 2, drop.Width, drop.Height), 10.0f, Color(110, 0, 0, 0));
    fillRound(g, drop, 10.0f, Color(246, 22, 25, 35));
    strokeRound(g, drop, 10.0f, col(blendRgb(0x4C5268, ac, 0.4f), 220), 1.1f);
    if (n == 0) {
        drawText(g, m.fSmall, L"No matching features", drop, Color(190, 160, 168, 184));
        return;
    }
    for (int i = 0; i < n; ++i) {
        const Feature& f = kFeatures[matches[static_cast<size_t>(i)]];
        const RectF item(drop.X + 4.0f, drop.Y + 4.0f + 26.0f * static_cast<float>(i), drop.Width - 8.0f, 26.0f);
        if (m.hover == 400 + i) fillRound(g, item, 7.0f, Color(34, 255, 255, 255));
        drawText(g, m.fSmall, f.name, RectF(item.X + 8.0f, item.Y, item.Width - 96.0f, item.Height),
                 Color(245, 238, 242, 248), StringAlignmentNear, StringAlignmentCenter, true);
        drawText(g, m.fTiny, kTabNames[f.tab], RectF(item.GetRight() - 86.0f, item.Y, 80.0f, item.Height),
                 col(blendRgb(0x8A90A6, ac, 0.5f), 235), StringAlignmentFar, StringAlignmentCenter);
    }
}

// --- Render: cards and controls --------------------------------------------------

void drawFeatureCard(Graphics& g, const MenuState& m, const RectF& card, const wchar_t* title,
                     const Toggle* toggles, int count, int hoverBase, float firstCenter, float step,
                     int iconKind) {
    const uint32_t ac = accentRgb(m.cfg);
    drawCard(g, card, 16.0f);
    const float ix = card.X + 27.0f, iy = card.Y + 24.0f;
    const Color ic(235, 236, 240, 248);
    if (iconKind == 1) drawPeople(g, ix, iy, 0.82f, ic);
    else if (iconKind == 2) drawSpark(g, ix, iy, 0.82f, ic);
    else if (iconKind == 3) drawStar(g, ix, iy, 0.82f, ic);
    else drawGear(g, ix, iy, 1.0f, ic);
    drawText(g, m.fHead, title, RectF(card.X + 44.0f, card.Y + 10.0f, card.Width - 56.0f, 28.0f),
             Color(255, 245, 247, 252), StringAlignmentNear, StringAlignmentCenter);
    for (int i = 0; i < count; ++i) {
        const float cy = firstCenter + step * static_cast<float>(i);
        const RectF row(card.X + 9.0f, cy - 11.0f, card.Width - 18.0f, 22.0f);
        if (m.hover == hoverBase + i) {
            fillRound(g, row, 8.0f, Color(22, 255, 255, 255));
        }
        const bool on = m.cfg && (m.cfg->*(toggles[i].member));
        drawText(g, m.fRow, toggles[i].label, RectF(card.X + 17.0f, cy - 11.0f, 186.0f, 22.0f),
                 Color(244, 235, 238, 246), StringAlignmentNear, StringAlignmentCenter, true);
        drawToggle(g, RectF(card.X + 203.0f, cy - 8.0f, 40.0f, 16.0f), on, ac);
    }
}

void drawSliderCard(Graphics& g, const MenuState& m, const RectF& card, const wchar_t* title,
                    const wchar_t* loLabel, const wchar_t* hiLabel, float t, bool active, int idx) {
    drawCard(g, card, 16.0f);
    drawText(g, m.fSliderTitle, title, RectF(card.X + 16.0f, card.Y + 8.0f, card.Width - 120.0f, 26.0f),
             Color(255, 245, 247, 252), StringAlignmentNear, StringAlignmentCenter);
    drawText(g, m.fTiny, sliderValueText(*m.cfg, idx),
             RectF(card.GetRight() - 110.0f, card.Y + 8.0f, 94.0f, 26.0f),
             col(blendRgb(0xB8C0D6, accentRgb(m.cfg), 0.45f), 245), StringAlignmentFar, StringAlignmentCenter);
    drawText(g, m.fSmall, loLabel, RectF(card.X + 16.0f, card.Y + 38.0f, 80.0f, 22.0f),
             Color(232, 205, 210, 224), StringAlignmentNear, StringAlignmentCenter);
    drawText(g, m.fSmall, hiLabel, RectF(card.GetRight() - 96.0f, card.Y + 38.0f, 80.0f, 22.0f),
             Color(232, 205, 210, 224), StringAlignmentFar, StringAlignmentCenter);
    float x1 = 0, x2 = 0, y = 0;
    sliderTrack(idx, x1, x2, y);
    drawSlider(g, x1, x2, y, t, active);
}

void drawApplyButton(Graphics& g, const MenuState& m) {
    const bool hover = m.hover == 20;
    const uint32_t ac = accentRgb(m.cfg);
    const RectF& r = kBtnApply;
    fillRoundStroke(g, r, 14.0f, hover ? 0x2d3240 : 0x1f2330,
                    hover ? col(blendRgb(0x96C8FF, ac, 0.6f), 255) : Color(205, 98, 105, 132), 1.3f);
    const std::wstring label = L"Apply Changes";
    const Gdiplus::SizeF ts = measure(g, m.fBigBtn, label);
    const float iconW = 24.0f, gap = 8.0f;
    const float sx = r.X + (r.Width - (iconW + gap + ts.Width)) * 0.5f;
    drawRocket(g, sx + iconW * 0.5f, r.Y + r.Height * 0.5f, 0.86f,
               Color(255, 244, 246, 251), col(0x232735));
    drawText(g, m.fBigBtn, label, RectF(sx + iconW + gap, r.Y - 1.0f, ts.Width + 18.0f, r.Height),
             Color(255, 247, 248, 253), StringAlignmentNear, StringAlignmentCenter);
}

void renderToast(Graphics& g, const MenuState& m) {
    if (m.toast.empty() || GetTickCount() > m.toastUntil) return;
    const Gdiplus::SizeF ts = measure(g, m.fSmallBold, m.toast);
    const float w = ts.Width + 30.0f, h = 28.0f;
    const RectF r(360.0f - w * 0.5f, 100.0f, w, h);
    fillRound(g, r, 14.0f, Color(235, 28, 32, 44));
    strokeRound(g, r, 14.0f, col(blendRgb(0x56CC8C, accentRgb(m.cfg), 0.35f), 230), 1.2f);
    drawText(g, m.fSmallBold, m.toast, r, Color(255, 226, 250, 236));
}

// --- Render: tabs ----------------------------------------------------------------

void renderMainTab(Graphics& g, const MenuState& m) {
    const Config& cfg = *m.cfg;
    const uint32_t ac = accentRgb(m.cfg);
    drawFeatureCard(g, m, RectF(165.0f, 98.0f, 261.0f, 412.0f), L"Main Features",
                    kMainToggles, kMainToggleCount, 200, 148.0f, 23.2f, 0);
    drawSliderCard(g, m, kMaxCard, L"Max Distance", L"0m", L"200m", sliderT(cfg, 0), m.hover == 300, 0);
    drawSliderCard(g, m, kOrthoCard, L"ORTHO", L"1.5", L"6.0", sliderT(cfg, 1), m.hover == 301, 1);

    // Quick Access card.
    drawCard(g, kHintsCard, 16.0f);
    drawText(g, m.fSliderTitle, L"Quick Access", RectF(kHintsCard.X + 16.0f, kHintsCard.Y + 8.0f, 200.0f, 26.0f),
             Color(255, 245, 247, 252), StringAlignmentNear, StringAlignmentCenter);
    struct QRow { const wchar_t* label; bool Config::* member; int hit; float cy; };
    const QRow qrows[2] = {
        {L"Quick Toggle", &Config::quickToggle, 216, 368.0f},
        {L"Quick Access Panel", &Config::quickPanel, 217, 390.0f},
    };
    for (const QRow& q : qrows) {
        if (m.hover == q.hit) fillRound(g, RectF(449.0f, q.cy - 11.0f, 257.0f, 22.0f), 8.0f, Color(22, 255, 255, 255));
        drawText(g, m.fRow, q.label, RectF(kHintsCard.X + 17.0f, q.cy - 11.0f, 186.0f, 22.0f),
                 Color(244, 235, 238, 246), StringAlignmentNear, StringAlignmentCenter);
        drawToggle(g, RectF(kHintsCard.X + 203.0f, q.cy - 8.0f, 40.0f, 16.0f), cfg.*(q.member), ac);
    }
    const std::wstring l1 = keyName(cfg.quickToggleKey) + L" quick toggle  /  " + keyName(cfg.panicKey) + L" panic";
    const std::wstring l2 = keyName(cfg.quickKey) + L" quick panel  /  " + keyName(cfg.menuKey) + L" menu";
    drawText(g, m.fTiny, l1, RectF(kHintsCard.X + 17.0f, 412.0f, 244.0f, 16.0f),
             Color(200, 178, 186, 204), StringAlignmentNear, StringAlignmentCenter);
    drawText(g, m.fTiny, l2, RectF(kHintsCard.X + 17.0f, 432.0f, 244.0f, 16.0f),
             Color(200, 178, 186, 204), StringAlignmentNear, StringAlignmentCenter);
    drawApplyButton(g, m);
}

void renderVisualsTab(Graphics& g, const MenuState& m) {
    const Config& cfg = *m.cfg;
    const uint32_t ac = accentRgb(m.cfg);

    // Left card: 19 visual feature toggles in a compact column.
    {
        const RectF card(165.0f, 98.0f, 261.0f, 412.0f);
        drawCard(g, card, 16.0f);
        drawPeople(g, card.X + 27.0f, card.Y + 24.0f, 0.82f, Color(235, 236, 240, 248));
        drawText(g, m.fHead, L"Visuals", RectF(card.X + 44.0f, card.Y + 10.0f, card.Width - 56.0f, 28.0f),
                 Color(255, 245, 247, 252), StringAlignmentNear, StringAlignmentCenter);
        for (int i = 0; i < kVisualToggleCount; ++i) {
            const float cy = kVisFirstCenter + kVisRowStep * static_cast<float>(i);
            const bool hov = m.hover == 220 + i;
            if (hov) {
                fillRound(g, RectF(card.X + 9.0f, cy - 9.5f, card.Width - 18.0f, 19.0f), 7.0f,
                          Color(22, 255, 255, 255));
            }
            const bool on = cfg.*(kVisualToggles[i].member);
            drawText(g, m.fSmall, kVisualToggles[i].label, RectF(card.X + 16.0f, cy - 9.5f, 190.0f, 19.0f),
                     on ? Color(246, 238, 242, 249) : Color(214, 196, 202, 218),
                     StringAlignmentNear, StringAlignmentCenter, true);
            drawToggle(g, RectF(card.X + 203.0f, cy - 7.0f, 40.0f, 14.0f), on, ac);
        }
    }

    // Right card: Adjustments — 9 compact sliders, tracer style and color swatches.
    drawCard(g, kAdjustCard, 16.0f);
    drawText(g, m.fSliderTitle, L"Adjustments", RectF(kAdjustCard.X + 16.0f, kAdjustCard.Y + 6.0f, 180.0f, 26.0f),
             Color(255, 245, 247, 252), StringAlignmentNear, StringAlignmentCenter);
    drawText(g, m.fTiny, L"20 features", RectF(kAdjustCard.GetRight() - 110.0f, kAdjustCard.Y + 6.0f, 94.0f, 26.0f),
             col(blendRgb(0xB8C0D6, ac, 0.45f), 235), StringAlignmentFar, StringAlignmentCenter);

    for (int row = 0; row < 9; ++row) {
        const int idx = kAdjustSliderIdx[row];
        const float top = kAdjustRowTop + kAdjustRowStep * static_cast<float>(row);
        const bool hot = m.hover == 300 + idx || m.draggingSlider == idx;
        if (hot) {
            fillRound(g, RectF(kAdjustCard.X + 6.0f, top - 2.0f, kAdjustCard.Width - 12.0f, 30.0f), 7.0f,
                      Color(20, 255, 255, 255));
        }
        drawText(g, m.fSmall, kAdjustSliderName[row], RectF(kAdjustCard.X + 17.0f, top - 3.0f, 150.0f, 18.0f),
                 Color(238, 228, 232, 242), StringAlignmentNear, StringAlignmentCenter, true);
        drawText(g, m.fTiny, sliderValueText(cfg, idx),
                 RectF(kAdjustCard.GetRight() - 104.0f, top - 3.0f, 88.0f, 18.0f),
                 col(blendRgb(0xB8C0D6, ac, 0.45f), 245), StringAlignmentFar, StringAlignmentCenter);
        drawSlider(g, kAdjustCard.X + 17.0f, kAdjustCard.GetRight() - 17.0f,
                   adjustTrackY(row), sliderT(cfg, idx), hot);
    }

    // Tracer style selector.
    drawText(g, m.fTiny, L"Style", kTracerStyleLabel, Color(190, 176, 184, 200),
             StringAlignmentNear, StringAlignmentCenter);
    for (int k = 0; k < 4; ++k) {
        const RectF b = tracerStyleBtn(k);
        const bool sel = cfg.tracerStyle == k;
        const bool hov = m.hover == 330 + k;
        fillRoundStroke(g, b, 7.0f, sel ? 0x2C3550 : (hov ? 0x252A3A : 0x1D2130),
                        sel ? col(ac, 240) : Color(170, 80, 86, 104), sel ? 1.3f : 1.0f);
        drawText(g, m.fTiny, kTracerStyleNames[k], b,
                 sel ? Color(255, 245, 247, 252) : Color(210, 190, 198, 212));
    }

    // Tracer color palette (used when Custom Tracer Colors is on).
    drawText(g, m.fTiny, L"Color", kTracerColorLabel, Color(190, 176, 184, 200),
             StringAlignmentNear, StringAlignmentCenter);
    for (int k = 0; k < kThemeSwatchCount; ++k) {
        const RectF sw = tracerColorSwatch(k);
        const uint32_t rgb = kThemeSwatches[k];
        fillRound(g, sw, 5.0f, col(rgb, cfg.tracerCustomColor ? 255 : 120));
        const bool sel = (cfg.tracerColor & 0xFFFFFFu) == rgb;
        const bool hov = m.hover == 334 + k;
        strokeRound(g, sw, 5.0f, sel ? Color(255, 255, 255, 255) : (hov ? col(rgb, 255) : Color(150, 20, 22, 30)),
                    sel ? 1.8f : 1.0f);
    }
    drawApplyButton(g, m);
}

void drawInputBox(Graphics& g, const MenuState& m, const RectF& r, const std::wstring& text,
                  const wchar_t* placeholder, bool focused) {
    const uint32_t ac = accentRgb(m.cfg);
    fillRound(g, r, 9.0f, Color(220, 20, 23, 33));
    strokeRound(g, r, 9.0f, focused ? col(ac, 235) : Color(170, 74, 80, 102), focused ? 1.4f : 1.0f);
    const bool empty = text.empty();
    drawText(g, m.fSmall, empty ? std::wstring(placeholder) : text,
             RectF(r.X + 10.0f, r.Y, r.Width - 20.0f, r.Height),
             empty ? Color(165, 150, 158, 178) : Color(245, 238, 242, 248),
             StringAlignmentNear, StringAlignmentCenter, true);
    if (focused && ((GetTickCount64() / 500) & 1) == 0) {
        const float tx = r.X + 10.0f + (empty ? 0.0f : measure(g, m.fSmall, text).Width);
        Gdiplus::Pen caret(col(ac, 255), 1.6f);
        g.DrawLine(&caret, tx + 1.0f, r.Y + 7.0f, tx + 1.0f, r.GetBottom() - 7.0f);
    }
}

bool isFriendFor(const Config& cfg, const std::wstring& name) {
    if (!cfg.friendMarkers || name.empty()) return false;
    for (const auto& f : cfg.friends) {
        if (_wcsicmp(f.c_str(), name.c_str()) == 0) return true;
    }
    return false;
}

const CustomLabel* labelFor(const Config& cfg, const std::wstring& name) {
    if (!cfg.customLabels) return nullptr;
    for (const auto& l : cfg.labels) {
        if (_wcsicmp(l.name.c_str(), name.c_str()) == 0) return &l;
    }
    return nullptr;
}

void renderPlayersTab(Graphics& g, const MenuState& m) {
    const Config& cfg = *m.cfg;
    const uint32_t ac = accentRgb(m.cfg);
    const RectF list(165.0f, 98.0f, 261.0f, 412.0f);
    drawCard(g, list, 16.0f);
    drawPeople(g, list.X + 26.0f, list.Y + 24.0f, 0.9f, Color(235, 236, 240, 248));
    drawText(g, m.fHead, L"Live Player List", RectF(list.X + 46.0f, list.Y + 10.0f, 200.0f, 28.0f),
             Color(255, 245, 247, 252), StringAlignmentNear, StringAlignmentCenter);
    drawInputBox(g, m, RectF(177.0f, 142.0f, 237.0f, 26.0f), m.playerQuery, L"Search players...",
                 m.inputFocus == 2);

    std::vector<const PlayerEsp*> rows;
    rows.reserve(m.snap.players.size());
    for (const auto& p : m.snap.players) {
        if (!m.playerQuery.empty() && !containsI(p.name, m.playerQuery)) continue;
        rows.push_back(&p);
    }
    const int sortMode = std::clamp(cfg.playerSort, 0, 2);
    std::sort(rows.begin(), rows.end(), [&](const PlayerEsp* a, const PlayerEsp* b) {
        if (a->local != b->local) return a->local;
        if (sortMode == 1) {
            const int c = _wcsicmp(a->name.c_str(), b->name.c_str());
            if (c != 0) return c < 0;
        } else if (sortMode == 2) {
            const bool ai = roleIsImpostor(a->role) && !a->dead;
            const bool bi = roleIsImpostor(b->role) && !b->dead;
            if (ai != bi) return ai;
            if (a->role != b->role) return a->role < b->role;
        }
        const float ax = a->pos.x - m.snap.cam.x, ay = a->pos.y - m.snap.cam.y;
        const float bx = b->pos.x - m.snap.cam.x, by = b->pos.y - m.snap.cam.y;
        return ax * ax + ay * ay < bx * bx + by * by;
    });

    if (rows.empty()) {
        drawText(g, m.fSmall, m.snap.inGame ? L"No players matched" : L"Not in a game",
                 RectF(list.X, list.Y + 190.0f, list.Width, 30.0f), Color(200, 160, 168, 184));
    } else {
        const int maxRows = std::min<int>(static_cast<int>(rows.size()), 14);
        for (int i = 0; i < maxRows; ++i) {
            const PlayerEsp& p = *rows[static_cast<size_t>(i)];
            const float cy = list.Y + 82.0f + 21.5f * static_cast<float>(i);
            const bool imp = roleIsImpostor(p.role) && !p.dead;
            const uint32_t rgb = p.local ? 0x35D07F
                : (p.dead ? 0x9AA0A6 : (imp ? 0xFF3B30 : (cfg.playerColors ? colorRgb(p.colorId) : 0xD8DEE9)));
            const bool fr = isFriendFor(cfg, p.name);
            const bool host = cfg.hostIndicator && m.snap.hostId >= 0 && p.pid == m.snap.hostId;
            const CustomLabel* cl = labelFor(cfg, p.name);
            if (p.local && cfg.localHighlight) {
                fillRound(g, RectF(list.X + 13.0f, cy - 10.0f, 235.0f, 20.0f), 6.0f, Color(46, 53, 208, 127));
                fillRound(g, RectF(list.X + 13.0f, cy - 8.0f, 3.0f, 16.0f), 1.5f, Color(235, 53, 208, 127));
            }
            fillRound(g, RectF(list.X + 18.0f, cy - 5.5f, 11.0f, 11.0f), 3.0f, col(rgb));
            std::wstring name;
            if (fr) name += L"\x2605 ";
            name += p.name.empty() ? L"???" : p.name;
            if (p.local) name += L" (you)";
            const Color ncol = p.dead ? Color(200, 176, 184, 196)
                                      : (fr ? Color(255, 170, 240, 255) : Color(244, 238, 242, 248));
            drawText(g, m.fSmall, name, RectF(list.X + 35.0f, cy - 10.5f, 100.0f, 21.0f), ncol,
                     StringAlignmentNear, StringAlignmentCenter, true);
            std::wstring right;
            Color rcol(215, 200, 206, 218);
            if (cl) { right = cl->label; rcol = Color(235, 205, 170, 255); }
            else if (cfg.playerStatus) {
                if (p.dead) { right = L"DEAD"; rcol = Color(200, 160, 168, 180); }
                else if (p.inVent) { right = L"VENT"; rcol = Color(235, 118, 208, 255); }
                else if (imp) { right = roleName(p.role); rcol = Color(255, 255, 96, 84); }
                else { right = roleName(p.role); rcol = Color(220, 150, 205, 228); }
            }
            if (host) {
                right = right.empty() ? L"HOST" : (L"HOST " + right);
                rcol = Color(255, 246, 200, 96);
            }
            drawText(g, m.fTiny, right, RectF(list.X + 134.0f, cy - 10.0f, 72.0f, 20.0f),
                     rcol, StringAlignmentFar, StringAlignmentCenter, true);
            const float dx = p.pos.x - m.snap.cam.x, dy = p.pos.y - m.snap.cam.y;
            wchar_t dist[32]{};
            swprintf(dist, 32, L"%.0fm", std::sqrt(dx * dx + dy * dy));
            drawText(g, m.fTiny, dist, RectF(list.X + 210.0f, cy - 10.0f, 34.0f, 20.0f),
                     Color(205, 160, 170, 186), StringAlignmentFar, StringAlignmentCenter);
        }
    }

    // List Options card.
    const RectF opt(439.0f, 100.0f, 276.0f, 204.0f);
    drawCard(g, opt, 16.0f);
    drawText(g, m.fSliderTitle, L"List Options", RectF(opt.X + 16.0f, opt.Y + 8.0f, 200.0f, 26.0f),
             Color(255, 245, 247, 252), StringAlignmentNear, StringAlignmentCenter);
    const wchar_t* sortLabels[3] = {L"Distance", L"Name", L"Role"};
    for (int i = 0; i < 3; ++i) {
        const RectF b(455.0f + 83.0f * static_cast<float>(i), 140.0f, 78.0f, 26.0f);
        const bool sel = cfg.playerSort == i;
        const bool hov = m.hover == 250 + i;
        if (sel) {
            fillRound(g, b, 9.0f, col(blendRgb(0x333A52, ac, 0.45f)));
            strokeRound(g, b, 9.0f, col(ac, 230), 1.2f);
        } else {
            fillRoundStroke(g, b, 9.0f, hov ? 0x2C3142 : 0x232736,
                            hov ? col(ac, 170) : Color(170, 80, 86, 104), 1.0f);
        }
        drawText(g, m.fTiny, sortLabels[i], b, sel ? Color(255, 245, 248, 255) : Color(220, 222, 228, 240));
    }
    for (int i = 0; i < kPlayerToggleCount; ++i) {
        const float cy = 190.0f + 24.0f * static_cast<float>(i);
        if (m.hover == 240 + i) fillRound(g, RectF(opt.X + 9.0f, cy - 11.0f, 258.0f, 22.0f), 8.0f, Color(22, 255, 255, 255));
        drawText(g, m.fRow, kPlayerToggles[i].label, RectF(opt.X + 17.0f, cy - 11.0f, 186.0f, 22.0f),
                 Color(244, 235, 238, 246), StringAlignmentNear, StringAlignmentCenter, true);
        drawToggle(g, RectF(opt.X + 203.0f, cy - 8.0f, 40.0f, 16.0f), cfg.*(kPlayerToggles[i].member), ac);
    }

    // Markers card.
    const RectF mk(439.0f, 312.0f, 276.0f, 152.0f);
    drawCard(g, mk, 16.0f);
    drawText(g, m.fSliderTitle, L"Markers", RectF(mk.X + 16.0f, mk.Y + 8.0f, 200.0f, 26.0f),
             Color(255, 245, 247, 252), StringAlignmentNear, StringAlignmentCenter);
    for (int i = 0; i < kMarkerToggleCount; ++i) {
        const float cy = 350.0f + 24.0f * static_cast<float>(i);
        if (m.hover == 245 + i) fillRound(g, RectF(mk.X + 9.0f, cy - 11.0f, 258.0f, 22.0f), 8.0f, Color(22, 255, 255, 255));
        drawText(g, m.fRow, kMarkerToggles[i].label, RectF(mk.X + 17.0f, cy - 11.0f, 186.0f, 22.0f),
                 Color(244, 235, 238, 246), StringAlignmentNear, StringAlignmentCenter, true);
        drawToggle(g, RectF(mk.X + 203.0f, cy - 8.0f, 40.0f, 16.0f), cfg.*(kMarkerToggles[i].member), ac);
    }
    drawText(g, m.fTiny, L"Friends: au-friends.txt", RectF(mk.X + 17.0f, 420.0f, 244.0f, 16.0f),
             Color(195, 174, 182, 200), StringAlignmentNear, StringAlignmentCenter);
    drawText(g, m.fTiny, L"Labels: Name=Label in au-labels.txt", RectF(mk.X + 17.0f, 439.0f, 244.0f, 16.0f),
             Color(195, 174, 182, 200), StringAlignmentNear, StringAlignmentCenter, true);
    drawApplyButton(g, m);
}

void renderGameModesTab(Graphics& g, const MenuState& m) {
    const Config& cfg = *m.cfg;
    const uint32_t ac = accentRgb(m.cfg);
    // Tools card.
    const RectF tools(165.0f, 98.0f, 261.0f, 412.0f);
    drawCard(g, tools, 16.0f);
    drawSpark(g, tools.X + 27.0f, tools.Y + 24.0f, 0.86f, Color(235, 236, 240, 248));
    drawText(g, m.fHead, L"Game Modes", RectF(tools.X + 44.0f, tools.Y + 10.0f, tools.Width - 56.0f, 28.0f),
             Color(255, 245, 247, 252), StringAlignmentNear, StringAlignmentCenter);

    auto actionBtn = [&](const RectF& r, const wchar_t* label, const Color& edge, bool hover) {
        fillRoundStroke(g, r, 13.0f, hover ? 0x2c3140 : 0x212533,
                        hover ? edge : Color(170, edge.GetR(), edge.GetG(), edge.GetB()), 1.3f);
        drawText(g, m.fBtn, label, r, Color(255, 246, 247, 252));
    };
    actionBtn(kBtnImpostor, L"Make me impostor", Color(255, 238, 176, 72), m.hover == 22);
    actionBtn(kBtnKillAll, L"Kill all", Color(255, 240, 92, 82), m.hover == 23);
    drawText(g, m.fTiny, L"Runs on Unity's main thread", RectF(kBtnKillAll.X, kBtnKillAll.GetBottom() + 4.0f, kBtnKillAll.Width, 16.0f),
             Color(185, 160, 168, 184));

    Gdiplus::Pen sep(Color(110, 76, 82, 104), 1.0f);
    g.DrawLine(&sep, tools.X + 16.0f, 258.0f, tools.GetRight() - 16.0f, 258.0f);

    for (int i = 0; i < kModeToggleCount; ++i) {
        const float cy = 272.0f + 26.0f * static_cast<float>(i);
        if (m.hover == 270 + i) fillRound(g, RectF(tools.X + 9.0f, cy - 12.0f, 241.0f, 24.0f), 8.0f, Color(22, 255, 255, 255));
        drawText(g, m.fRow, kModeToggles[i].label, RectF(tools.X + 17.0f, cy - 11.0f, 186.0f, 22.0f),
                 Color(244, 235, 238, 246), StringAlignmentNear, StringAlignmentCenter, true);
        drawToggle(g, RectF(tools.X + 203.0f, cy - 8.0f, 40.0f, 16.0f), cfg.*(kModeToggles[i].member), ac);
    }

    g.DrawLine(&sep, tools.X + 16.0f, 368.0f, tools.GetRight() - 16.0f, 368.0f);

    // Walk Speed slider: scales PlayerPhysics.Speed/GhostSpeed around the
    // value captured on apply; 1.00x restores the original speed.
    {
        const bool hot = m.hover == 314 || m.draggingSlider == 14;
        if (hot) fillRound(g, RectF(tools.X + 7.0f, 372.0f, 247.0f, 38.0f), 8.0f, Color(20, 255, 255, 255));
        drawText(g, m.fSmall, L"Walk Speed", RectF(tools.X + 17.0f, 376.0f, 140.0f, 20.0f),
                 Color(238, 228, 232, 242), StringAlignmentNear, StringAlignmentCenter, true);
        drawText(g, m.fTiny, sliderValueText(cfg, 14),
                 RectF(tools.GetRight() - 100.0f, 376.0f, 84.0f, 20.0f),
                 col(blendRgb(0xB8C0D6, ac, 0.45f), 245), StringAlignmentFar, StringAlignmentCenter);
        float wx1 = 0, wx2 = 0, wy = 0;
        sliderTrack(14, wx1, wx2, wy);
        drawSlider(g, wx1, wx2, wy, sliderT(cfg, 14), hot);
    }

    wchar_t pbuf[96]{};
    if (cfg.perfMonitor) swprintf(pbuf, 96, L"%.0f FPS   %.2f ms   %u MB", m.stats.fps, m.stats.frameMs, m.stats.memMb);
    else wcscpy(pbuf, L"Performance monitor off");
    drawText(g, m.fTiny, pbuf, RectF(tools.X + 17.0f, 420.0f, 228.0f, 18.0f),
             Color(195, 174, 182, 200), StringAlignmentNear, StringAlignmentCenter);
    wchar_t hbuf[64]{};
    swprintf(hbuf, 64, L"Match history: %d recorded", static_cast<int>(m.history.size()));
    drawText(g, m.fTiny, hbuf, RectF(tools.X + 17.0f, 438.0f, 228.0f, 18.0f),
             Color(195, 174, 182, 200), StringAlignmentNear, StringAlignmentCenter);
    drawText(g, m.fTiny, L"Reads stay on the external overlay", RectF(tools.X + 17.0f, 456.0f, 228.0f, 18.0f),
             Color(170, 160, 168, 184), StringAlignmentNear, StringAlignmentCenter);

    // Notifications card.
    drawCard(g, kNotifyCard, 16.0f);
    drawText(g, m.fSliderTitle, L"Notifications", RectF(kNotifyCard.X + 16.0f, kNotifyCard.Y + 8.0f, 200.0f, 26.0f),
             Color(255, 245, 247, 252), StringAlignmentNear, StringAlignmentCenter);
    for (int i = 0; i < kNotifyToggleCount; ++i) {
        const float cy = kNotifyCard.Y + 42.0f + 22.0f * static_cast<float>(i);
        if (m.hover == 280 + i) fillRound(g, RectF(kNotifyCard.X + 9.0f, cy - 10.5f, 258.0f, 21.0f), 8.0f, Color(22, 255, 255, 255));
        drawText(g, m.fRow, kNotifyToggles[i].label, RectF(kNotifyCard.X + 17.0f, cy - 10.5f, 186.0f, 21.0f),
                 Color(244, 235, 238, 246), StringAlignmentNear, StringAlignmentCenter, true);
        drawToggle(g, RectF(kNotifyCard.X + 203.0f, cy - 8.0f, 40.0f, 16.0f), cfg.*(kNotifyToggles[i].member), ac);
    }
    {
        const float lx = kNotifyCard.X + 16.0f;
        drawText(g, m.fSmall, L"Toast duration", RectF(lx, kNotifyCard.Y + 166.0f, 130.0f, 20.0f),
                 Color(232, 235, 238, 246), StringAlignmentNear, StringAlignmentCenter);
        drawText(g, m.fTiny, sliderValueText(cfg, 6),
                 RectF(kNotifyCard.GetRight() - 96.0f, kNotifyCard.Y + 166.0f, 80.0f, 20.0f),
                 col(blendRgb(0xB8C0D6, ac, 0.45f), 245), StringAlignmentFar, StringAlignmentCenter);
        float x1 = 0, x2 = 0, y = 0;
        sliderTrack(6, x1, x2, y);
        drawSlider(g, x1, x2, y, sliderT(cfg, 6), m.hover == 306 || m.draggingSlider == 6);
    }

    // Match History card.
    drawCard(g, kHistoryCard, 16.0f);
    drawText(g, m.fSliderTitle, L"Match History", RectF(kHistoryCard.X + 16.0f, kHistoryCard.Y + 8.0f, 200.0f, 26.0f),
             Color(255, 245, 247, 252), StringAlignmentNear, StringAlignmentCenter);
    if (m.history.empty()) {
        drawText(g, m.fSmall, L"No matches recorded yet", RectF(kHistoryCard.X, kHistoryCard.Y + 54.0f, kHistoryCard.Width, 26.0f),
                 Color(185, 160, 168, 184));
        drawText(g, m.fTiny, L"Saved to au-history.tsv when a round ends", RectF(kHistoryCard.X, kHistoryCard.Y + 86.0f, kHistoryCard.Width, 18.0f),
                 Color(160, 150, 158, 176));
    } else {
        int shown = 0;
        for (auto it = m.history.rbegin(); it != m.history.rend() && shown < 4; ++it, ++shown) {
            const float y = kHistoryCard.Y + 38.0f + 22.0f * static_cast<float>(shown);
            const MatchRecord& r = *it;
            wchar_t dur[32]{};
            swprintf(dur, 32, L"%02d:%02d", r.seconds / 60, r.seconds % 60);
            const Color tc(230, 234, 238, 246);
            drawText(g, m.fTiny, r.when, RectF(kHistoryCard.X + 14.0f, y, 84.0f, 18.0f), tc, StringAlignmentNear, StringAlignmentCenter, true);
            drawText(g, m.fTiny, dur, RectF(kHistoryCard.X + 96.0f, y, 44.0f, 18.0f), Color(210, 176, 184, 200), StringAlignmentNear, StringAlignmentCenter);
            wchar_t pl[24]{};
            swprintf(pl, 24, L"%dp", r.players);
            drawText(g, m.fTiny, pl, RectF(kHistoryCard.X + 138.0f, y, 28.0f, 18.0f), Color(210, 176, 184, 200), StringAlignmentNear, StringAlignmentCenter);
            const Color rc = roleIsImpostor(r.role) ? Color(255, 255, 96, 84) : Color(220, 150, 215, 240);
            drawText(g, m.fTiny, roleName(r.role), RectF(kHistoryCard.X + 164.0f, y, 64.0f, 18.0f), rc, StringAlignmentNear, StringAlignmentCenter, true);
            wchar_t tk[16]{};
            swprintf(tk, 16, L"%d%%", r.taskPct);
            drawText(g, m.fTiny, tk, RectF(kHistoryCard.GetRight() - 46.0f, y, 34.0f, 18.0f), Color(235, 118, 208, 255), StringAlignmentFar, StringAlignmentCenter);
        }
    }
    drawApplyButton(g, m);
}

const wchar_t* gameStateName(uint8_t gs) {
    switch (gs) {
        case 0: return L"NotJoined";
        case 1: return L"Lobby";
        case 2: return L"Round";
        case 3: return L"Ended";
        default: return L"Unknown";
    }
}

void renderHostTab(Graphics& g, const MenuState& m) {
    const Config& cfg = *m.cfg;
    const uint32_t ac = accentRgb(m.cfg);
    const RectF lobby(165.0f, 98.0f, 261.0f, 412.0f);
    drawCard(g, lobby, 16.0f);
    drawStar(g, lobby.X + 27.0f, lobby.Y + 24.0f, 0.9f, Color(235, 236, 240, 248));
    drawText(g, m.fHead, L"Lobby", RectF(lobby.X + 44.0f, lobby.Y + 10.0f, lobby.Width - 56.0f, 28.0f),
             Color(255, 245, 247, 252), StringAlignmentNear, StringAlignmentCenter);
    if (!cfg.lobbyInfo) {
        drawText(g, m.fSmall, L"Lobby Information disabled", RectF(lobby.X, lobby.Y + 180.0f, lobby.Width, 26.0f),
                 Color(185, 160, 168, 184));
    } else {
        const PlayerEsp* local = nullptr;
        for (const auto& p : m.snap.players) if (p.local) { local = &p; break; }
        struct InfoRow { const wchar_t* label; std::wstring value; Color vc; };
        std::vector<InfoRow> rows;
        rows.push_back({L"Session", m.snap.inGame ? L"in game" : L"not in game",
                        m.snap.inGame ? Color(255, 109, 224, 164) : Color(225, 240, 190, 96)});
        rows.push_back({L"Game State", gameStateName(m.snap.gameState), Color(240, 234, 238, 246)});
        rows.push_back({L"Lobby Role", m.snap.isHost ? L"Host" : (m.snap.hostId >= 0 ? L"Client" : L"-"),
                        m.snap.isHost ? Color(255, 246, 200, 96) : Color(240, 210, 220, 235)});
        rows.push_back({L"Host ID", std::to_wstring(m.snap.hostId), Color(225, 205, 212, 226)});
        rows.push_back({L"Client ID", std::to_wstring(m.snap.clientId), Color(225, 205, 212, 226)});
        rows.push_back({L"Players", std::to_wstring(m.players) + L" / 15", Color(240, 234, 238, 246)});
        rows.push_back({L"In Meeting", m.snap.inMeeting ? L"yes" : L"no",
                        m.snap.inMeeting ? Color(255, 255, 196, 84) : Color(220, 190, 198, 212)});
        wchar_t tb[32]{};
        swprintf(tb, 32, L"%02u:%02u", m.stats.matchSec / 60, m.stats.matchSec % 60);
        rows.push_back({L"Match Time", tb, Color(240, 234, 238, 246)});
        swprintf(tb, 32, L"%02u:%02u", m.stats.uptimeSec / 60, m.stats.uptimeSec % 60);
        rows.push_back({L"Session Uptime", tb, Color(220, 190, 198, 212)});
        rows.push_back({L"Local Role", local ? std::wstring(roleName(local->role)) : L"-",
                        local && roleIsImpostor(local->role) ? Color(255, 255, 96, 84) : Color(240, 190, 220, 240)});
        rows.push_back({L"Local Player", local ? (local->name.empty() ? L"???" : local->name) : L"-", Color(240, 234, 238, 246)});
        rows.push_back({L"Pid / Attached", m.attached ? std::to_wstring(m.stats.pid) + L"  (attached)" : L"not attached",
                        m.attached ? Color(225, 109, 224, 164) : Color(225, 240, 150, 120)});
        for (size_t i = 0; i < rows.size(); ++i) {
            const float cy = lobby.Y + 50.0f + 26.0f * static_cast<float>(i);
            drawText(g, m.fSmall, rows[i].label, RectF(lobby.X + 17.0f, cy - 10.0f, 106.0f, 20.0f),
                     Color(195, 176, 184, 198), StringAlignmentNear, StringAlignmentCenter);
            drawText(g, m.fSmall, rows[i].value, RectF(lobby.X + 118.0f, cy - 10.0f, 126.0f, 20.0f),
                     rows[i].vc, StringAlignmentFar, StringAlignmentCenter, true);
        }
    }

    const RectF opt(439.0f, 100.0f, 276.0f, 172.0f);
    drawCard(g, opt, 16.0f);
    drawText(g, m.fSliderTitle, L"Host Options", RectF(opt.X + 16.0f, opt.Y + 8.0f, 200.0f, 26.0f),
             Color(255, 245, 247, 252), StringAlignmentNear, StringAlignmentCenter);
    for (int i = 0; i < kHostToggleCount; ++i) {
        const float cy = 142.0f + 25.0f * static_cast<float>(i);
        if (m.hover == 290 + i) fillRound(g, RectF(opt.X + 9.0f, cy - 11.0f, 258.0f, 22.0f), 8.0f, Color(22, 255, 255, 255));
        drawText(g, m.fRow, kHostToggles[i].label, RectF(opt.X + 17.0f, cy - 11.0f, 186.0f, 22.0f),
                 Color(244, 235, 238, 246), StringAlignmentNear, StringAlignmentCenter, true);
        drawToggle(g, RectF(opt.X + 203.0f, cy - 8.0f, 40.0f, 16.0f), cfg.*(kHostToggles[i].member), ac);
    }

    const RectF lbl(439.0f, 282.0f, 276.0f, 182.0f);
    drawCard(g, lbl, 16.0f);
    drawText(g, m.fSliderTitle, L"Player Labels", RectF(lbl.X + 16.0f, lbl.Y + 8.0f, 200.0f, 26.0f),
             Color(255, 245, 247, 252), StringAlignmentNear, StringAlignmentCenter);
    if (cfg.customLabels && !cfg.labels.empty()) {
        int n = std::min<int>(static_cast<int>(cfg.labels.size()), 5);
        for (int i = 0; i < n; ++i) {
            const float y = lbl.Y + 40.0f + 20.0f * static_cast<float>(i);
            const std::wstring line = cfg.labels[static_cast<size_t>(i)].name + L"  >  " + cfg.labels[static_cast<size_t>(i)].label;
            drawText(g, m.fTiny, line, RectF(lbl.X + 17.0f, y, 244.0f, 18.0f),
                     Color(240, 225, 205, 255), StringAlignmentNear, StringAlignmentCenter, true);
        }
    } else {
        drawText(g, m.fSmall, cfg.customLabels ? L"No labels loaded" : L"Custom Player Labels off",
                 RectF(lbl.X + 17.0f, lbl.Y + 40.0f, 244.0f, 22.0f), Color(185, 160, 168, 184), StringAlignmentNear, StringAlignmentCenter);
        drawText(g, m.fTiny, L"Label file: au-labels.txt", RectF(lbl.X + 17.0f, lbl.Y + 70.0f, 244.0f, 18.0f),
                 Color(190, 174, 182, 200), StringAlignmentNear, StringAlignmentCenter);
        drawText(g, m.fTiny, L"Format: PlayerName=Label", RectF(lbl.X + 17.0f, lbl.Y + 90.0f, 244.0f, 18.0f),
                 Color(190, 174, 182, 200), StringAlignmentNear, StringAlignmentCenter);
    }
    wchar_t fb[96]{};
    swprintf(fb, 96, L"Friends %d   Labels %d", static_cast<int>(cfg.friends.size()), static_cast<int>(cfg.labels.size()));
    drawText(g, m.fTiny, fb, RectF(lbl.X + 17.0f, lbl.Y + 146.0f, 244.0f, 18.0f),
             Color(175, 150, 158, 176), StringAlignmentNear, StringAlignmentCenter);
    drawText(g, m.fTiny, L"Friends: au-friends.txt (one name per line)", RectF(lbl.X + 17.0f, lbl.Y + 162.0f, 244.0f, 14.0f),
             Color(160, 140, 148, 168), StringAlignmentNear, StringAlignmentCenter, true);
    drawApplyButton(g, m);
}

// --- Render: settings tab --------------------------------------------------------

const wchar_t* kSettingsLabels[kRowCount] = {
    L"Save Configurations", L"Load Configurations", L"Reset Settings", L"Config Profiles",
    L"Custom Keybinds", L"Menu Position", L"Menu Animations", L"Startup Animation",
    L"Custom Loading Screen", L"Minimize Menu", L"Panic Hide", L"Performance Mode",
    L"Mod Version Display", L"Debug Information",
};

bool* settingsTogglePtr(Config& cfg, int row) {
    switch (row) {
        case kRowMenuAnim: return &cfg.menuAnim;
        case kRowStartupAnim: return &cfg.startupAnim;
        case kRowLoadingScreen: return &cfg.loadingScreen;
        case kRowPerfMode: return &cfg.perfMode;
        case kRowVersion: return &cfg.showVersion;
        case kRowDebug: return &cfg.debugInfo;
        default: return nullptr;
    }
}

void renderSettingsTab(Graphics& g, const MenuState& m) {
    const Config& cfg = *m.cfg;
    const uint32_t ac = accentRgb(m.cfg);
    const RectF card(165.0f, 98.0f, 261.0f, 412.0f);
    drawCard(g, card, 16.0f);
    drawGear(g, card.X + 27.0f, card.Y + 24.0f, 0.98f, Color(235, 236, 240, 248));
    drawText(g, m.fHead, L"Settings", RectF(card.X + 44.0f, card.Y + 10.0f, card.Width - 56.0f, 28.0f),
             Color(255, 245, 247, 252), StringAlignmentNear, StringAlignmentCenter);

    for (int i = 0; i < kRowCount; ++i) {
        const RectF row = settingsRowRect(i);
        const float cy = row.Y + row.Height * 0.5f;
        if (m.hover == 500 + i) fillRound(g, row, 8.0f, Color(24, 255, 255, 255));
        drawText(g, m.fRow, kSettingsLabels[i], RectF(card.X + 17.0f, cy - 11.0f, 186.0f, 22.0f),
                 Color(244, 235, 238, 246), StringAlignmentNear, StringAlignmentCenter, true);
        bool* tg = settingsTogglePtr(*m.cfg, i);
        if (tg) {
            drawToggle(g, RectF(card.GetRight() - 54.0f, cy - 8.0f, 40.0f, 16.0f), *tg, ac);
        } else {
            std::wstring right;
            switch (i) {
                case kRowSaveCfg: right = L"save"; break;
                case kRowLoadCfg: right = L"load"; break;
                case kRowResetCfg: right = L"defaults"; break;
                case kRowProfiles: right = L"open  >"; break;
                case kRowKeybinds: right = L"open  >"; break;
                case kRowMenuPos: right = L"center"; break;
                case kRowMinimize: right = L"tray"; break;
                case kRowPanic: right = keyName(cfg.panicKey); break;
                default: break;
            }
            drawText(g, m.fTiny, right, RectF(card.GetRight() - 104.0f, cy - 10.0f, 92.0f, 20.0f),
                     col(blendRgb(0x8E96AE, ac, 0.45f), 240), StringAlignmentFar, StringAlignmentCenter, true);
        }
    }

    // Sliders card.
    drawCard(g, kSettingsSliderCard, 16.0f);
    drawText(g, m.fSliderTitle, L"Interface", RectF(kSettingsSliderCard.X + 16.0f, kSettingsSliderCard.Y + 8.0f, 200.0f, 26.0f),
             Color(255, 245, 247, 252), StringAlignmentNear, StringAlignmentCenter);
    const wchar_t* sl[4] = {L"UI Scale", L"UI Transparency", L"Blur Strength", L"FPS Limit"};
    for (int i = 0; i < 4; ++i) {
        const float top = kSettingsSliderCard.Y + 36.0f + 44.0f * static_cast<float>(i);
        drawText(g, m.fSmall, sl[i], RectF(kSettingsSliderCard.X + 16.0f, top, 140.0f, 20.0f),
                 Color(232, 235, 238, 246), StringAlignmentNear, StringAlignmentCenter);
        drawText(g, m.fTiny, sliderValueText(cfg, 2 + i),
                 RectF(kSettingsSliderCard.X + 148.0f, top, kSettingsSliderCard.Width - 164.0f, 20.0f),
                 col(blendRgb(0xB8C0D6, ac, 0.45f), 245), StringAlignmentFar, StringAlignmentCenter);
        float x1 = 0, x2 = 0, y = 0;
        sliderTrack(2 + i, x1, x2, y);
        drawSlider(g, x1, x2, y, sliderT(cfg, 2 + i), m.hover == 302 + i || m.draggingSlider == 2 + i);
    }

    // Theme editor.
    drawCard(g, kThemeCard, 16.0f);
    drawText(g, m.fSmallBold, L"Theme Editor", RectF(kThemeCard.X + 16.0f, kThemeCard.Y + 5.0f, 160.0f, 24.0f),
             Color(250, 240, 243, 250), StringAlignmentNear, StringAlignmentCenter);
    {
        wchar_t hex[16]{};
        swprintf(hex, 16, L"#%06X", static_cast<unsigned>(cfg.themeAccent & 0xFFFFFFu));
        drawText(g, m.fTiny, hex, RectF(kThemeCard.GetRight() - 96.0f, kThemeCard.Y + 5.0f, 80.0f, 24.0f),
                 Color(200, 176, 184, 200), StringAlignmentFar, StringAlignmentCenter);
    }
    for (int i = 0; i < kThemeSwatchCount; ++i) {
        const RectF sw(kThemeCard.X + 16.0f + 31.43f * static_cast<float>(i), kThemeCard.Y + 34.0f, 24.0f, 20.0f);
        const bool sel = (cfg.themeAccent & 0xFFFFFFu) == kThemeSwatches[i];
        if (m.hover == 420 + i) strokeRound(g, RectF(sw.X - 2.0f, sw.Y - 2.0f, sw.Width + 4.0f, sw.Height + 4.0f), 6.0f,
                                            Color(160, 255, 255, 255), 1.2f);
        fillRound(g, sw, 5.0f, col(kThemeSwatches[i], 255));
        if (sel) strokeRound(g, RectF(sw.X - 1.0f, sw.Y - 1.0f, sw.Width + 2.0f, sw.Height + 2.0f), 6.0f,
                             Color(255, 255, 255, 255), 1.8f);
    }

    // Update checker.
    drawCard(g, kUpdateCard, 16.0f);
    drawText(g, m.fSmallBold, L"Update Checker", RectF(kUpdateCard.X + 16.0f, kUpdateCard.Y + 5.0f, 160.0f, 24.0f),
             Color(250, 240, 243, 250), StringAlignmentNear, StringAlignmentCenter);
    drawText(g, m.fTiny, m.updateStatus, RectF(kUpdateCard.X + 16.0f, kUpdateCard.Y + 30.0f, kUpdateCard.Width - 104.0f, 24.0f),
             m.updateAvail ? Color(255, 255, 208, 96) : Color(205, 176, 184, 202),
             StringAlignmentNear, StringAlignmentCenter, true);
    {
        const RectF b(kUpdateCard.GetRight() - 84.0f, kUpdateCard.Y + 16.0f, 68.0f, 26.0f);
        const bool hov = m.hover == 430;
        fillRoundStroke(g, b, 9.0f, hov ? 0x2E3344 : 0x242838,
                        hov ? col(ac, 220) : Color(170, 80, 86, 104), 1.1f);
        drawText(g, m.fTiny, L"Check", b, Color(245, 238, 242, 248));
    }
    drawApplyButton(g, m);
}

// --- Render: panels ---------------------------------------------------------------

void renderKeybindPanel(Graphics& g, const MenuState& m) {
    const Config& cfg = *m.cfg;
    const uint32_t ac = accentRgb(m.cfg);
    const RectF p = kProfilePanelRect;
    fillRound(g, RectF(p.X + 2, p.Y + 4, p.Width, p.Height), 16.0f, Color(150, 0, 0, 0));
    drawCard(g, p, 16.0f);
    drawGear(g, p.X + 29.0f, p.Y + 26.0f, 1.0f, Color(235, 236, 240, 248));
    drawText(g, m.fHead, L"Custom Keybinds", RectF(p.X + 48.0f, p.Y + 10.0f, 260.0f, 32.0f),
             Color(255, 245, 247, 252), StringAlignmentNear, StringAlignmentCenter);
    drawText(g, m.fTiny, L"Click a binding, then press a key. Esc cancels.",
             RectF(p.X + 48.0f, p.Y + 38.0f, 420.0f, 18.0f), Color(195, 174, 182, 200),
             StringAlignmentNear, StringAlignmentCenter);

    for (int i = 0; i < kKeyBindCount; ++i) {
        const RectF row(185.0f, 182.0f + 48.0f * static_cast<float>(i) - 19.0f, 510.0f, 38.0f);
        const bool waiting = m.rebind == i;
        const bool hov = m.hover == 600 + i;
        fillRoundStroke(g, row, 10.0f, waiting ? 0x2A3042 : (hov ? 0x2A2F40 : 0x1F2331),
                        waiting ? col(ac, 240) : (hov ? col(ac, 150) : Color(160, 74, 80, 102)), waiting ? 1.4f : 1.0f);
        drawText(g, m.fRow, kKeyBinds[i].label, RectF(row.X + 16.0f, row.Y, 220.0f, row.Height),
                 Color(244, 235, 238, 246), StringAlignmentNear, StringAlignmentCenter);
        const RectF keyBox(row.GetRight() - 150.0f, row.Y + 5.0f, 136.0f, row.Height - 10.0f);
        fillRound(g, keyBox, 8.0f, waiting ? col(blendRgb(0x2A3042, ac, 0.35f)) : Color(255, 28, 32, 44));
        strokeRound(g, keyBox, 8.0f, waiting ? col(ac, 230) : Color(180, 96, 104, 130), 1.0f);
        drawText(g, m.fSmallBold, waiting ? L"Press a key..." : keyName(cfg.*(kKeyBinds[i].member)), keyBox,
                 waiting ? Color(255, 245, 248, 255) : Color(235, 238, 244, 252));
    }
    {
        const RectF done(589.0f, 462.0f, 108.0f, 34.0f);
        const bool hov = m.hover == 650;
        fillRoundStroke(g, done, 10.0f, hov ? 0x2E3344 : 0x242838,
                        hov ? col(ac, 220) : Color(170, 80, 86, 104), 1.1f);
        drawText(g, m.fBtn, L"Done", done, Color(246, 244, 248, 254));
    }
}

void refreshProfiles(MenuState& m) {
    if (!m.cfgPath) return;
    m.profiles = listProfiles(*m.cfgPath);
    if (m.profileSel >= static_cast<int>(m.profiles.size())) m.profileSel = static_cast<int>(m.profiles.size()) - 1;
}

void renderProfilePanel(Graphics& g, const MenuState& m) {
    const uint32_t ac = accentRgb(m.cfg);
    const RectF p = kProfilePanelRect;
    fillRound(g, RectF(p.X + 2, p.Y + 4, p.Width, p.Height), 16.0f, Color(150, 0, 0, 0));
    drawCard(g, p, 16.0f);
    drawStar(g, p.X + 29.0f, p.Y + 26.0f, 0.86f, Color(235, 236, 240, 248));
    drawText(g, m.fHead, L"Config Profiles", RectF(p.X + 48.0f, p.Y + 10.0f, 260.0f, 32.0f),
             Color(255, 245, 247, 252), StringAlignmentNear, StringAlignmentCenter);

    const int n = std::min<int>(static_cast<int>(m.profiles.size()), 8);
    if (n == 0) {
        drawText(g, m.fSmall, L"No profiles saved yet", RectF(185.0f, 170.0f, 300.0f, 40.0f),
                 Color(185, 160, 168, 184), StringAlignmentNear, StringAlignmentCenter);
    }
    for (int i = 0; i < n; ++i) {
        const RectF r(185.0f, 170.0f + 26.0f * static_cast<float>(i), 300.0f, 24.0f);
        const bool sel = m.profileSel == i;
        const bool hov = m.hover == 660 + i;
        if (sel) {
            fillRound(g, r, 8.0f, col(blendRgb(0x333A52, ac, 0.45f)));
            strokeRound(g, r, 8.0f, col(ac, 225), 1.1f);
        } else if (hov) {
            fillRound(g, r, 8.0f, Color(26, 255, 255, 255));
        }
        drawText(g, m.fSmall, m.profiles[static_cast<size_t>(i)], RectF(r.X + 10.0f, r.Y, r.Width - 20.0f, r.Height),
                 sel ? Color(255, 245, 248, 255) : Color(228, 232, 240, 248),
                 StringAlignmentNear, StringAlignmentCenter, true);
    }

    drawText(g, m.fTiny, L"Profile name (new or selected)", RectF(185.0f, 364.0f, 300.0f, 20.0f),
             Color(195, 174, 182, 200), StringAlignmentNear, StringAlignmentCenter);
    drawInputBox(g, m, RectF(185.0f, 388.0f, 300.0f, 30.0f), m.profileName, L"Profile name...", m.inputFocus == 3);

    struct PBtn { const wchar_t* label; float x; int hit; bool accent; };
    const PBtn btns[3] = {
        {L"Save", 185.0f, 670, true},
        {L"Load", 285.0f, 671, false},
        {L"Delete", 385.0f, 672, false},
    };
    for (const PBtn& b : btns) {
        const RectF r(b.x, 430.0f, 92.0f, 32.0f);
        const bool hov = m.hover == b.hit;
        const Color edge = b.accent ? col(ac, 220) : Color(170, 80, 86, 104);
        fillRoundStroke(g, r, 10.0f, b.accent ? (hov ? 0x2F3548 : 0x262C3E) : (hov ? 0x2C3142 : 0x222636),
                        hov ? (b.accent ? col(ac, 255) : col(ac, 200)) : edge, 1.1f);
        drawText(g, m.fSmallBold, b.label, r, b.accent ? Color(255, 245, 248, 255) : Color(232, 236, 244, 250));
    }
    {
        const RectF done(589.0f, 462.0f, 108.0f, 34.0f);
        const bool hov = m.hover == 673;
        fillRoundStroke(g, done, 10.0f, hov ? 0x2E3344 : 0x242838,
                        hov ? col(ac, 220) : Color(170, 80, 86, 104), 1.1f);
        drawText(g, m.fBtn, L"Done", done, Color(246, 244, 248, 254));
    }

    const float hx = 520.0f;
    const wchar_t* hints[5] = {
        L"Profiles hold the full config.",
        L"Stored beside au-cheat.cfg as",
        L"au-profile-<name>.cfg",
        L"Max 24 chars: letters, digits,",
        L"space, dash and underscore.",
    };
    for (int i = 0; i < 5; ++i) {
        drawText(g, m.fTiny, hints[i], RectF(hx, 180.0f + 22.0f * static_cast<float>(i), 178.0f, 18.0f),
                 Color(180, 168, 176, 194), StringAlignmentNear, StringAlignmentCenter, true);
    }
}

// --- Render: quick access panel ---------------------------------------------------

void renderQuickPanel(Graphics& g, const MenuState& m) {
    const Config& cfg = *m.cfg;
    const uint32_t ac = accentRgb(m.cfg);
    GraphicsPath win;
    addRound(win, RectF(0.0f, 0.0f, static_cast<float>(kQuickW), static_cast<float>(kQuickH)), 16.0f);
    g.SetClip(&win);
    Gdiplus::LinearGradientBrush bg(PointF(0, 0), PointF(120.0f, static_cast<float>(kQuickH)),
                                    Color(255, 30, 33, 45), Color(255, 12, 14, 20));
    g.FillRectangle(&bg, 0, 0, kQuickW, kQuickH);
    const uint32_t glow = blendRgb(0x4A7CE2, ac, 0.6f);
    softGlow(g, 40.0f, 10.0f, 190.0f, 120.0f, col(glow, 70), col(glow, 0));
    softGlow(g, 260.0f, 290.0f, 180.0f, 120.0f, col(glow, 40), col(glow, 0));
    g.ResetClip();
    strokeRound(g, RectF(0.8f, 0.8f, kQuickW - 1.6f, kQuickH - 1.6f), 16.0f,
                col(blendRgb(0x60667E, ac, 0.25f), 190), 1.5f);

    // Header.
    softGlow(g, 22.0f, 22.0f, 12.0f, 12.0f, col(ac, 90), col(ac, 0));
    Gdiplus::SolidBrush dot(col(cfg.master ? ac : 0x7A8298, 255));
    g.FillEllipse(&dot, 17.0f, 17.0f, 9.0f, 9.0f);
    drawText(g, m.fHead, L"Quick Panel", RectF(34.0f, 6.0f, 170.0f, 32.0f),
             Color(255, 245, 247, 252), StringAlignmentNear, StringAlignmentCenter);
    drawText(g, m.fTiny, cfg.master ? L"ESP ACTIVE" : L"ESP OFF",
             RectF(kQuickW - 98.0f, 10.0f, 84.0f, 24.0f),
             cfg.master ? Color(255, 109, 224, 164) : Color(210, 176, 184, 196),
             StringAlignmentFar, StringAlignmentCenter);
    Gdiplus::Pen sep(Color(120, 76, 82, 104), 1.0f);
    g.DrawLine(&sep, 14.0f, 44.0f, kQuickW - 14.0f, 44.0f);

    for (int i = 0; i < kQuickToggleCount; ++i) {
        const RectF row = quickRowRect(i);
        const float cy = row.Y + row.Height * 0.5f;
        if (m.hover == 700 + i) fillRound(g, row, 8.0f, Color(26, 255, 255, 255));
        drawText(g, m.fRow, kQuickToggles[i].label, RectF(row.X + 8.0f, cy - 12.0f, 210.0f, 24.0f),
                 Color(244, 235, 238, 246), StringAlignmentNear, StringAlignmentCenter, true);
        drawToggle(g, RectF(row.GetRight() - 48.0f, cy - 8.0f, 40.0f, 16.0f),
                   cfg.*(kQuickToggles[i].member), ac);
    }

    g.DrawLine(&sep, 14.0f, 232.0f, kQuickW - 14.0f, 232.0f);

    struct QBtn { RectF r; const wchar_t* label; int hit; Color edge; uint32_t fill; Color ink; };
    const QBtn bs[3] = {
        {kQuickOpen, L"Open Menu", 710, col(ac, 220), 0x252B3C, Color(255, 245, 248, 255)},
        {kQuickPanic, L"Panic", 711, Color(220, 240, 92, 82), 0x2A1F22, Color(255, 255, 170, 160)},
        {kQuickClose, L"Close", 712, Color(180, 96, 104, 124), 0x222636, Color(235, 232, 236, 244)},
    };
    for (const QBtn& b : bs) {
        const bool hov = m.hover == b.hit;
        fillRoundStroke(g, b.r, 10.0f, hov ? 0x323749 : b.fill, hov ? Color(255, b.edge.GetR(), b.edge.GetG(), b.edge.GetB()) : b.edge, 1.2f);
        drawText(g, m.fSmallBold, b.label, b.r, b.ink);
    }
}

// --- Render: boot screen -----------------------------------------------------------

void renderBoot(Graphics& g, const MenuState& m, int pw, int ph) {
    const Config& cfg = *m.cfg;
    const uint32_t ac = accentRgb(m.cfg);
    GraphicsPath win;
    addRound(win, RectF(0.0f, 0.0f, static_cast<float>(pw), static_cast<float>(ph)), 18.0f);
    g.SetClip(&win);
    Gdiplus::LinearGradientBrush bg(PointF(0, 0), PointF(static_cast<float>(pw) * 0.4f, static_cast<float>(ph)),
                                    Color(255, 30, 33, 45), Color(255, 12, 14, 20));
    g.FillRectangle(&bg, 0, 0, pw, ph);
    softGlow(g, pw * 0.26f, ph * 0.16f, pw * 0.52f, ph * 0.46f, col(ac, 68), col(ac, 0));
    softGlow(g, pw * 0.82f, ph * 0.9f, pw * 0.5f, ph * 0.4f, Color(42, 44, 66, 96), Color(0, 44, 66, 96));
    g.ResetClip();
    strokeRound(g, RectF(0.8f, 0.8f, pw - 1.6f, ph - 1.6f), 18.0f,
                col(blendRgb(0x60667E, ac, 0.3f), 190), 1.6f);

    const float cx = static_cast<float>(pw) * 0.5f;
    drawText(g, m.fTitle, kModName, RectF(0.0f, static_cast<float>(ph) * 0.28f, static_cast<float>(pw), 64.0f),
             Color(255, 245, 246, 252));

    const std::wstring sub = std::wstring(kModVersion) + L"  \x2022  external overlay";
    {
        const Gdiplus::SizeF sz = measure(g, m.fPill, sub);
        const RectF pill(cx - (sz.Width + 34.0f) * 0.5f, static_cast<float>(ph) * 0.28f + 68.0f, sz.Width + 34.0f, 28.0f);
        fillRound(g, pill, 14.0f, Color(170, 24, 27, 38));
        strokeRound(g, pill, 14.0f, col(ac, 170), 1.1f);
        drawText(g, m.fPill, sub, pill, Color(240, 228, 234, 248));
    }

    const DWORD now = GetTickCount();
    const float prog = std::clamp(static_cast<float>(now - m.bootStart) / static_cast<float>(kBootMs), 0.0f, 1.0f);
    const float bw = 320.0f, bh = 6.0f;
    const float bx = cx - bw * 0.5f, by = static_cast<float>(ph) * 0.62f;
    fillRound(g, RectF(bx, by, bw, bh), 3.0f, Color(150, 56, 62, 80));
    if (prog > 0.0f) {
        GraphicsPath clipPath;
        addRound(clipPath, RectF(bx, by, bw, bh), 3.0f);
        g.SetClip(&clipPath);
        Gdiplus::LinearGradientBrush pb(PointF(bx, by), PointF(bx + bw, by), col(blendRgb(0x7AB6FF, ac, 0.4f)),
                                        col(blendRgb(0x2F63C8, ac, 0.6f)));
        g.FillRectangle(&pb, bx, by, bw * prog, bh);
        const float shx = bx + bw * prog - 60.0f;
        softGlow(g, shx, by + bh * 0.5f, 46.0f, 8.0f, Color(150, 255, 255, 255), Color(0, 255, 255, 255));
        g.ResetClip();
    }
    wchar_t pct[16]{};
    swprintf(pct, 16, L"%d%%", static_cast<int>(prog * 100.0f + 0.5f));
    drawText(g, m.fTiny, pct, RectF(bx + bw + 10.0f, by - 10.0f, 48.0f, 24.0f),
             Color(215, 196, 204, 220), StringAlignmentNear, StringAlignmentCenter);

    std::wstring line = L"warming up the bench";
    if (prog > 0.35f) line = L"reading offsets";
    if (prog > 0.7f) line = L"waking the overlay";
    if (prog >= 1.0f) line = L"ready";
    drawText(g, m.fSmall, line, RectF(0.0f, by + 16.0f, static_cast<float>(pw), 22.0f),
             Color(220, 198, 206, 222));
    if (!m.status.empty() && m.status != L"starting") {
        drawText(g, m.fTiny, m.status, RectF(0.0f, by + 40.0f, static_cast<float>(pw), 20.0f),
                 Color(175, 168, 176, 194));
    }

    const std::wstring keys = keyName(cfg.quickKey) + L" quick panel   \x2022   " +
                              keyName(cfg.panicKey) + L" panic   \x2022   " + keyName(cfg.menuKey) + L" menu";
    drawText(g, m.fTiny, keys, RectF(0.0f, static_cast<float>(ph) - 40.0f, static_cast<float>(pw), 20.0f),
             Color(170, 156, 166, 184));
}

// --- Window geometry --------------------------------------------------------------

float menuScale(const Config& cfg) {
    return std::clamp(cfg.uiScale, 0.75f, 1.5f);
}

int menuPixelW(const Config& cfg) {
    if (cfg.quickPanel) return kQuickW;
    return static_cast<int>(std::lround(static_cast<float>(kWinW) * menuScale(cfg)));
}

int menuPixelH(const Config& cfg) {
    if (cfg.quickPanel) return kQuickH;
    return static_cast<int>(std::lround(static_cast<float>(kWinH) * menuScale(cfg)));
}

void clampToWorkArea(int& x, int& y, int w, int h) {
    POINT pt{ x + w / 2, y + h / 2 };
    HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(mon, &mi)) return;
    const RECT& wa = mi.rcWork;
    if (x + w > wa.right) x = wa.right - w;
    if (y + h > wa.bottom) y = wa.bottom - h;
    if (x < wa.left) x = wa.left;
    if (y < wa.top) y = wa.top;
}

void syncWindowPos(MenuState& m) {
    if (!m.hwnd || !m.cfg) return;
    RECT rc{};
    if (!GetWindowRect(m.hwnd, &rc)) return;
    if (m.cfg->quickPanel) { m.cfg->panelX = rc.left; m.cfg->panelY = rc.top; }
    else { m.cfg->menuX = rc.left; m.cfg->menuY = rc.top; }
}

void relayoutCurrent(MenuState& m) {
    if (!m.hwnd || !m.cfg) return;
    const Config& cfg = *m.cfg;
    const int w = menuPixelW(cfg), h = menuPixelH(cfg);
    RECT rc{};
    GetWindowRect(m.hwnd, &rc);
    int x = rc.left, y = rc.top;
    clampToWorkArea(x, y, w, h);
    SetWindowPos(m.hwnd, HWND_TOPMOST, x, y, w, h, SWP_NOACTIVATE);
    syncWindowPos(m);
    InvalidateRect(m.hwnd, nullptr, FALSE);
}

void switchModeLayout(MenuState& m) {
    if (!m.hwnd || !m.cfg) return;
    Config& cfg = *m.cfg;
    const int w = menuPixelW(cfg), h = menuPixelH(cfg);
    int x = cfg.quickPanel ? cfg.panelX : cfg.menuX;
    int y = cfg.quickPanel ? cfg.panelY : cfg.menuY;
    if (x < 0 || y < 0) {
        RECT rc{};
        GetWindowRect(m.hwnd, &rc);
        x = rc.left;
        y = rc.top;
        if (cfg.quickPanel) {
            HMONITOR mon = MonitorFromWindow(m.hwnd, MONITOR_DEFAULTTOPRIMARY);
            MONITORINFO mi{};
            mi.cbSize = sizeof(mi);
            if (mon && GetMonitorInfoW(mon, &mi)) {
                x = mi.rcWork.right - w - 24;
                y = mi.rcWork.top + 84;
            }
        }
    }
    clampToWorkArea(x, y, w, h);
    SetWindowPos(m.hwnd, HWND_TOPMOST, x, y, w, h, SWP_NOACTIVATE);
    syncWindowPos(m);
    InvalidateRect(m.hwnd, nullptr, FALSE);
}

void centerMenu(MenuState& m) {
    if (!m.hwnd || !m.cfg) return;
    Config& cfg = *m.cfg;
    const int w = menuPixelW(cfg), h = menuPixelH(cfg);
    HMONITOR mon = MonitorFromWindow(m.hwnd, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (mon && GetMonitorInfoW(mon, &mi)) {
        const int x = mi.rcWork.left + ((mi.rcWork.right - mi.rcWork.left) - w) / 2;
        const int y = mi.rcWork.top + ((mi.rcWork.bottom - mi.rcWork.top) - h) / 2;
        SetWindowPos(m.hwnd, HWND_TOPMOST, x, y, w, h, SWP_NOACTIVATE);
        syncWindowPos(m);
    }
    InvalidateRect(m.hwnd, nullptr, FALSE);
}

// --- Tray -------------------------------------------------------------------------

void addTray(HWND hwnd) {
    if (g_menu.trayAdded || !hwnd) return;
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwnd;
    nid.uID = kTrayId;
    nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    nid.uCallbackMessage = kTrayMsg;
    nid.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wcscpy(nid.szTip, L"stale overlay - click to restore");
    g_menu.trayAdded = Shell_NotifyIconW(NIM_ADD, &nid) != FALSE;
}

void removeTray() {
    if (!g_menu.trayAdded || !g_menu.hwnd) return;
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = g_menu.hwnd;
    nid.uID = kTrayId;
    Shell_NotifyIconW(NIM_DELETE, &nid);
    g_menu.trayAdded = false;
}

void minimizeToTray(MenuState& m) {
    if (!m.hwnd) return;
    ShowWindow(m.hwnd, SW_HIDE);
    addTray(m.hwnd);
}

// --- Update checker worker --------------------------------------------------------

struct UpdateJob {
    std::wstring url;
    std::wstring version;
};
UpdateResult g_updateResult;
HANDLE g_updateThread = nullptr;

DWORD WINAPI updateThreadProc(LPVOID lp) {
    auto* job = static_cast<UpdateJob*>(lp);
    g_updateResult = checkForUpdate(job->url, job->version);
    delete job;
    return 0;
}

void startUpdateCheck(MenuState& m) {
    if (g_updateThread || !m.cfg) return;
    auto* job = new UpdateJob{ kUpdateUrl, kModVersion };
    m.updateStatus = L"checking...";
    m.updateAvail = false;
    g_updateThread = CreateThread(nullptr, 0, updateThreadProc, job, 0, nullptr);
    if (!g_updateThread) {
        delete job;
        m.updateStatus = L"thread failed";
    }
}

// --- Toasts and actions -----------------------------------------------------------

void showToast(MenuState& m, const std::wstring& text) {
    m.toast = text;
    m.toastUntil = GetTickCount() + 2200;
}

std::wstring trimText(const std::wstring& s) {
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == L' ' || s[a] == L'\t')) ++a;
    while (b > a && (s[b - 1] == L' ' || s[b - 1] == L'\t')) --b;
    return s.substr(a, b - a);
}

void handleClick(MenuState& m, int hit) {
    Config* cfg = m.cfg;
    if (!cfg) return;
    const DWORD now = GetTickCount();

    if (hit >= 400 && hit <= 407) {
        const std::vector<int> matches = searchMatches(m.search);
        const int idx = hit - 400;
        if (idx < static_cast<int>(matches.size())) jumpToFeature(m, matches[static_cast<size_t>(idx)]);
        return;
    }
    if (hit == 25) { m.inputFocus = 1; return; }
    if (hit == 26) { m.inputFocus = 2; return; }
    if (hit == 27) { m.inputFocus = 3; return; }
    if (hit == 1) { minimizeToTray(m); return; }
    if (hit == 2) { PostQuitMessage(0); return; }
    if (hit >= 10 && hit <= 15) {
        m.tab = hit - 10;
        m.panel = 0;
        m.rebind = -1;
        m.inputFocus = 0;
        m.hover = 0;
        m.animStart = now;
        return;
    }
    if (hit == 20) {
        if (m.cfgPath) cfg->save(*m.cfgPath);
        showToast(m, L"Settings saved");
        return;
    }
    if (hit == 22) { pushAction(kActMakeImpostor); showToast(m, L"Make me impostor queued"); return; }
    if (hit == 23) { pushAction(kActKillAll); showToast(m, L"Kill all queued"); return; }

    if (hit >= 200 && hit <= 215) {
        auto& t = kMainToggles[hit - 200];
        cfg->*(t.member) = !(cfg->*(t.member));
        return;
    }
    if (hit == 216) { cfg->quickToggle = !cfg->quickToggle; return; }
    if (hit == 217) {
        cfg->quickPanel = !cfg->quickPanel;
        switchModeLayout(m);
        m.animStart = now;
        return;
    }
    if (hit >= 220 && hit < 220 + kVisualToggleCount) {
        auto& t = kVisualToggles[hit - 220];
        cfg->*(t.member) = !(cfg->*(t.member));
        return;
    }
    if (hit >= 330 && hit <= 333) { cfg->tracerStyle = hit - 330; return; }
    if (hit >= 334 && hit < 334 + kThemeSwatchCount) {
        cfg->tracerColor = kThemeSwatches[hit - 334];
        return;
    }
    if (hit >= 240 && hit <= 244) {
        auto& t = kPlayerToggles[hit - 240];
        cfg->*(t.member) = !(cfg->*(t.member));
        return;
    }
    if (hit >= 245 && hit <= 247) {
        auto& t = kMarkerToggles[hit - 245];
        cfg->*(t.member) = !(cfg->*(t.member));
        return;
    }
    if (hit >= 250 && hit <= 252) { cfg->playerSort = hit - 250; return; }
    if (hit >= 270 && hit <= 273) {
        auto& t = kModeToggles[hit - 270];
        cfg->*(t.member) = !(cfg->*(t.member));
        return;
    }
    if (hit >= 280 && hit <= 285) {
        auto& t = kNotifyToggles[hit - 280];
        cfg->*(t.member) = !(cfg->*(t.member));
        return;
    }
    if (hit >= 290 && hit <= 294) {
        auto& t = kHostToggles[hit - 290];
        cfg->*(t.member) = !(cfg->*(t.member));
        return;
    }
    if (hit == 430) { startUpdateCheck(m); return; }
    if (hit >= 420 && hit <= 427) {
        cfg->themeAccent = kThemeSwatches[hit - 420];
        return;
    }

    if (hit >= 500 && hit <= 513) {
        const int row = hit - 500;
        switch (row) {
            case kRowSaveCfg:
                if (m.cfgPath) cfg->save(*m.cfgPath);
                showToast(m, L"Config saved to au-cheat.cfg");
                break;
            case kRowLoadCfg:
                if (m.cfgPath) {
                    cfg->load(*m.cfgPath);
                    relayoutCurrent(m);
                    m.animStart = now;
                    showToast(m, L"Config loaded from disk");
                }
                break;
            case kRowResetCfg:
                if (m.cfgPath) {
                    const std::wstring path = *m.cfgPath;
                    *cfg = Config();
                    loadFriends(configDir(path) + L"au-friends.txt", cfg->friends);
                    loadLabels(configDir(path) + L"au-labels.txt", cfg->labels);
                    m.draggingSlider = -1;
                    m.panel = 0;
                    m.rebind = -1;
                    m.inputFocus = 0;
                    relayoutCurrent(m);
                    m.animStart = now;
                    showToast(m, L"Settings reset to defaults");
                }
                break;
            case kRowProfiles:
                if (m.cfgPath) m.profiles = listProfiles(*m.cfgPath);
                m.panel = 2;
                m.profileSel = -1;
                m.profileName.clear();
                m.inputFocus = 3;
                break;
            case kRowKeybinds:
                m.panel = 1;
                m.rebind = -1;
                m.inputFocus = 0;
                break;
            case kRowMenuPos:
                centerMenu(m);
                showToast(m, L"Menu centered");
                break;
            case kRowMinimize:
                minimizeToTray(m);
                break;
            case kRowPanic:
                pushAction(kActPanic);
                break;
            default: {
                bool* tg = settingsTogglePtr(*cfg, row);
                if (tg) *tg = !*tg;
                break;
            }
        }
        return;
    }

    if (hit >= 600 && hit <= 604) { m.rebind = hit - 600; return; }
    if (hit == 650) { m.rebind = -1; m.panel = 0; return; }

    if (hit >= 660 && hit <= 667) {
        const int idx = hit - 660;
        if (idx < static_cast<int>(m.profiles.size())) {
            m.profileSel = idx;
            m.profileName = m.profiles[static_cast<size_t>(idx)];
        }
        m.inputFocus = 0;
        return;
    }
    if (hit == 670) {
        if (!m.cfgPath) return;
        std::wstring name = trimText(m.profileName);
        if (name.empty() && m.profileSel >= 0 && m.profileSel < static_cast<int>(m.profiles.size())) {
            name = m.profiles[static_cast<size_t>(m.profileSel)];
        }
        if (!validProfileName(name)) { showToast(m, L"Invalid profile name"); return; }
        cfg->save(profilePath(*m.cfgPath, name));
        refreshProfiles(m);
        m.profileName = name;
        for (size_t i = 0; i < m.profiles.size(); ++i) {
            if (_wcsicmp(m.profiles[i].c_str(), name.c_str()) == 0) m.profileSel = static_cast<int>(i);
        }
        showToast(m, L"Profile saved: " + name);
        return;
    }
    if (hit == 671) {
        if (!m.cfgPath) return;
        std::wstring name = trimText(m.profileName);
        if (name.empty() && m.profileSel >= 0 && m.profileSel < static_cast<int>(m.profiles.size())) {
            name = m.profiles[static_cast<size_t>(m.profileSel)];
        }
        if (!validProfileName(name)) { showToast(m, L"Select a profile first"); return; }
        cfg->load(profilePath(*m.cfgPath, name));
        cfg->save(*m.cfgPath);
        m.panel = 0;
        m.inputFocus = 0;
        relayoutCurrent(m);
        m.animStart = now;
        showToast(m, L"Loaded profile: " + name);
        return;
    }
    if (hit == 672) {
        if (!m.cfgPath) return;
        if (m.profileSel < 0 || m.profileSel >= static_cast<int>(m.profiles.size())) {
            showToast(m, L"Select a profile first");
            return;
        }
        const std::wstring name = m.profiles[static_cast<size_t>(m.profileSel)];
        DeleteFileW(profilePath(*m.cfgPath, name).c_str());
        refreshProfiles(m);
        m.profileSel = -1;
        m.profileName.clear();
        showToast(m, L"Profile deleted: " + name);
        return;
    }
    if (hit == 673) { m.panel = 0; m.inputFocus = 0; return; }

    if (hit >= 700 && hit <= 705) {
        auto& t = kQuickToggles[hit - 700];
        cfg->*(t.member) = !(cfg->*(t.member));
        return;
    }
    if (hit == 710) {
        cfg->quickPanel = false;
        switchModeLayout(m);
        m.animStart = now;
        return;
    }
    if (hit == 711) { pushAction(kActPanic); return; }
    if (hit == 712) { ShowWindow(m.hwnd, SW_HIDE); return; }
}

// --- Render driver ----------------------------------------------------------------

void renderMenu(HWND hwnd, MenuState& m) {
    if (!m.cfg) return;
    Config& cfg = *m.cfg;
    const DWORD now = GetTickCount();
    if (cfg.quickPanel) {
        if (!ensureSurface(m, kQuickW, kQuickH)) return;
        Graphics& g = *m.gfx;
        g.Clear(Color(0, 0, 0, 0));
        renderQuickPanel(g, m);
        float a = 1.0f;
        if (cfg.startupAnim || cfg.menuAnim) {
            const DWORD el = now - m.animStart;
            if (el < kAnimMs) {
                float t = static_cast<float>(el) / static_cast<float>(kAnimMs);
                t = 1.0f - (1.0f - t) * (1.0f - t);
                a = 0.55f + 0.45f * t;
            }
        }
        present(hwnd, m, static_cast<uint32_t>(std::max(cfg.menuOpacity, 100)), static_cast<uint32_t>(a * 255.0f + 0.5f));
        return;
    }

    const float s = menuScale(cfg);
    const int pw = menuPixelW(cfg), ph = menuPixelH(cfg);
    if (!ensureSurface(m, pw, ph)) return;
    Graphics& g = *m.gfx;
    g.Clear(Color(0, 0, 0, 0));
    if (!m.bootDone) {
        renderBoot(g, m, pw, ph);
        present(hwnd, m, 255, 255);
        return;
    }

    g.ScaleTransform(s, s);
    renderBackground(g, cfg);
    renderHeader(g, m);
    renderSidebar(g, m);
    switch (m.tab) {
        case 0: renderMainTab(g, m); break;
        case 1: renderVisualsTab(g, m); break;
        case 2: renderPlayersTab(g, m); break;
        case 3: renderGameModesTab(g, m); break;
        case 4: renderHostTab(g, m); break;
        case 5: renderSettingsTab(g, m); break;
        default: break;
    }
    if (m.panel == 1) renderKeybindPanel(g, m);
    else if (m.panel == 2) renderProfilePanel(g, m);
    renderSearchDropdown(g, m);
    renderToast(g, m);

    float a = 1.0f;
    if (cfg.startupAnim || cfg.menuAnim) {
        const DWORD el = now - m.animStart;
        if (el < kAnimMs) {
            float t = static_cast<float>(el) / static_cast<float>(kAnimMs);
            t = 1.0f - (1.0f - t) * (1.0f - t);
            a = 0.55f + 0.45f * t;
        }
    }
    present(hwnd, m, static_cast<uint32_t>(std::max(cfg.menuOpacity, 100)), static_cast<uint32_t>(a * 255.0f + 0.5f));
}

// --- Input helpers ----------------------------------------------------------------

std::wstring* targetForFocus(MenuState& m) {
    switch (m.inputFocus) {
        case 1: return &m.search;
        case 2: return &m.playerQuery;
        case 3: return &m.profileName;
        default: return nullptr;
    }
}

void clientToLogical(const MenuState& m, LPARAM lp, float& x, float& y) {
    const float px = static_cast<float>(GET_X_LPARAM(lp));
    const float py = static_cast<float>(GET_Y_LPARAM(lp));
    if (m.cfg && m.cfg->quickPanel) { x = px; y = py; }
    else {
        const float s = m.cfg ? menuScale(*m.cfg) : 1.0f;
        x = px / s;
        y = py / s;
    }
}

// --- Window procedure -------------------------------------------------------------

LRESULT CALLBACK menuProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    MenuState& m = g_menu;
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            BeginPaint(hwnd, &ps);
            renderMenu(hwnd, m);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_TIMER: {
            if (wp != 1 || !m.cfg) return 0;
            const DWORD now = GetTickCount();
            bool need = false;
            if (!m.bootDone) {
                if (now - m.bootStart >= kBootMs) {
                    m.bootDone = true;
                    m.animStart = now;
                }
                need = true;
            }
            if ((m.cfg->startupAnim || m.cfg->menuAnim) && now - m.animStart < kAnimMs) need = true;
            if (m.inputFocus != 0) need = true;
            if (!m.toast.empty() && now <= m.toastUntil + 150) need = true;
            if (m.draggingSlider >= 0) need = true;
            if (g_updateThread && WaitForSingleObject(g_updateThread, 0) == WAIT_OBJECT_0) {
                CloseHandle(g_updateThread);
                g_updateThread = nullptr;
                m.updateStatus = g_updateResult.status;
                m.updateAvail = g_updateResult.available;
                need = true;
            }
            if (need && IsWindowVisible(hwnd)) InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_MOVE:
            syncWindowPos(m);
            return 0;
        case WM_MOUSEACTIVATE:
            SetFocus(hwnd);
            return MA_ACTIVATE;
        case WM_LBUTTONDOWN: {
            SetForegroundWindow(hwnd);
            SetFocus(hwnd);
            if (!m.cfg) return 0;
            float x = 0, y = 0;
            clientToLogical(m, lp, x, y);
            const int hit = hitTest(m, x, y);
            if (hit == 0) {
                if (m.rebind >= 0) { m.rebind = -1; InvalidateRect(hwnd, nullptr, FALSE); return 0; }
                if (m.inputFocus != 0) { m.inputFocus = 0; InvalidateRect(hwnd, nullptr, FALSE); }
                if (m.panel == 0) {
                    ReleaseCapture();
                    SendMessageW(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
                }
                return 0;
            }
            if (hit >= 300 && hit <= 314) {
                m.draggingSlider = hit - 300;
                applySlider(m, m.draggingSlider, x);
                SetCapture(hwnd);
            } else {
                handleClick(m, hit);
            }
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_MOUSEMOVE: {
            if (!m.cfg) return 0;
            float x = 0, y = 0;
            clientToLogical(m, lp, x, y);
            if (m.draggingSlider >= 0) {
                applySlider(m, m.draggingSlider, x);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            const int hit = hitTest(m, x, y);
            if (hit != m.hover) {
                m.hover = hit;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            TRACKMOUSEEVENT tme{};
            tme.cbSize = sizeof(tme);
            tme.dwFlags = TME_LEAVE;
            tme.hwndTrack = hwnd;
            TrackMouseEvent(&tme);
            return 0;
        }
        case WM_MOUSELEAVE:
            if (m.hover != 0) { m.hover = 0; InvalidateRect(hwnd, nullptr, FALSE); }
            return 0;
        case WM_LBUTTONUP: {
            if (m.draggingSlider >= 0) {
                const int idx = m.draggingSlider;
                m.draggingSlider = -1;
                ReleaseCapture();
                if (idx == 2) relayoutCurrent(m);
                else InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_CAPTURECHANGED: {
            if (m.draggingSlider >= 0 && reinterpret_cast<HWND>(lp) != hwnd) {
                const int idx = m.draggingSlider;
                m.draggingSlider = -1;
                if (idx == 2) relayoutCurrent(m);
            }
            return 0;
        }
        case WM_KEYDOWN: {
            if (!m.cfg) return 0;
            if (m.rebind >= 0) {
                if (wp == VK_ESCAPE) {
                    m.rebind = -1;
                } else if (m.rebind < kKeyBindCount) {
                    const int vk = static_cast<int>(wp & 0xFF);
                    if (vk > 0) {
                        m.cfg->*(kKeyBinds[m.rebind].member) = vk;
                        showToast(m, std::wstring(L"Bound ") + kKeyBinds[m.rebind].label + L" to " + keyName(vk));
                    }
                    m.rebind = -1;
                }
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (m.inputFocus != 0) {
                if (wp == VK_ESCAPE) {
                    m.inputFocus = 0;
                    InvalidateRect(hwnd, nullptr, FALSE);
                    return 0;
                }
                if (wp == VK_RETURN) {
                    if (m.inputFocus == 1) {
                        const std::vector<int> matches = searchMatches(m.search);
                        if (!matches.empty()) jumpToFeature(m, matches[0]);
                        InvalidateRect(hwnd, nullptr, FALSE);
                        return 0;
                    }
                    if (m.inputFocus == 3) {
                        handleClick(m, 670);
                        InvalidateRect(hwnd, nullptr, FALSE);
                        return 0;
                    }
                }
            }
            return 0;
        }
        case WM_CHAR: {
            if (!m.cfg || m.rebind >= 0 || m.inputFocus == 0) return 0;
            const wchar_t ch = static_cast<wchar_t>(wp);
            std::wstring* target = targetForFocus(m);
            if (!target) return 0;
            if (ch == L'\b') {
                if (!target->empty()) target->pop_back();
            } else if (ch >= 32 && ch != 127) {
                if (m.inputFocus == 1) {
                    if (target->size() < 32) target->push_back(ch);
                } else if (m.inputFocus == 2) {
                    if (target->size() < 24) target->push_back(ch);
                } else if (m.inputFocus == 3) {
                    const bool ok = (ch >= L'a' && ch <= L'z') || (ch >= L'A' && ch <= L'Z') ||
                                    (ch >= L'0' && ch <= L'9') || ch == L' ' || ch == L'-' || ch == L'_';
                    if (ok && target->size() < 24) target->push_back(ch);
                }
            }
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case kTrayMsg: {
            const UINT ev = LOWORD(lp);
            if (ev == WM_LBUTTONUP || ev == WM_LBUTTONDBLCLK) {
                removeTray();
                ShowWindow(hwnd, SW_SHOW);
                SetForegroundWindow(hwnd);
                SetFocus(hwnd);
                m.animStart = GetTickCount();
                InvalidateRect(hwnd, nullptr, FALSE);
            } else if (ev == WM_RBUTTONUP || ev == WM_CONTEXTMENU) {
                removeTray();
                PostQuitMessage(0);
            }
            return 0;
        }
        case WM_DESTROY:
            removeTray();
            return 0;
        default:
            return DefWindowProcW(hwnd, msg, wp, lp);
    }
}

} // namespace

HWND createMenuWindow(HINSTANCE inst, Config* cfg, std::wstring* cfgPath) {
    MenuState& m = g_menu;
    m.cfg = cfg;
    m.cfgPath = cfgPath;
    m.bootStart = GetTickCount();
    m.animStart = m.bootStart;
    m.bootDone = !(cfg && cfg->loadingScreen);
    if (cfgPath) m.profiles = listProfiles(*cfgPath);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = menuProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kMenuClass;
    RegisterClassExW(&wc);

    const int w = cfg ? menuPixelW(*cfg) : kWinW;
    const int h = cfg ? menuPixelH(*cfg) : kWinH;
    HWND hwnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
                                kMenuClass, L"stale", WS_POPUP,
                                100, 100, w, h, nullptr, nullptr, inst, nullptr);
    if (!hwnd) return nullptr;
    m.hwnd = hwnd;
    SetTimer(hwnd, 1, 33, nullptr);
    return hwnd;
}

void destroyMenuWindow(HWND hwnd) {
    MenuState& m = g_menu;
    if (g_updateThread) {
        WaitForSingleObject(g_updateThread, 3000);
        CloseHandle(g_updateThread);
        g_updateThread = nullptr;
    }
    removeTray();
    if (hwnd) {
        KillTimer(hwnd, 1);
        DestroyWindow(hwnd);
    }
    freeSurface(m);
    freeFonts(m);
    m.hwnd = nullptr;
}

void showMenuWindow(HWND hwnd, bool show, const Config& cfg) {
    MenuState& m = g_menu;
    if (!hwnd || !m.cfg) return;
    if (!show) {
        ShowWindow(hwnd, SW_HIDE);
        return;
    }
    const DWORD now = GetTickCount();
    if (!m.bootDone && m.cfg->loadingScreen) {
        m.bootStart = now;
    }
    m.animStart = now;

    Config& c = *m.cfg;
    const int w = menuPixelW(c), h = menuPixelH(c);
    int x = c.quickPanel ? c.panelX : c.menuX;
    int y = c.quickPanel ? c.panelY : c.menuY;
    if (x < 0 || y < 0) {
        HMONITOR mon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTOPRIMARY);
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        RECT wa{ 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN) };
        if (mon && GetMonitorInfoW(mon, &mi)) wa = mi.rcWork;
        if (c.quickPanel) {
            x = wa.right - w - 24;
            y = wa.top + 84;
        } else {
            x = wa.left + ((wa.right - wa.left) - w) / 2;
            y = wa.top + ((wa.bottom - wa.top) - h) / 2;
        }
    }
    clampToWorkArea(x, y, w, h);
    SetWindowPos(hwnd, HWND_TOPMOST, x, y, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    syncWindowPos(m);
    ShowWindow(hwnd, SW_SHOW);
    SetForegroundWindow(hwnd);
    SetFocus(hwnd);
    InvalidateRect(hwnd, nullptr, FALSE);
    (void)cfg;
}

void menuSetStatus(HWND hwnd, const std::wstring& status, int players, bool attached) {
    MenuState& m = g_menu;
    const bool changed = m.status != status || m.players != players || m.attached != attached;
    m.status = status;
    m.players = players;
    m.attached = attached;
    if (hwnd && (changed || !m.bootDone) && IsWindowVisible(hwnd)) InvalidateRect(hwnd, nullptr, FALSE);
}

void menuSetSnapshot(HWND hwnd, const Snapshot& snap) {
    MenuState& m = g_menu;
    m.snap = snap;
    if (hwnd && m.cfg && !m.cfg->quickPanel && (m.tab == 2 || m.tab == 4) && IsWindowVisible(hwnd)) {
        InvalidateRect(hwnd, nullptr, FALSE);
    }
}

void menuSetRuntime(HWND hwnd, const RuntimeStats& stats) {
    MenuState& m = g_menu;
    m.stats = stats;
    if (hwnd && m.cfg && !m.cfg->quickPanel && (m.tab == 3 || m.tab == 4) && IsWindowVisible(hwnd)) {
        InvalidateRect(hwnd, nullptr, FALSE);
    }
}

void menuSetHistory(HWND hwnd, const std::vector<MatchRecord>& history) {
    MenuState& m = g_menu;
    m.history = history;
    if (hwnd && m.cfg && !m.cfg->quickPanel && m.tab == 3 && IsWindowVisible(hwnd)) {
        InvalidateRect(hwnd, nullptr, FALSE);
    }
}

bool menuPopAction(int& action) {
    const uint32_t t = g_actionTail.load(std::memory_order_relaxed);
    if (t == g_actionHead.load(std::memory_order_acquire)) return false;
    action = g_actions[t % kActionQueue].load(std::memory_order_relaxed);
    g_actionTail.store(t + 1, std::memory_order_release);
    return true;
}

} // namespace au
