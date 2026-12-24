#pragma once
#include "il2cpp.hpp"
#include <cstdint>
#include <string>
#include <vector>

namespace au {

struct Vec2 {
    float x = 0, y = 0;
};

struct PlayerEsp {
    uint64_t pc = 0;
    uint64_t info = 0;
    uint8_t pid = 0;                 // NetworkedPlayerInfo.PlayerId (client id)
    std::wstring name;
    Vec2 pos;
    uint16_t role = 0;
    int colorId = 0;
    bool dead = false;
    bool local = false;
    bool inVent = false;
    bool disconnected = false;
};

struct Snapshot {
    bool ready = false;              // resolver live
    bool inGame = false;             // session started, local player + roster present
    bool inMeeting = false;          // MeetingHud live (voting / results)
    std::wstring status;             // human-readable state for the menu
    Vec2 cam;                        // gameplay camera centre (world)
    float ortho = 0.0f;              // live Camera.main.orthographicSize (valid when orthoValid)
    bool orthoValid = false;
    uint64_t localPc = 0;
    int totalTasks = 0;              // GameData.TotalTasks
    int completedTasks = 0;          // GameData.CompletedTasks
    bool hasTasks = false;
    // Lobby identity: AmongUsClient.HostId / ClientId and InnerNetClient.GameState.
    int hostId = -1;
    int clientId = -1;
    bool isHost = false;
    uint8_t gameState = 0;
    int pingMs = -1;                 // InnerNetClient.connection._pingMs (-1 = unknown)
    std::vector<PlayerEsp> players;
};

// One-shot init after attach: runs the metadata/class resolver.
bool initGame(const Memory& mem, Resolver& resolver, std::wstring& err);

// Per-frame read: fills the snapshot from the live process. Never throws.
// Needs a non-const Memory because meeting-close disambiguation calls the
// game's Behaviour.get_isActiveAndEnabled on the HUD object.
void pollGame(Memory& mem, const Resolver& resolver, Snapshot& out);

// --- Active features (remote calls into GameAssembly) ---------------------------
// Make the local player an impostor for everyone. Requires a running round
// (role already assigned). Host: broadcasts RpcSetRole then applies the role
// locally through RoleManager.SetRole; client: RpcSetRole handles both.
bool makeImpostor(Memory& mem, const Resolver& resolver, const Snapshot& snap, std::wstring& msg);
// Kill every other living player via the MurderPlayer RPC from the local player.
bool killAll(Memory& mem, const Snapshot& snap, std::wstring& msg);
// Toggle wall collision off/on by flipping the local collider to a trigger.
bool setNoclip(Memory& mem, uint64_t pc, bool on, std::wstring& msg);
// Auto task completer: completes each unfinished task on the local player via
// PlayerControl.CompleteTask(idx) on Unity's main thread. Returns how many
// tasks were completed this pass (0 when none pending or nothing readable).
int completeTasks(Memory& mem, uint64_t pc, std::wstring& msg);

// RoleTypes -> display name (Among Us build 26576233 enum values).
const wchar_t* roleName(uint16_t role);
bool roleIsImpostor(uint16_t role);
// Outfit color slot -> RGB for the ESP box.
uint32_t colorRgb(int colorId);

} // namespace au
