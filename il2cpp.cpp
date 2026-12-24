#include "il2cpp.hpp"
#include "offsets.hpp"
#include <cstring>
#include <vector>

namespace au {

namespace {

// Metadata strings are a packed null-terminated table; require the name to start
// on a string boundary so "PlayerControl" can't match inside a longer name.
bool findTableString(const std::vector<uint8_t>& table, const char* name, uint32_t& outOff) {
    const size_t n = std::strlen(name);
    if (table.size() < n + 1) return false;
    for (size_t i = 0; i + n + 1 <= table.size(); ++i) {
        if (std::memcmp(table.data() + i, name, n) != 0) continue;
        if (table[i + n] != 0) continue;
        if (i != 0 && table[i - 1] != 0) continue;
        outOff = static_cast<uint32_t>(i);
        return true;
    }
    return false;
}

bool validateClass(const Memory& mem, uint64_t cls, uint64_t nameAddr) {
    uint64_t name = 0, namespaze = 0, self = 0;
    if (!mem.read(cls + off::kClass_Name, name) || name != nameAddr) return false;
    if (!mem.read(cls + off::kClass_Namespace, namespaze) || !namespaze) return false;
    uint8_t firstNs = 0xFF;
    if (!mem.read(namespaze, firstNs) || firstNs != 0) return false; // global namespace
    // Il2CppClass.klass points back at the struct itself.
    if (!mem.read(cls + off::kClass_Self, self) || self != cls) return false;
    // static_fields is allocated lazily by il2cpp Class::Init; it stays null until
    // the game first touches the class (main menu -> lobby). Never gate on it here.
    return true;
}

} // namespace

bool Resolver::init(const Memory& mem, std::wstring& err) {
    err.clear();
    metaBase_ = stringsBase_ = 0;
    stringsSize_ = 0;
    pcClass_ = gdClass_ = camClass_ = aucClass_ = mhClass_ = rmClass_ = 0;
    pcStatics_ = gdStatics_ = 0;

    if (!mem.findMetadata(metaBase_)) {
        err = L"global-metadata.dat image not found in process memory";
        return false;
    }

    uint32_t stringsOff = 0, stringsSize = 0;
    if (!mem.read(metaBase_ + off::kMetaHdr_StringsOff, stringsOff) ||
        !mem.read(metaBase_ + off::kMetaHdr_StringsSize, stringsSize)) {
        err = L"metadata header unreadable";
        return false;
    }
    if (stringsSize < 0x10000 || stringsSize > 0x800000) {
        err = L"metadata string table size out of range";
        return false;
    }
    stringsBase_ = metaBase_ + stringsOff;
    stringsSize_ = stringsSize;

    std::wstring ignored;
    if (!resolveClass(mem, "PlayerControl", pcClass_, pcStatics_, err)) {
        err = L"PlayerControl class: " + err;
        return false;
    }
    if (!resolveClass(mem, "GameData", gdClass_, gdStatics_, ignored)) {
        gdClass_ = gdStatics_ = 0;
    }
    // Camera and session-state classes are optional: without them the ESP still
    // runs on NetTransform positions and never hides during meetings.
    uint64_t tmp = 0;
    if (!resolveClass(mem, "FollowerCamera", camClass_, tmp, ignored)) camClass_ = 0;
    if (!resolveClass(mem, "AmongUsClient", aucClass_, tmp, ignored)) aucClass_ = 0;
    if (!resolveClass(mem, "MeetingHud", mhClass_, tmp, ignored)) mhClass_ = 0;
    if (!resolveClass(mem, "RoleManager", rmClass_, tmp, ignored)) rmClass_ = 0;
    // Statics blocks may still be null until il2cpp runs Class::Init; poll reads
    // them fresh from the class each frame.
    return true;
}

bool Resolver::resolveClass(const Memory& mem, const char* name, uint64_t& outCls, uint64_t& outStatics, std::wstring& err) const {
    outCls = outStatics = 0;
    if (!stringsBase_ || !stringsSize_) { err = L"resolver not initialised"; return false; }

    std::vector<uint8_t> table(stringsSize_);
    if (!mem.read(stringsBase_, table.data(), table.size())) { err = L"string table unreadable"; return false; }

    const std::string className(name);
    std::wstring wname(className.begin(), className.end());

    uint32_t nameOff = 0;
    if (!findTableString(table, name, nameOff)) { err = L"name missing from metadata"; return false; }
    const uint64_t nameAddr = stringsBase_ + nameOff;

    // Il2CppClass.name points at the metadata string; find every pointer to it
    // and keep the one with a valid Il2CppClass layout.
    const std::vector<uint64_t> hits = mem.findPointers(nameAddr, 64);
    for (uint64_t hit : hits) {
        if (hit < off::kClass_Name) continue;
        const uint64_t cls = hit - off::kClass_Name;
        if (!validateClass(mem, cls, nameAddr)) continue;
        outCls = cls;
        mem.read(cls + off::kClass_StaticFields, outStatics);
        return true;
    }
    err = wname + L" Il2CppClass not resolved";
    return false;
}

} // namespace au
