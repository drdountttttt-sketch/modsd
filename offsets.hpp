#pragma once
#include <cstdint>

// Among Us - Steam build 26576233
// Unity 2022.3.44f1 | IL2CPP metadata/runtime v31 | x64 | GameAssembly.dll 55,213,056 bytes
//
// Source of record: Il2CppDumper v6.7.46 against GameAssembly.dll +
// Among Us_Data/il2cpp_data/Metadata/global-metadata.dat (dump.cs + il2cpp.h).
// Every build-pinned number lives in this one file. Game patch -> re-dump,
// regenerate this block, rebuild. Nothing else hard-codes a field offset.
namespace au::off {

inline constexpr uint32_t kMetadataVersion = 31;
inline constexpr uint32_t kMetadataMagic   = 0xFAB11BAF;

// --- IL2CPP runtime v31, x64 -----------------------------------------------------
// Il2CppClass (il2cpp.h): _1 is 0xB8 bytes, then static_fields, rgctx_data, _2.
inline constexpr uint64_t kClass_Name          = 0x10;  // const char*  (metadata string)
inline constexpr uint64_t kClass_Namespace     = 0x18;  // const char*  (metadata string)
inline constexpr uint64_t kClass_ByValArgData  = 0x20;  // Il2CppType.data -> self for non-generic
inline constexpr uint64_t kClass_Self          = 0x78;  // Il2CppClass.klass -> self
inline constexpr uint64_t kClass_StaticFields  = 0xB8;  // void* static_fields block

inline constexpr uint64_t kObject_Klass     = 0x00;
inline constexpr uint64_t kObject_Monitor   = 0x08;
inline constexpr uint64_t kObject_CachedPtr = 0x10;     // UnityEngine.Object.m_CachedPtr (0 once destroyed)
inline constexpr uint64_t kArray_MaxLen = 0x18;         // int32
inline constexpr uint64_t kArray_Data   = 0x20;         // first element
inline constexpr uint64_t kList_Items   = 0x10;         // T[] _items
inline constexpr uint64_t kList_Size    = 0x18;         // int32 _size
inline constexpr uint64_t kString_Len   = 0x10;         // int32
inline constexpr uint64_t kString_Chars = 0x14;         // UTF-16LE chars

// Dictionary<TKey,TValue> (mscorlib): _buckets 0x10, _entries 0x18, _count 0x20.
// Entry<int,T>: hashCode 0x0, next 0x4, key 0x8, pad 0xC, value 0x10, stride 0x18.
inline constexpr uint64_t kDict_Entries    = 0x18;
inline constexpr uint64_t kDict_Count      = 0x20;
inline constexpr uint64_t kDictEntry_Value = 0x10;
inline constexpr uint64_t kDictEntry_Stride = 0x18;

// --- Metadata header (global-metadata.dat v31, int32 fields) ---------------------
// [0] magic [1] version [2..5] stringLiteral(Data) [6] stringsOffset [7] stringsSize
inline constexpr uint32_t kMetaHdr_Magic        = 0x00;
inline constexpr uint32_t kMetaHdr_Version      = 0x04;
inline constexpr uint32_t kMetaHdr_StringsOff   = 0x18;
inline constexpr uint32_t kMetaHdr_StringsSize  = 0x1C;

// --- Game classes ----------------------------------------------------------------
// PlayerControl (TypeDefIndex 1478)
namespace pc {
inline constexpr uint64_t kPlayerId        = 0x38;  // byte
inline constexpr uint64_t kCachedPlayerData = 0x78; // NetworkedPlayerInfo*
inline constexpr uint64_t kInVent          = 0x68;  // bool
inline constexpr uint64_t kCollider        = 0xD0;  // Collider2D* (wall collision)
inline constexpr uint64_t kNetTransform    = 0xE0;  // CustomNetworkTransform*
inline constexpr uint64_t kMyPhysics       = 0xD8;  // PlayerPhysics*
inline constexpr uint64_t kMyTasks         = 0x100; // List<PlayerTask>
inline constexpr uint64_t kStaticLocalPlayer       = 0x00; // PlayerControl.LocalPlayer
inline constexpr uint64_t kStaticAllPlayerControls = 0x08; // List<PlayerControl>
// Instance methods (managed ABI: rcx = this, rdx = arg0, r8 = arg1).
inline constexpr uint32_t kRpcSetRole       = 0x6F4090; // void RpcSetRole(RoleTypes, bool)
inline constexpr uint32_t kRpcMurderPlayer  = 0x6F3140; // void RpcMurderPlayer(PlayerControl, bool)
inline constexpr uint32_t kCompleteTask     = 0x6EBB70; // void CompleteTask(uint idx)
} // namespace pc

// PlayerPhysics (TypeDefIndex 1494): TrueSpeed reads Speed (0x50) times the
// role/options SpeedMod; GhostSpeed (0x54) is the dead-player equivalent.
namespace pp {
inline constexpr uint64_t kSpeed      = 0x50; // float
inline constexpr uint64_t kGhostSpeed = 0x54; // float
} // namespace pp

// NormalPlayerTask (TypeDefIndex 1945) progress fields, used to skip tasks
// that are already complete before calling CompleteTask.
namespace pt {
inline constexpr uint64_t kTaskStep = 0x4C; // int32
inline constexpr uint64_t kMaxStep  = 0x50; // int32
} // namespace pt

// NetworkedPlayerInfo (TypeDefIndex 692)
namespace npi {
inline constexpr uint64_t kPlayerId   = 0x38;  // byte
inline constexpr uint64_t kRoleType   = 0x50;  // ushort (RoleTypes : ushort)
inline constexpr uint64_t kOutfits    = 0x58;  // Dictionary<PlayerOutfitType, PlayerOutfit>
inline constexpr uint64_t kDisconnected = 0x64; // bool
inline constexpr uint64_t kRoleBehaviour = 0x68; // RoleBehaviour* (null until roles assigned)
inline constexpr uint64_t kIsDead     = 0x78;  // bool
inline constexpr uint64_t kWasEjected = 0x79;  // bool
} // namespace npi

// NetworkedPlayerInfo+PlayerOutfit (TypeDefIndex 688)
namespace outfit {
inline constexpr uint64_t kColorId    = 0x10;  // int
inline constexpr uint64_t kPlayerName = 0x40;  // string*
} // namespace outfit

// GameData (TypeDefIndex 686)
namespace gd {
inline constexpr uint64_t kStaticInstance = 0x00;  // GameData.Instance
inline constexpr uint64_t kAllPlayers     = 0x20;  // List<NetworkedPlayerInfo>
inline constexpr uint64_t kTotalTasks     = 0x30;  // int32
inline constexpr uint64_t kCompletedTasks = 0x34;  // int32
} // namespace gd

// CustomNetworkTransform (TypeDefIndex 1052)
namespace cnt {
inline constexpr uint64_t kLastPosition = 0x64; // Vector2 (x float @0x64, y float @0x68)
} // namespace cnt

// NetworkedPlayerInfo.Outfits key 0 is the Default outfit; used first, else first entry.
inline constexpr int kOutfitTypeDefault = 0;

// AmongUsClient (TypeDefIndex 1406, inherits InnerNetClient; Instance is a static of the class)
namespace auc {
inline constexpr uint64_t kStaticInstance = 0x00; // AmongUsClient.Instance
inline constexpr uint64_t kHostId         = 0x4C; // int32
inline constexpr uint64_t kClientId       = 0x50; // int32 (AmClient = ClientId > 0)
inline constexpr uint64_t kGameState      = 0xAC; // byte InnerNetClient.GameStates
// InnerNetClient.connection (UnityUdpClientConnection*) at +0x38; UdpConnection._pingMs float at +0xC0.
inline constexpr uint64_t kConnection     = 0x38;
inline constexpr uint64_t kConnectionPing = 0xC0;
// InnerNetClient.GameStates (NOT AmongUsClient+0x44 GameStates):
// NotJoined 0 (menu), Joined 1 (lobby / practice), Started 2 (online round), Ended 3.
inline constexpr uint8_t  kStateNotJoined = 0;
inline constexpr uint8_t  kStateJoined    = 1;
inline constexpr uint8_t  kStateStarted   = 2;
inline constexpr uint8_t  kStateEnded     = 3;
} // namespace auc

// MeetingHud (TypeDefIndex 1022)
namespace mh {
inline constexpr uint64_t kStaticInstance = 0x00; // MeetingHud.Instance
inline constexpr uint64_t kState          = 0xE0; // int32 MeetingStates
// Animating 0, Discussion 1, NotVoted 2, Voted 3, Results 4, Proceeding 5.
// Instance is never nulled on destroy and the field keeps its last value after
// a meeting closes. Liveness = Object.m_CachedPtr != 0; states 0/4/5 are only
// trusted while Behaviour.get_isActiveAndEnabled also reports true.
inline constexpr int32_t  kStateFirstLive = 1;
inline constexpr int32_t  kStateLastLive  = 3;
inline constexpr int32_t  kStateLastFinal = 5;
} // namespace mh

// RoleManager (TypeDefIndex 1677): AllRoles list, SetRole is the host-side
// local role application (RpcSetRole skips its local CoSetRole for the host).
namespace rm {
inline constexpr uint64_t kAllRoles = 0x28; // List<RoleBehaviour>
} // namespace rm

// FollowerCamera (TypeDefIndex 545): the gameplay camera that tracks LocalPlayer.
namespace fc {
inline constexpr uint64_t kTarget         = 0x20; // MonoBehaviour* (set to LocalPlayer)
inline constexpr uint64_t kOffset         = 0x28; // Vector2
inline constexpr uint64_t kCenterPosition = 0x40; // Vector2 (world centre read by ESP)
} // namespace fc

// RoleTypes (ushort)
inline constexpr uint16_t kRoleImpostor = 1;

// --- Native / Unity methods called through the remote trampoline ----------------
namespace fn {
inline constexpr uint32_t kSetColliderIsTrigger   = 0x2364F50; // Collider2D.set_isTrigger(bool)
inline constexpr uint32_t kGetIsActiveAndEnabled  = 0x2307040; // Behaviour.get_isActiveAndEnabled()
inline constexpr uint32_t kRoleManagerSetRole     = 0x73CD50;  // void RoleManager.SetRole(PlayerControl, RoleTypes)
// Main-thread call hook: AmongUsClient.Update is exactly
//   33 D2            xor edx, edx
//   E9 A9 50 1F 00   jmp InnerNetClient.Update (0x85AF40)
// followed by 16-byte alignment CC padding. The stub rewrites those 14 bytes
// to jump to the trampoline, replays the original tail-jump, and dispatches
// queued managed calls on Unity's main thread.
inline constexpr uint32_t kAmongUsClientUpdate    = 0x665E90; // AmongUsClient.Update
inline constexpr uint32_t kInnerNetClientUpdate   = 0x85AF40; // InnerNetClient.Update (tail target)
// UnityEngine.Camera (dump.cs TypeDefIndex 13990). These are the IL2CPP icall
// thunks: each resolves Unity's native function once through a module global
// and tail-jumps to it. get_main returns Camera* in rax; get_orthographicSize
// reads rcx = Camera* and returns the live orthographicSize float in xmm0.
inline constexpr uint32_t kCameraGetMain           = 0x22CB5C0; // static Camera get_main()
inline constexpr uint32_t kCameraGetOrthographicSize = 0x22CB720; // float get_orthographicSize()
} // namespace fn

// --- Game constants --------------------------------------------------------------
// Gameplay camera is orthographic. Zoom mods pin Camera.main.orthographicSize at 3.0
// on 16:9; CameraSafeArea keeps vertical scale. The live value is polled from
// Camera.get_orthographicSize every 200 ms; kDefaultOrthoSize is the fallback.
inline constexpr float kDefaultOrthoSize = 3.0f;
inline constexpr float kMinOrthoSize     = 0.5f;
inline constexpr float kMaxOrthoSize     = 20.0f;

// World half extents of a player sprite used for the ESP box (world units).
inline constexpr float kPlayerHalfWidth  = 0.34f;
inline constexpr float kPlayerHalfHeight = 0.52f;

inline constexpr int kMaxPlayers = 32;   // clamp on list reads; lobby cap is 15
inline constexpr int kMaxOutfits = 16;   // clamp on outfit dictionary entries
inline constexpr int kMaxTasks = 32;     // clamp on PlayerControl.myTasks

} // namespace au::off
