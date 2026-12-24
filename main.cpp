#include "config.hpp"
#include "game.hpp"
#include "il2cpp.hpp"
#include "memory.hpp"
#include "offsets.hpp"
#include "overlay.hpp"
#include "runtime.hpp"
#include "version.hpp"

#include <windows.h>
#include <psapi.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cwchar>
#include <string>
#include <vector>

namespace {

constexpr wchar_t kMutexName[] = L"Local\\AuCheat_26576233_SingleInstance";

struct WindowSearch {
    DWORD pid = 0;
    HWND hwnd = nullptr;
    wchar_t cls[64]{};
    wchar_t title[128]{};
};

BOOL CALLBACK enumProc(HWND hwnd, LPARAM lp) {
    auto* s = reinterpret_cast<WindowSearch*>(lp);
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid != s->pid || !IsWindowVisible(hwnd)) return TRUE;
    wchar_t cls[64]{};
    GetClassNameW(hwnd, cls, 63);
    if (_wcsicmp(cls, L"UnityWndClass") != 0) return TRUE;
    s->hwnd = hwnd;
    wcscpy_s(s->cls, cls);
    GetWindowTextW(hwnd, s->title, 127);
    return FALSE;
}

void enableDpiAwareness() {
    using SetCtxFn = BOOL(WINAPI*)(DPI_AWARENESS_CONTEXT);
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (user32) {
        auto fn = reinterpret_cast<SetCtxFn>(reinterpret_cast<void*>(GetProcAddress(user32, "SetProcessDpiAwarenessContext")));
        if (fn && fn(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)) return;
    }
    SetProcessDPIAware();
}

std::wstring exeDir() {
    wchar_t path[MAX_PATH]{};
    const DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH - 1);
    std::wstring s(path, n);
    const size_t slash = s.find_last_of(L"\\/");
    return slash == std::wstring::npos ? L".\\" : s.substr(0, slash + 1);
}

struct KeyEdge {
    bool prev = false;
    bool fired(int vk) {
        if (vk <= 0 || vk > 0xFF) { prev = false; return false; }
        const bool down = (GetAsyncKeyState(vk) & 0x8000) != 0;
        const bool edge = down && !prev;
        prev = down;
        return edge;
    }
};

