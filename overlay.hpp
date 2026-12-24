#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include "config.hpp"
#include "game.hpp"
#include "runtime.hpp"
#include <string>
#include <vector>

namespace au {

// One transient overlay notification (event toast).
struct OverlayEvent {
    std::wstring text;
    uint32_t rgb = 0xFFFFFF;
    uint64_t until = 0;   // GetTickCount64 deadline
};

// Click-through layered overlay window covering the game client area.
HWND createOverlayWindow(HINSTANCE inst);
void destroyOverlayWindow(HWND hwnd);
void moveOverlay(HWND hwnd, int x, int y, int w, int h);
// Draws one frame into the layered surface. espOn = master && !quick-toggle-off.
void renderOverlay(HWND hwnd, const Snapshot& snap, const Config& cfg, const RuntimeStats& stats,
                   const std::vector<OverlayEvent>& events, bool espOn);

// Menu window (separate, interactive, draggable).
HWND createMenuWindow(HINSTANCE inst, Config* cfg, std::wstring* cfgPath);
void destroyMenuWindow(HWND hwnd);
void showMenuWindow(HWND hwnd, bool show, const Config& cfg);
void menuSetStatus(HWND hwnd, const std::wstring& status, int players, bool attached);
void menuSetSnapshot(HWND hwnd, const Snapshot& snap);
void menuSetRuntime(HWND hwnd, const RuntimeStats& stats);
void menuSetHistory(HWND hwnd, const std::vector<MatchRecord>& history);

// Action buttons queue: menu click -> main loop drains and runs against the game.
enum MenuAction : int { kActMakeImpostor = 1, kActKillAll = 2, kActPanic = 3, kActExit = 4 };
bool menuPopAction(int& action);

} // namespace au
