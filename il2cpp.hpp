#pragma once
#include "memory.hpp"
#include <string>

namespace au {

// Locates Il2CppClass pointers at runtime, no build-pinned class addresses:
//   1. find the mapped global-metadata.dat image (magic + v31 header)
//   2. locate the class name inside the metadata string table
//   3. find the 8-byte pointer to that name inside GameAssembly.dll's data
//      (Il2CppClass.name lives at +0x10, so class = hit - 0x10)
//   4. validate the class layout (self pointer, empty namespace)
class Resolver {
public:
    bool init(const Memory& mem, std::wstring& err);

    uint64_t metadataBase() const { return metaBase_; }
    uint64_t playerControlClass() const { return pcClass_; }
    uint64_t gameDataClass() const { return gdClass_; }
    uint64_t followerCameraClass() const { return camClass_; }
    uint64_t amongUsClientClass() const { return aucClass_; }
    uint64_t meetingHudClass() const { return mhClass_; }
    uint64_t roleManagerClass() const { return rmClass_; }
    uint64_t pcStatics() const { return pcStatics_; }
    uint64_t gdStatics() const { return gdStatics_; }

private:
    bool resolveClass(const Memory& mem, const char* name, uint64_t& outCls, uint64_t& outStatics, std::wstring& err) const;

    uint64_t metaBase_ = 0;
    uint64_t stringsBase_ = 0;
    uint32_t stringsSize_ = 0;
    uint64_t pcClass_ = 0, gdClass_ = 0, camClass_ = 0, aucClass_ = 0, mhClass_ = 0, rmClass_ = 0;
    uint64_t pcStatics_ = 0, gdStatics_ = 0;
};

} // namespace au