struct KnownPlayer {
    uint64_t pc = 0;
    std::wstring name;
    bool dead = false;
};

} // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int) {
    enableDpiAwareness();

    HANDLE mutex = CreateMutexW(nullptr, TRUE, kMutexName);
    if (mutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(mutex);
        return 0;
    }

    std::wstring cfgPath = exeDir() + L"au-cheat.cfg";
    const std::wstring cfgDir = au::configDir(cfgPath);
    const std::wstring historyPath = cfgDir + L"au-history.tsv";

    au::Config cfg;
    cfg.load(cfgPath);
    au::loadFriends(cfgDir + L"au-friends.txt", cfg.friends);
    au::loadLabels(cfgDir + L"au-labels.txt", cfg.labels);

    std::vector<au::MatchRecord> history = au::loadHistory(historyPath);

    HWND overlay = au::createOverlayWindow(inst);
    HWND menu = au::createMenuWindow(inst, &cfg, &cfgPath);
    if (!overlay || !menu) return 1;
    au::menuSetHistory(menu, history);

    // Open with the menu up: without a running game the click-through overlay has
    // nothing to sit on, and a hidden menu reads as "the exe did nothing".
    au::showMenuWindow(menu, true, cfg);

    au::Memory mem;
    au::Resolver resolver;
    au::Snapshot snap;
    au::RuntimeStats stats;
    std::wstring resolveErr = L"not attached";
    bool resolverReady = false;
    DWORD lastAttachTick = 0, lastResolveTick = 0, lastPollTick = 0, lastPushTick = 0;
    DWORD lastOverlayTick = 0;
    HWND gameWnd = nullptr;
    bool overlayVisible = false;
    bool geometryOk = false;
    bool panicHidden = false;
    std::wstring actionMsg;
    DWORD actionMsgUntil = 0;
    bool noclipApplied = false;
    uint64_t noclipPc = 0;
    // Walk speed: PlayerPhysics.Speed/GhostSpeed base values captured on apply,
    // restored when the slider returns to 1.0x, the round ends, or the game exits.
    bool speedApplied = false;
    uint64_t speedPc = 0, speedPhys = 0;
    float speedBase = 0.0f, speedGhostBase = 0.0f, speedWritten = 1.0f;
    DWORD lastAutoTaskTick = 0;

    // --- notification / match tracking -----------------------------------------
    std::vector<au::OverlayEvent> events;
    std::vector<KnownPlayer> known;
    bool matchActive = false;
    uint64_t matchStarted = 0;
    int matchMaxPlayers = 0;
    uint16_t matchRole = 0;
    int matchTaskPct = 0;
    bool prevMeeting = false;
    int lastTaskQuarter = -1;
    uint16_t lastRoleSent = 0xFFFF;

    auto emit = [&](std::wstring text, uint32_t rgb) {
        au::OverlayEvent ev;
        ev.text = std::move(text);
        ev.rgb = rgb;
        const uint64_t ms = static_cast<uint64_t>(std::clamp(cfg.notifyDuration, 1.0f, 10.0f) * 1000.0f);
        ev.until = GetTickCount64() + ms;
        events.push_back(std::move(ev));
        if (events.size() > 12) events.erase(events.begin());
    };

    // --- timing -----------------------------------------------------------------
    LARGE_INTEGER qpf{};
    QueryPerformanceFrequency(&qpf);
    LARGE_INTEGER frameStartQpc{};
    QueryPerformanceCounter(&frameStartQpc);
    double fpsAccumMs = 0.0, ovAccumMs = 0.0;
    int fpsFrames = 0, ovFrames = 0;
    DWORD fpsWindowTick = GetTickCount();
    const uint64_t appStart = GetTickCount64();

    KeyEdge kMenu, kMaster, kPanic, kQuick, kQuickToggle;

    for (;;) {
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                if (noclipApplied && noclipPc && mem.attached()) {
                    std::wstring ignored;
                    au::setNoclip(mem, noclipPc, false, ignored);
                }
                if (speedApplied && speedPhys && mem.attached()) {
                    mem.write(speedPhys + au::off::pp::kSpeed, speedBase);
                    mem.write(speedPhys + au::off::pp::kGhostSpeed, speedGhostBase);
                }
                cfg.save(cfgPath);
                au::destroyMenuWindow(menu);
                au::destroyOverlayWindow(overlay);
                if (mutex) CloseHandle(mutex);
                return static_cast<int>(msg.wParam);
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }

        const DWORD now = GetTickCount();

        // --- hotkeys -----------------------------------------------------------
        if (kPanic.fired(cfg.panicKey)) {
            panicHidden = !panicHidden;
            if (panicHidden) au::showMenuWindow(menu, false, cfg);
        }
        if (kMenu.fired(cfg.menuKey) && !panicHidden) {
            const bool vis = IsWindowVisible(menu) != FALSE;
            au::showMenuWindow(menu, !vis, cfg);
        }
        if (kMaster.fired(cfg.masterKey)) {
            cfg.master = !cfg.master;
            if (IsWindowVisible(menu)) InvalidateRect(menu, nullptr, FALSE);
        }
        if (kQuick.fired(cfg.quickKey) && !panicHidden) {
            cfg.quickPanel = !cfg.quickPanel;
            au::showMenuWindow(menu, true, cfg);
        }
        if (kQuickToggle.fired(cfg.quickToggleKey)) {
            cfg.quickToggle = !cfg.quickToggle;
            if (IsWindowVisible(menu)) InvalidateRect(menu, nullptr, FALSE);
        }

        // --- attach / resolver lifecycle -----------------------------------
        if (mem.attached() && !mem.alive()) {
            mem.detach();
            resolverReady = false;
            noclipApplied = false;
            noclipPc = 0;
            speedApplied = false;
            speedPc = 0; speedPhys = 0; speedWritten = 1.0f;
        }
        if (!mem.attached() && now - lastAttachTick > 1000) {
            lastAttachTick = now;
            if (mem.attach()) {
                resolverReady = false;
                gameWnd = nullptr;
            }
        }
        if (mem.attached() && !resolverReady && now - lastResolveTick > 2000) {
            lastResolveTick = now;
            std::wstring err;
            resolverReady = au::initGame(mem, resolver, err);
            if (!resolverReady) resolveErr = err.empty() ? L"resolver failed" : err;
        }

        // --- game window tracking ------------------------------------------
        if (mem.attached() && !gameWnd) {
            WindowSearch ws;
            ws.pid = mem.pid();
            EnumWindows(enumProc, reinterpret_cast<LPARAM>(&ws));
            gameWnd = ws.hwnd;
        }
        if (!mem.attached()) gameWnd = nullptr;
        if (gameWnd && !IsWindow(gameWnd)) gameWnd = nullptr;

        geometryOk = false;
        if (gameWnd && !IsIconic(gameWnd)) {
            RECT rc{};
            if (GetClientRect(gameWnd, &rc)) {
                const int w = rc.right - rc.left;
                const int h = rc.bottom - rc.top;
                POINT tl{0, 0};
                ClientToScreen(gameWnd, &tl);
                if (w > 0 && h > 0) {
                    au::moveOverlay(overlay, tl.x, tl.y, w, h);
                    geometryOk = true;
                }
            }
        }
        const bool wantOverlay = geometryOk && !panicHidden;
        if (wantOverlay && !overlayVisible) { ShowWindow(overlay, SW_SHOWNOACTIVATE); overlayVisible = true; }
        if (!wantOverlay && overlayVisible) { ShowWindow(overlay, SW_HIDE); overlayVisible = false; }

        // --- data poll -------------------------------------------------------
        const DWORD pollInterval = cfg.perfMode ? 40 : 8;
        if (now - lastPollTick >= pollInterval) {
            lastPollTick = now;
            if (mem.attached() && resolverReady) {
                au::pollGame(mem, resolver, snap);
            } else {
                snap.ready = false;
                snap.inGame = false;
                snap.inMeeting = false;
                snap.players.clear();
                snap.status = mem.attached() ? resolveErr : L"waiting for Among Us.exe";
            }
        }

        // --- match tracking + event notifications -------------------------------
        if (snap.inGame) {
            if (!matchActive) {
                matchActive = true;
                matchStarted = GetTickCount64();
                matchMaxPlayers = static_cast<int>(snap.players.size());
                matchRole = 0;
                matchTaskPct = 0;
                known.clear();
                for (const auto& p : snap.players) known.push_back({p.pc, p.name, p.dead});
                prevMeeting = snap.inMeeting;
                lastTaskQuarter = -1;
                lastRoleSent = 0xFFFF;
                for (const auto& p : snap.players) {
                    if (!p.local) continue;
                    matchRole = p.role;
                    if (p.role != 0) lastRoleSent = p.role;
                }
                if (snap.hasTasks && snap.totalTasks > 0) {
                    matchTaskPct = std::clamp(static_cast<int>(100.0f * snap.completedTasks / snap.totalTasks + 0.5f), 0, 100);
                    lastTaskQuarter = matchTaskPct / 25;
                }
            } else {
                std::vector<KnownPlayer> next;
                next.reserve(snap.players.size());
                for (const auto& p : snap.players) {
                    const KnownPlayer* prev = nullptr;
                    for (const auto& k : known) {
                        if (k.pc == p.pc) { prev = &k; break; }
                    }
                    const std::wstring pname = p.name.empty() ? std::wstring(L"???") : p.name;
                    if (!prev) {
                        if (cfg.notifyJoins) emit(pname + L" joined", 0x76D0FF);
                    } else if (!prev->dead && p.dead) {
                        if (cfg.notifyDeaths) emit(pname + L" died", 0xFF5C54);
                    }
                    next.push_back({p.pc, p.name, p.dead});
                }
                known.swap(next);

                if (snap.inMeeting != prevMeeting) {
                    if (cfg.notifyMeetings) emit(snap.inMeeting ? L"Meeting called" : L"Meeting ended",
                                                 snap.inMeeting ? 0xFFC454 : 0x9AA6BC);
                    prevMeeting = snap.inMeeting;
                }

                const au::PlayerEsp* local = nullptr;
                for (const auto& p : snap.players) {
                    if (p.local) { local = &p; break; }
                }
                if (local && local->role != lastRoleSent) {
                    lastRoleSent = local->role;
                    if (local->role != 0 && cfg.notifyRoles) {
                        emit(std::wstring(L"Role: ") + au::roleName(local->role),
                             au::roleIsImpostor(local->role) ? 0xFF5C54 : 0x6EE7A8);
                    }
                }
                if (snap.hasTasks && snap.totalTasks > 0) {
                    const int pct = std::clamp(static_cast<int>(100.0f * snap.completedTasks / snap.totalTasks + 0.5f), 0, 100);
                    matchTaskPct = pct;
                    const int q = pct / 25;
                    if (lastTaskQuarter < 0) {
                        lastTaskQuarter = q;
                    } else if (q > lastTaskQuarter) {
                        for (int step = lastTaskQuarter + 1; step <= q; ++step) {
                            if (step >= 1 && step <= 4 && cfg.notifyTasks) {
                                wchar_t tb[48]{};
                                swprintf(tb, 48, L"Tasks %d%% complete", step * 25);
                                emit(tb, 0x76D0FF);
                            }
                        }
                        lastTaskQuarter = q;
                    }
                }
                matchMaxPlayers = std::max(matchMaxPlayers, static_cast<int>(snap.players.size()));
                if (local) matchRole = local->role;
            }
        } else if (matchActive) {
            const int secs = static_cast<int>((GetTickCount64() - matchStarted) / 1000);
            if (secs >= 5) {
                au::MatchRecord rec;
                SYSTEMTIME st{};
                GetLocalTime(&st);
                wchar_t when[40]{};
                swprintf(when, 40, L"%02d-%02d %02d:%02d", st.wMonth, st.wDay, st.wHour, st.wMinute);
                rec.when = when;
                rec.seconds = secs;
                rec.players = matchMaxPlayers;
                rec.role = matchRole;
                rec.taskPct = matchTaskPct;
                history.push_back(rec);
                if (history.size() > 60) history.erase(history.begin());
                au::saveHistory(historyPath, history);
                au::menuSetHistory(menu, history);
                if (cfg.notifications) {
                    wchar_t tb[64]{};
                    swprintf(tb, 64, L"Match recorded  %02d:%02d", secs / 60, secs % 60);
                    emit(tb, 0x6EE7A8);
                }
            }
            matchActive = false;
            known.clear();
            prevMeeting = false;
            lastTaskQuarter = -1;
            lastRoleSent = 0xFFFF;
        }

        // --- menu actions (Make me impostor / Kill all / Panic) ----------------
        int act = 0;
        while (au::menuPopAction(act)) {
            if (act == au::kActPanic) {
                panicHidden = true;
                au::showMenuWindow(menu, false, cfg);
                continue;
            }
            if (act == au::kActExit) {
                PostQuitMessage(0);
                continue;
            }
            std::wstring m;
            if (!mem.attached() || !resolverReady) m = L"not attached";
            else if (act == au::kActMakeImpostor) au::makeImpostor(mem, resolver, snap, m);
            else if (act == au::kActKillAll) au::killAll(mem, snap, m);
            actionMsg = m;
            actionMsgUntil = now + 4000;
        }

        // --- noclip sync: on in game, off in meetings / menu / toggle --------
        if (mem.attached() && resolverReady) {
            const bool want = cfg.noclip && snap.inGame && !snap.inMeeting && snap.localPc != 0;
            if (want && (!noclipApplied || noclipPc != snap.localPc)) {
                if (noclipApplied && noclipPc && noclipPc != snap.localPc) {
                    std::wstring ignored;
                    au::setNoclip(mem, noclipPc, false, ignored);
                }
                std::wstring m;
                if (au::setNoclip(mem, snap.localPc, true, m)) {
                    noclipApplied = true;
                    noclipPc = snap.localPc;
                } else {
                    actionMsg = m;
                    actionMsgUntil = now + 4000;
                    noclipApplied = false;
                    noclipPc = 0;
                }
            } else if (!want && noclipApplied) {
                std::wstring ignored;
                if (noclipPc) au::setNoclip(mem, noclipPc, false, ignored);
                noclipApplied = false;
                noclipPc = 0;
            }
        } else if (noclipApplied) {
            noclipApplied = false;
            noclipPc = 0;
        }

        // --- walk speed sync: scale PlayerPhysics.Speed/GhostSpeed -----------
        if (mem.attached() && resolverReady) {
            const float mult = std::clamp(cfg.walkSpeed, 0.5f, 3.0f);
            const bool wantSpeed = snap.inGame && !snap.inMeeting && snap.localPc != 0 &&
                                   std::fabs(mult - 1.0f) > 0.01f;
            if (speedApplied && speedPc != snap.localPc) {
                if (speedPhys) {
                    mem.write(speedPhys + au::off::pp::kSpeed, speedBase);
                    mem.write(speedPhys + au::off::pp::kGhostSpeed, speedGhostBase);
                }
                speedApplied = false;
                speedPhys = 0;
                speedWritten = 1.0f;
            }
            if (wantSpeed && !speedApplied) {
                uint64_t phys = 0;
                float base = 0.0f, ghost = 0.0f;
                if (mem.writable() && mem.read(snap.localPc + au::off::pc::kMyPhysics, phys) && phys &&
                    mem.read(phys + au::off::pp::kSpeed, base) &&
                    mem.read(phys + au::off::pp::kGhostSpeed, ghost) &&
                    base > 0.1f && base < 20.0f && ghost > 0.1f && ghost < 20.0f) {
                    speedPc = snap.localPc;
                    speedPhys = phys;
                    speedBase = base;
                    speedGhostBase = ghost;
                    speedApplied = true;
                    speedWritten = 0.0f;
                }
            }
            if (speedApplied && speedPhys && std::fabs(speedWritten - mult) > 0.005f) {
                if (mem.write(speedPhys + au::off::pp::kSpeed, speedBase * mult) &&
                    mem.write(speedPhys + au::off::pp::kGhostSpeed, speedGhostBase * mult)) {
                    speedWritten = mult;
                }
            }
            if (!wantSpeed && speedApplied) {
                if (speedPhys) {
                    mem.write(speedPhys + au::off::pp::kSpeed, speedBase);
                    mem.write(speedPhys + au::off::pp::kGhostSpeed, speedGhostBase);
                }
                speedApplied = false;
                speedPhys = 0;
                speedWritten = 1.0f;
            }
        } else if (speedApplied) {
            speedApplied = false;
            speedPhys = 0;
            speedWritten = 1.0f;
        }

        // --- auto task completer: throttled sweep of pending tasks ------------
        if (cfg.autoTasks && snap.inGame && !snap.inMeeting && snap.localPc &&
            mem.attached() && resolverReady && mem.writable() && now - lastAutoTaskTick >= 600) {
            lastAutoTaskTick = now;
            std::wstring m;
            const int done = au::completeTasks(mem, snap.localPc, m);
            if (done > 0) {
                actionMsg = m;
                actionMsgUntil = now + 2500;
            }
        }

        // --- runtime stats -----------------------------------------------------
        const uint64_t tnow = GetTickCount64();
        stats.pid = mem.attached() ? mem.pid() : 0;
        stats.isHost = snap.isHost;
        stats.hostId = snap.hostId;
        stats.clientId = snap.clientId;
        stats.gameState = snap.gameState;
        stats.uptimeSec = static_cast<uint32_t>((tnow - appStart) / 1000);
        stats.matchSec = matchActive ? static_cast<uint32_t>((tnow - matchStarted) / 1000) : 0;
        stats.historyCount = static_cast<int>(history.size());

        events.erase(std::remove_if(events.begin(), events.end(),
                                    [&](const au::OverlayEvent& e) { return e.until <= tnow; }),
                     events.end());

        // --- draw ----------------------------------------------------------------
        const DWORD overlayInterval = cfg.perfMode ? 33 : 0;
        if (wantOverlay && (overlayInterval == 0 || now - lastOverlayTick >= overlayInterval)) {
            lastOverlayTick = now;
            const bool espOn = cfg.master && cfg.quickToggle;
            LARGE_INTEGER o0{}, o1{};
            QueryPerformanceCounter(&o0);
            au::renderOverlay(overlay, snap, cfg, stats, events, espOn);
            QueryPerformanceCounter(&o1);
            const double ovMs = (o1.QuadPart - o0.QuadPart) * 1000.0 / static_cast<double>(qpf.QuadPart);
            ovAccumMs += ovMs;
            ++ovFrames;
        }

        const DWORD pushInterval = cfg.perfMode ? 250 : 100;
        if (now - lastPushTick >= pushInterval) {
            lastPushTick = now;
            std::wstring status = snap.status;
            if (now < actionMsgUntil && !actionMsg.empty()) status = actionMsg;
            au::menuSetStatus(menu, status, static_cast<int>(snap.players.size()), mem.attached());
            au::menuSetSnapshot(menu, snap);
            au::menuSetRuntime(menu, stats);
        }

        // --- frame timing / fps throttle -----------------------------------------
        LARGE_INTEGER frameEndQpc{};
        QueryPerformanceCounter(&frameEndQpc);
        const double iterMs = (frameEndQpc.QuadPart - frameStartQpc.QuadPart) * 1000.0 /
                              static_cast<double>(qpf.QuadPart);
        frameStartQpc = frameEndQpc;
        fpsAccumMs += iterMs;
        ++fpsFrames;
        if (now - fpsWindowTick >= 500) {
            const double elapsed = static_cast<double>(now - fpsWindowTick);
            stats.fps = elapsed > 0.0 ? static_cast<float>(fpsFrames * 1000.0 / elapsed) : 0.0f;
            stats.frameMs = fpsFrames > 0 ? static_cast<float>(fpsAccumMs / fpsFrames) : 0.0f;
            stats.overlayMs = ovFrames > 0 ? static_cast<float>(ovAccumMs / ovFrames) : 0.0f;
            fpsFrames = 0;
            ovFrames = 0;
            fpsAccumMs = 0.0;
            ovAccumMs = 0.0;
            fpsWindowTick = now;
            PROCESS_MEMORY_COUNTERS pmc{};
            if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) {
                stats.memMb = static_cast<uint32_t>(pmc.WorkingSetSize / (1024 * 1024));
            }
        }

        DWORD sleepMs = cfg.perfMode ? 12 : 4;
        if (cfg.fpsLimit >= 30 && cfg.fpsLimit <= 240) {
            const double budget = 1000.0 / static_cast<double>(cfg.fpsLimit);
            if (iterMs < budget) sleepMs = static_cast<DWORD>(std::max(1.0, std::floor(budget - iterMs)));
        }
        Sleep(sleepMs);
    }
}
