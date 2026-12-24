#include "game.hpp"
#include "offsets.hpp"
#include <algorithm>
#include <windows.h>

namespace au {

namespace {

// Reads the player name out of NetworkedPlayerInfo.Outfits (Dictionary<int, PlayerOutfit>).
// Prefers the Default outfit entry (key 0), otherwise the first valid entry.
bool readOutfit(const Memory& mem, uint64_t outfitsDict, std::wstring& name, int& colorId) {
    name.clear();
    colorId = 0;
    if (!outfitsDict) return false;
    uint64_t entries = 0;
    int32_t count = 0;
    if (!mem.read(outfitsDict + off::kDict_Entries, entries) || !entries) return false;
    if (!mem.read(outfitsDict + off::kDict_Count, count)) return false;
    if (count <= 0 || count > off::kMaxOutfits) count = std::clamp<int>(count, 0, off::kMaxOutfits);
    if (count == 0) return false;

    int32_t arrLen = 0;
    if (!mem.read(entries + off::kArray_MaxLen, arrLen)) return false;
    const int32_t limit = std::clamp<int32_t>(std::min<int32_t>(arrLen, count), 0, off::kMaxOutfits);

    bool gotName = false;
    int fallbackColor = 0;
    std::wstring fallbackName;
    for (int32_t i = 0; i < limit; ++i) {
        const uint64_t rec = entries + off::kArray_Data + static_cast<uint64_t>(i) * off::kDictEntry_Stride;
        int32_t key = -1;
        uint64_t value = 0;
        if (!mem.read(rec + 0x8, key) || !mem.read(rec + off::kDictEntry_Value, value) || !value) continue;
        uint64_t nameStr = 0;
        int32_t cid = 0;
        if (!mem.read(value + off::outfit::kPlayerName, nameStr) || !nameStr) continue;
        std::wstring tmp;
        if (!mem.readIl2CppString(nameStr, tmp) || tmp.empty()) continue;
        mem.read(value + off::outfit::kColorId, cid);
        if (key == off::kOutfitTypeDefault) {
            name = tmp;
            colorId = cid;
            gotName = true;
            break;
        }
        if (fallbackName.empty()) {
            fallbackName = tmp;
            fallbackColor = cid;
        }
    }
    if (!gotName && !fallbackName.empty()) {
        name = fallbackName;
        colorId = fallbackColor;
        gotName = true;
    }
    return gotName;
}

// Small lookup of GameData.AllPlayers entries by PlayerId, used when a
// PlayerControl hasn't cached its NetworkedPlayerInfo yet.
struct InfoRef {
    uint8_t playerId = 0;
    uint64_t info = 0;
};

int readInfoList(const Memory& mem, const Resolver& resolver, InfoRef* out, int cap) {
    if (!resolver.gameDataClass()) return 0;
    uint64_t gdStatics = 0;
    if (!mem.read(resolver.gameDataClass() + off::kClass_StaticFields, gdStatics) || !gdStatics) return 0;
    uint64_t instance = 0;
    if (!mem.read(gdStatics + off::gd::kStaticInstance, instance) || !instance) return 0;
    uint64_t list = 0;
    if (!mem.read(instance + off::gd::kAllPlayers, list) || !list) return 0;
    uint64_t items = 0;
    int32_t size = 0;
    if (!mem.read(list + off::kList_Items, items) || !items) return 0;
    if (!mem.read(list + off::kList_Size, size)) return 0;
    const int n = std::clamp<int>(size, 0, cap);
    int wrote = 0;
    for (int i = 0; i < n; ++i) {
        uint64_t info = 0;
        if (!mem.read(items + off::kArray_Data + static_cast<uint64_t>(i) * 8, info) || !info) continue;
        uint8_t id = 0;
        if (!mem.read(info + off::npi::kPlayerId, id)) continue;
        out[wrote++] = InfoRef{id, info};
    }
    return wrote;
}

uint64_t findInfoById(const InfoRef* refs, int n, uint8_t id) {
    for (int i = 0; i < n; ++i) {
        if (refs[i].playerId == id) return refs[i].info;
    }
    return 0;
}

// Poll-to-poll cache. pollGame runs on one thread (the main loop).
struct PollCache {
    uint64_t camObj = 0;
    uint64_t camPc = 0;
    uint64_t camRescanTick = 0;
    bool haveCam = false;
    Vec2 camCenter{};
    Vec2 camOffset{};
    uint64_t meetingHud = 0;
    int32_t hudState = -1;
    bool meetingActive = false;
    uint64_t hudCheckTick = 0;
    bool hudActive = false;
    uint64_t mainCam = 0;
    int camOrthoFails = 0;
    float ortho = 0.0f;
    bool orthoValid = false;
    DWORD camPollTick = 0;
};
PollCache g_poll;

// Polls UnityEngine.Camera.main.orthographicSize, throttled to 200 ms. The
// getters are IL2CPP icall thunks called from a remote worker thread (not the
// main-thread hook: that one only fires while AmongUsClient.Update runs, which
// stops when the game window loses focus). The camera object is re-validated
// every poll through UnityEngine.Object.m_CachedPtr; three failed reads drop
// it so the next poll re-fetches Camera.main.
void pollCameraOrtho(Memory& mem) {
    const DWORD now = GetTickCount();
    if (now - g_poll.camPollTick < 200) return;
    g_poll.camPollTick = now;

    auto camAlive = [&mem](uint64_t cam) {
        uint64_t cached = 0;
        return cam != 0 && mem.read(cam + off::kObject_CachedPtr, cached) && cached != 0;
    };
    if (!camAlive(g_poll.mainCam)) {
        g_poll.mainCam = 0;
        uint64_t cam = 0;
        if (mem.invokeRva(off::fn::kCameraGetMain, 0, 0, 0, 0, &cam) && camAlive(cam)) {
            g_poll.mainCam = cam;
        }
    }
    if (!g_poll.mainCam) {
        g_poll.orthoValid = false;
        return;
    }
    float ortho = 0.0f;
    if (mem.invokeRvaFloat(off::fn::kCameraGetOrthographicSize, g_poll.mainCam, 0, 0, 0, &ortho) &&
        ortho >= off::kMinOrthoSize && ortho <= off::kMaxOrthoSize) {
        g_poll.ortho = ortho;
        g_poll.orthoValid = true;
        g_poll.camOrthoFails = 0;
    } else {
        g_poll.orthoValid = false;
        if (++g_poll.camOrthoFails >= 3) {
            g_poll.mainCam = 0;
            g_poll.camOrthoFails = 0;
        }
    }
}

// Finds the FollowerCamera instance whose Target is the local PlayerControl.
// Instance addresses are not in the class statics, so this walks pointers to
// the resolved Il2CppClass and validates Object.monitor == 0 + Target.
uint64_t findCamera(const Memory& mem, const Resolver& resolver, uint64_t localPc) {
    if (!resolver.followerCameraClass() || !localPc) return 0;
    const std::vector<uint64_t> hits = mem.findPointers(resolver.followerCameraClass(), 512);
    for (uint64_t h : hits) {
        uint64_t monitor = 0, target = 0;
        if (!mem.read(h + 0x8, monitor) || monitor != 0) continue;
        if (!mem.read(h + off::fc::kTarget, target) || target != localPc) continue;
        return h;
    }
    return 0;
}

// RoleManager is a DestroyableSingleton<T>; its _instance lives in the generic
// parent's static block, so the live component is found by scanning for objects
// whose klass is RoleManager and validating m_CachedPtr + a populated AllRoles.
uint64_t findRoleManager(const Memory& mem, const Resolver& resolver) {
    if (!resolver.roleManagerClass()) return 0;
    const std::vector<uint64_t> hits = mem.findPointers(resolver.roleManagerClass(), 256);
    for (uint64_t h : hits) {
        uint64_t monitor = 0, cached = 0, allRoles = 0, items = 0;
        int32_t size = 0;
        if (!mem.read(h + off::kObject_Monitor, monitor) || monitor != 0) continue;
        if (!mem.read(h + off::kObject_CachedPtr, cached) || !cached) continue;
        if (!mem.read(h + off::rm::kAllRoles, allRoles) || !allRoles) continue;
        if (!mem.read(allRoles + off::kList_Items, items) || !items) continue;
        if (!mem.read(allRoles + off::kList_Size, size) || size <= 0) continue;
        return h;
    }
    return 0;
}

} // namespace

bool initGame(const Memory& mem, Resolver& resolver, std::wstring& err) {
    return resolver.init(mem, err);
}

void pollGame(Memory& mem, const Resolver& resolver, Snapshot& out) {
    out.players.clear();
    out.localPc = 0;
    out.inGame = false;
    out.inMeeting = false;
    out.cam = Vec2{};
    out.ortho = 0.0f;
    out.orthoValid = false;
    out.totalTasks = 0;
    out.completedTasks = 0;
    out.hasTasks = false;
    out.hostId = -1;
    out.clientId = -1;
    out.isHost = false;
    out.gameState = 0;
    out.pingMs = -1;

    // Session gate: InnerNetClient.GameState (+0xAC) is Joined (1) in a lobby or
    // practice session and Started (2) in an online round. NotJoined (0) in the
    // main menu and Ended (3) after the round both mean "nothing to draw".
    if (resolver.amongUsClientClass()) {
        uint64_t st = 0, inst = 0;
        uint8_t gs = 0xFF;
        const bool ok = mem.read(resolver.amongUsClientClass() + off::kClass_StaticFields, st) && st &&
                        mem.read(st + off::auc::kStaticInstance, inst) && inst &&
                        mem.read(inst + off::auc::kGameState, gs);
        if (!ok || (gs != off::auc::kStateJoined && gs != off::auc::kStateStarted)) {
            g_poll.orthoValid = false;
            g_poll.mainCam = 0;
            out.ready = true;
            out.status = L"not in game";
            return;
        }
        out.gameState = gs;
        int32_t hostId = -1, clientId = -1;
        if (mem.read(inst + off::auc::kHostId, hostId) && mem.read(inst + off::auc::kClientId, clientId)) {
            out.hostId = hostId;
            out.clientId = clientId;
            out.isHost = hostId == clientId;
        }
        // Ping: InnerNetClient.connection is null in local/offline lobbies; a
        // live UDP connection keeps UdpConnection._pingMs in milliseconds.
        uint64_t conn = 0;
        float pingMs = 0.0f;
        if (mem.read(inst + off::auc::kConnection, conn) && conn &&
            mem.read(conn + off::auc::kConnectionPing, pingMs) &&
            pingMs >= 0.0f && pingMs < 5000.0f) {
            out.pingMs = static_cast<int>(pingMs + 0.5f);
        }
    }

    // Live camera orthographic size: the projection needs the size the game is
    // actually rendering with, not a hard-coded 16:9 guess.
    pollCameraOrtho(mem);
    out.ortho = g_poll.ortho;
    out.orthoValid = g_poll.orthoValid;

    // Meeting gate: Instance survives destroy and the state field keeps its last
    // value, so neither proves a meeting is on screen. The HUD counts only while
    // m_CachedPtr != 0 and Behaviour.get_isActiveAndEnabled returns true; the call
    // is throttled to 200 ms and an unanswerable call means "not in meeting".
    if (resolver.meetingHudClass()) {
        uint64_t st = 0, inst = 0, cached = 0;
        int32_t state = -1;
        bool active = false;
        if (mem.read(resolver.meetingHudClass() + off::kClass_StaticFields, st) && st &&
            mem.read(st + off::mh::kStaticInstance, inst) && inst &&
            mem.read(inst + off::kObject_CachedPtr, cached) && cached != 0 &&
            mem.read(inst + off::mh::kState, state) &&
            state >= 0 && state <= off::mh::kStateLastFinal) {
            const DWORD now = GetTickCount();
            if (inst != g_poll.meetingHud || state != g_poll.hudState || now - g_poll.hudCheckTick > 200) {
                g_poll.hudCheckTick = now;
                g_poll.meetingHud = inst;
                g_poll.hudState = state;
                uint64_t ret = 0;
                g_poll.hudActive = mem.invokeRva(off::fn::kGetIsActiveAndEnabled, inst, 0, 0, 0, &ret) &&
                                   (ret & 0xFF) != 0;
            }
            active = g_poll.hudActive;
        }
        g_poll.meetingActive = active;
    }
    out.inMeeting = g_poll.meetingActive;

    // static_fields is allocated lazily by il2cpp when PlayerControl is first used,
    // so read the block pointer every poll instead of caching it at resolve time.
    uint64_t pcStatics = 0;
    if (!resolver.playerControlClass() ||
        !mem.read(resolver.playerControlClass() + off::kClass_StaticFields, pcStatics) || !pcStatics) {
        out.ready = true; // class resolved, waiting for the game to load it
        out.status = L"ready - join a lobby";
        return;
    }
    out.ready = true;

    uint64_t local = 0;
    uint64_t list = 0;
    if (!mem.read(pcStatics + off::pc::kStaticLocalPlayer, local) ||
        !mem.read(pcStatics + off::pc::kStaticAllPlayerControls, list)) {
        out.status = L"statics unreadable";
        return;
    }
    out.localPc = local;
    if (!list) {
        out.status = L"not in a lobby";
        return;
    }

    uint64_t items = 0;
    int32_t size = 0;
    if (!mem.read(list + off::kList_Items, items) || !items ||
        !mem.read(list + off::kList_Size, size) || size <= 0) {
        out.status = L"not in a lobby";
        return;
    }
    const int count = std::clamp<int>(size, 0, off::kMaxPlayers);

    InfoRef infos[off::kMaxPlayers]{};
    const int infoCount = readInfoList(mem, resolver, infos, off::kMaxPlayers);

    // Global task bar: GameData.Instance -> TotalTasks / CompletedTasks.
    if (resolver.gameDataClass()) {
        uint64_t gdStatics = 0;
        if (mem.read(resolver.gameDataClass() + off::kClass_StaticFields, gdStatics) && gdStatics) {
            uint64_t instance = 0;
            if (mem.read(gdStatics + off::gd::kStaticInstance, instance) && instance) {
                int32_t total = 0, done = 0;
                if (mem.read(instance + off::gd::kTotalTasks, total) &&
                    mem.read(instance + off::gd::kCompletedTasks, done) &&
                    total >= 0 && total < 100000 && done >= 0 && done <= total) {
                    out.totalTasks = total;
                    out.completedTasks = done;
                    out.hasTasks = total > 0;
                }
            }
        }
    }

    // Camera tracking: cached per local player; re-resolved on a new local
    // object or when the cached instance stops pointing at it.
    if (g_poll.camPc != local) {
        g_poll.camPc = local;
        g_poll.camObj = 0;
        g_poll.camRescanTick = 0;
        g_poll.haveCam = false;
    }
    if (g_poll.camObj) {
        uint64_t target = 0;
        if (!mem.read(g_poll.camObj + off::fc::kTarget, target) || target != local) {
            g_poll.camObj = 0;
            g_poll.haveCam = false;
        }
    }
    if (!g_poll.camObj && local && resolver.followerCameraClass()) {
        const DWORD now = GetTickCount();
        // A miss walks the whole committed heap (~700 ms); back off so the poll
        // loop keeps its 8 ms cadence between retries.
        if (now - g_poll.camRescanTick > 2000) {
            g_poll.camRescanTick = now;
            g_poll.camObj = findCamera(mem, resolver, local);
        }
    }
    if (g_poll.camObj) {
        Vec2 center{}, offv{};
        if (mem.read(g_poll.camObj + off::fc::kCenterPosition, center) &&
            mem.read(g_poll.camObj + off::fc::kOffset, offv)) {
            g_poll.camCenter = center;
            g_poll.camOffset = offv;
            g_poll.haveCam = true;
        } else {
            g_poll.camObj = 0;
            g_poll.haveCam = false;
        }
    }
    if (g_poll.haveCam) out.cam = g_poll.camCenter;

    for (int i = 0; i < count; ++i) {
        uint64_t pc = 0;
        if (!mem.read(items + off::kArray_Data + static_cast<uint64_t>(i) * 8, pc) || !pc) continue;

        uint64_t info = 0;
        uint8_t pid = 0;
        if (!mem.read(pc + off::pc::kCachedPlayerData, info) || !info) {
            if (mem.read(pc + off::pc::kPlayerId, pid)) info = findInfoById(infos, infoCount, pid);
        }
        if (!info) continue;

        uint64_t netTransform = 0;
        if (!mem.read(pc + off::pc::kNetTransform, netTransform) || !netTransform) continue;
        Vec2 pos{};
        if (!mem.read(netTransform + off::cnt::kLastPosition, pos)) continue;

        PlayerEsp p;
        p.pc = pc;
        p.info = info;
        p.pos = pos;
        p.local = (pc == local);

        uint16_t role = 0;
        uint8_t dead = 0, disc = 0, inVent = 0;
        mem.read(info + off::npi::kRoleType, role);
        mem.read(info + off::npi::kIsDead, dead);
        mem.read(info + off::npi::kDisconnected, disc);
        mem.read(pc + off::pc::kInVent, inVent);
        p.role = role;
        p.dead = dead != 0;
        p.disconnected = disc != 0;
        p.inVent = inVent != 0;
        uint8_t infoPid = 0;
        if (mem.read(info + off::npi::kPlayerId, infoPid)) p.pid = infoPid;

        uint64_t outfits = 0;
        mem.read(info + off::npi::kOutfits, outfits);
        int colorId = 0;
        std::wstring name;
        if (!readOutfit(mem, outfits, name, colorId)) name = L"???";
        p.name = name;
        p.colorId = colorId;

        if (p.local && g_poll.haveCam) {
            // Local NetTransform lastPosition is not refreshed for the owned
            // player; camera centre minus its follow offset is the real spot.
            p.pos.x = g_poll.camCenter.x - g_poll.camOffset.x;
            p.pos.y = g_poll.camCenter.y - g_poll.camOffset.y;
        }
        if (p.local) out.cam = g_poll.haveCam ? g_poll.camCenter : p.pos;
        out.players.push_back(std::move(p));
    }

    out.inGame = out.localPc != 0 && !out.players.empty();
    if (out.inGame) {
        out.status = out.inMeeting ? L"in meeting - ESP hidden" : L"in game";
    } else {
        out.status = L"waiting for lobby";
    }
}

bool makeImpostor(Memory& mem, const Resolver& resolver, const Snapshot& snap, std::wstring& msg) {
    if (!mem.writable()) { msg = L"no write access"; return false; }
    if (!snap.inGame || !snap.localPc) { msg = L"not in game"; return false; }
    uint64_t info = 0, role = 0;
    if (!mem.read(snap.localPc + off::pc::kCachedPlayerData, info) || !info) {
        msg = L"no player data";
        return false;
    }
    if (!mem.read(info + off::npi::kRoleBehaviour, role) || !role) {
        msg = L"wait for round start (role not assigned)";
        return false;
    }
    uint16_t cur = 0;
    mem.read(info + off::npi::kRoleType, cur);
    if (roleIsImpostor(cur)) { msg = L"already impostor"; return false; }

    // RpcSetRole starts CoSetRole via StartCoroutine (RoleManager.SetRole ->
    // RoleBehaviour.Initialize -> TextMeshPro) on the calling thread. Run it on
    // Unity's main thread; a CreateRemoteThread worker crashes the game there.
    if (!mem.invokeMainRva(off::pc::kRpcSetRole, snap.localPc, off::kRoleImpostor, 0)) {
        msg = L"RpcSetRole main-thread call failed";
        return false;
    }

    // The host's own broadcast never reaches itself; local application comes
    // from CoSetRole only when AmClient (ClientId > 0). Give it a moment, then
    // apply via RoleManager.SetRole on the main thread if the role did not land.
    uint16_t nowRole = 0;
    for (int i = 0; i < 40; ++i) {
        Sleep(10);
        if (mem.read(info + off::npi::kRoleType, nowRole) && roleIsImpostor(nowRole)) {
            msg = L"impostor (RPC + local role)";
            return true;
        }
    }
    int32_t hostId = 0, clientId = 0;
    bool host = false;
    if (resolver.amongUsClientClass()) {
        uint64_t st = 0, inst = 0;
        if (mem.read(resolver.amongUsClientClass() + off::kClass_StaticFields, st) && st &&
            mem.read(st + off::auc::kStaticInstance, inst) && inst &&
            mem.read(inst + off::auc::kHostId, hostId) &&
            mem.read(inst + off::auc::kClientId, clientId)) {
            host = hostId == clientId; // AmongUsClient.AmHost
        }
    }
    if (host) {
        const uint64_t rm = findRoleManager(mem, resolver);
        if (rm && mem.invokeMainRva(off::fn::kRoleManagerSetRole, rm, snap.localPc, off::kRoleImpostor)) {
            Sleep(100);
            if (mem.read(info + off::npi::kRoleType, nowRole) && roleIsImpostor(nowRole)) {
                msg = L"impostor (host local role)";
                return true;
            }
        }
        msg = L"RPC sent; host local role apply failed";
        return false;
    }
    msg = L"impostor role sent (waiting for host)";
    return true;
}

bool killAll(Memory& mem, const Snapshot& snap, std::wstring& msg) {
    if (!mem.writable()) { msg = L"no write access"; return false; }
    if (!snap.inGame || !snap.localPc) { msg = L"not in game"; return false; }
    int killed = 0;
    for (const auto& p : snap.players) {
        if (p.local || p.dead || p.disconnected || !p.pc) continue;
        // RpcMurderPlayer runs the local MurderPlayer animations/coroutines on
        // the calling thread, so it must run on Unity's main thread.
        if (mem.invokeMainRva(off::pc::kRpcMurderPlayer, snap.localPc, p.pc, 1)) ++killed;
        Sleep(20); // let the game's RPC send finish before the next one
    }
    if (killed == 0) { msg = L"no living targets"; return false; }
    msg = L"murder RPC sent: " + std::to_wstring(killed);
    return true;
}

bool setNoclip(Memory& mem, uint64_t pc, bool on, std::wstring& msg) {
    if (!mem.writable()) { msg = L"no write access"; return false; }
    uint64_t collider = 0;
    if (!pc || !mem.read(pc + off::pc::kCollider, collider) || !collider) {
        msg = L"collider not found";
        return false;
    }
    // isTrigger: walls stop colliding, task/vote triggers still fire.
    if (!mem.invokeRva(off::fn::kSetColliderIsTrigger, collider, on ? 1 : 0)) {
        msg = L"collider call failed";
        return false;
    }
    msg = on ? L"noclip on" : L"noclip off";
    return true;
}

int completeTasks(Memory& mem, uint64_t pc, std::wstring& msg) {
    if (!mem.writable()) { msg = L"no write access"; return 0; }
    if (!pc) { msg = L"not in game"; return 0; }
    uint64_t list = 0;
    if (!mem.read(pc + off::pc::kMyTasks, list) || !list) { msg = L"no task list"; return 0; }

    // Walk backwards so a completed task being removed from myTasks does not
    // shift the indices still queued behind it; re-read items every step
    // because the backing array can be reallocated.
    int32_t size = 0;
    if (!mem.read(list + off::kList_Size, size)) { msg = L"task list unreadable"; return 0; }
    int done = 0;
    for (int i = std::clamp<int>(size, 0, off::kMaxTasks) - 1; i >= 0; --i) {
        uint64_t items = 0;
        if (!mem.read(list + off::kList_Items, items) || !items) break;
        uint64_t task = 0;
        if (!mem.read(items + off::kArray_Data + static_cast<uint64_t>(i) * 8, task) || !task) continue;
        int32_t step = 0, maxStep = 0;
        if (!mem.read(task + off::pt::kTaskStep, step) || !mem.read(task + off::pt::kMaxStep, maxStep)) continue;
        if (maxStep <= 0 || maxStep > 16 || step < 0 || step >= maxStep) continue;
        // CompleteTask plays task effects and sends RpcCompleteTask; both must
        // run on Unity's main thread.
        if (mem.invokeMainRva(off::pc::kCompleteTask, pc, static_cast<uint64_t>(i))) ++done;
        Sleep(15);
    }
    if (done > 0) msg = L"tasks completed: " + std::to_wstring(done);
    else msg = L"no tasks to complete";
    return done;
}

const wchar_t* roleName(uint16_t role) {
    switch (role) {
        case 0:  return L"Crewmate";
        case 1:  return L"Impostor";
        case 2:  return L"Scientist";
        case 3:  return L"Engineer";
        case 4:  return L"Guardian Angel";
        case 5:  return L"Shapeshifter";
        case 6:  return L"Crewmate Ghost";
        case 7:  return L"Impostor Ghost";
        case 8:  return L"Noisemaker";
        case 9:  return L"Phantom";
        case 10: return L"Tracker";
        case 12: return L"Detective";
        case 18: return L"Viper";
        case 19: return L"Judge";
        case 21: return L"Spirit Guide";
        default: return L"Unknown";
    }
}

bool roleIsImpostor(uint16_t role) {
    switch (role) {
        case 1: case 5: case 7: case 9: case 18:
            return true;
        default:
            return false;
    }
}

uint32_t colorRgb(int colorId) {
    // Among Us ColorId palette (0..17).
    static const uint32_t kColors[] = {
        0xC51111, // Red
        0x132ED1, // Blue
        0x117F2D, // Green
        0xED54BA, // Pink
        0xEF7D0D, // Orange
        0xF5F557, // Yellow
        0x3F474E, // Black (lifted below for colorkey)
        0xD6E0F0, // White
        0x6B2FBB, // Purple
        0x71491E, // Brown
        0x38FEDC, // Cyan
        0x50EF39, // Lime
        0x7A8A9E, // Gray-ish (modded)
        0x9AD8E0, // modded
        0x7A3E1E, // modded
        0xC8A46E, // modded
        0xE6C3A8, // modded
        0xD4E0F0, // modded
    };
    uint32_t c = kColors[static_cast<size_t>(std::clamp(colorId, 0, 17))];
    // Colorkey is pure black: clamp any near-black channel value up so the box stays visible.
    if ((c & 0xFF) < 0x28) c |= 0x30;
    if (((c >> 8) & 0xFF) < 0x28) c |= 0x3000;
    if (((c >> 16) & 0xFF) < 0x28) c |= 0x300000;
    return c;
}

} // namespace au
