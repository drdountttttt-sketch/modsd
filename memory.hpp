#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <cstdint>
#include <string>
#include <vector>

namespace au {

// Handle onto a live Among Us process. One attach per process lifetime.
// All reads/writes fail closed: false on unreadable memory, out untouched.
// Opening with write rights can fail on locked-down installs; then the handle
// stays read-only and writable() is false (ESP works, actions stay disabled).
class Memory {
public:
    Memory() = default;
    ~Memory() { detach(); }
    Memory(const Memory&) = delete;
    Memory& operator=(const Memory&) = delete;

    bool attach();
    void detach();
    bool attached() const { return proc_ != nullptr; }
    bool alive() const;
    bool writable() const { return canWrite_; }

    uint32_t pid() const { return pid_; }
    uint64_t moduleBase() const { return modBase_; }
    uint64_t moduleSize() const { return modSize_; }

    bool read(uint64_t addr, void* out, size_t n) const;
    template <class T>
    bool read(uint64_t addr, T& out) const { return read(addr, &out, sizeof(T)); }

    bool write(uint64_t addr, const void* data, size_t n) const;
    template <class T>
    bool write(uint64_t addr, const T& v) const { return write(addr, &v, sizeof(T)); }

    // System.String* -> UTF-8/UTF-16 text. Caps length at 64 chars.
    bool readIl2CppString(uint64_t strObj, std::wstring& out) const;

    // Scan committed readable memory for the global-metadata.dat image (v31 header).
    // On success base = mapping base, header fields read straight from process.
    bool findMetadata(uint64_t& base) const;

    // Find an 8-byte aligned value inside the main module image. Returns false if absent.
    // fromRva lets a caller walk past a rejected hit.
    bool findModuleQword(uint64_t value, uint64_t& at, uint64_t fromRva = 0) const;

    // Collect 8-byte aligned occurrences of a pointer value across all readable
    // committed memory (Il2CppClass structs live in runtime allocations, not only
    // in the module image). Stops at maxHits.
    std::vector<uint64_t> findPointers(uint64_t value, size_t maxHits) const;

    // Read module image bytes into a buffer (for header/table/export inspection).
    bool readModule(uint64_t rva, void* out, size_t n) const;
    template <class T>
    bool readModule(uint64_t rva, T& out) const { return readModule(rva, &out, sizeof(T)); }

    // Resolve an export of GameAssembly.dll by name -> absolute VA in the game.
    bool exportAddress(const char* name, uint64_t& va) const;

    // Call a managed/native function inside the game from a remote thread.
    // The thread attaches to the IL2CPP domain (il2cpp_thread_attach) before
    // calling and detaches after, so managed allocations/coroutines are legal.
    // fn is an absolute VA. Blocks until the call returns (timeout 2 s).
    bool invoke(uint64_t fn, uint64_t rcx, uint64_t rdx = 0, uint64_t r8 = 0,
                uint64_t r9 = 0, uint64_t* ret = nullptr);
    // Same call, captures the xmm0 float return (RAX is still written to ret).
    bool invokeFloat(uint64_t fn, uint64_t rcx, uint64_t rdx = 0, uint64_t r8 = 0,
                     uint64_t r9 = 0, float* ret = nullptr);

    // invoke() for a module-relative RVA.
    bool invokeRva(uint32_t rva, uint64_t rcx, uint64_t rdx = 0, uint64_t r8 = 0,
                   uint64_t r9 = 0, uint64_t* ret = nullptr) {
        return invoke(modBase_ + rva, rcx, rdx, r8, r9, ret);
    }
    bool invokeRvaFloat(uint32_t rva, uint64_t rcx, uint64_t rdx = 0, uint64_t r8 = 0,
                        uint64_t r9 = 0, float* ret = nullptr) {
        return invokeFloat(modBase_ + rva, rcx, rdx, r8, r9, ret);
    }

    // Call a managed/native function on Unity's main thread. Methods that
    // start coroutines or create/touch Unity objects (RpcSetRole, RpcMurderPlayer,
    // RoleManager.SetRole, ...) must run there; calling them from a
    // CreateRemoteThread worker crashes the game. Installs a hook on
    // AmongUsClient.Update on first use; removed again in detach().
    // Blocks until the main thread has run the call (timeout 2 s).
    bool invokeMain(uint64_t fn, uint64_t rcx, uint64_t rdx = 0, uint64_t r8 = 0,
                    uint64_t r9 = 0, uint64_t* ret = nullptr);
    bool invokeMainFloat(uint64_t fn, uint64_t rcx, uint64_t rdx = 0, uint64_t r8 = 0,
                         uint64_t r9 = 0, float* ret = nullptr);
    bool invokeMainRva(uint32_t rva, uint64_t rcx, uint64_t rdx = 0, uint64_t r8 = 0,
                       uint64_t r9 = 0, uint64_t* ret = nullptr) {
        return invokeMain(modBase_ + rva, rcx, rdx, r8, r9, ret);
    }
    bool invokeMainRvaFloat(uint32_t rva, uint64_t rcx, uint64_t rdx = 0, uint64_t r8 = 0,
                            uint64_t r9 = 0, float* ret = nullptr) {
        return invokeMainFloat(modBase_ + rva, rcx, rdx, r8, r9, ret);
    }

private:
    bool moduleInfo();
    bool ensureStub();
    bool ensureMainHook();
    bool invokeCore(uint64_t fn, uint64_t rcx, uint64_t rdx, uint64_t r8, uint64_t r9,
                    uint64_t* ret, float* fret);
    bool invokeMainCore(uint64_t fn, uint64_t rcx, uint64_t rdx, uint64_t r8, uint64_t r9,
                        uint64_t* ret, float* fret);

    HANDLE   proc_ = nullptr;
    uint32_t pid_ = 0;
    uint64_t modBase_ = 0;
    uint64_t modSize_ = 0;
    bool     canWrite_ = false;

    uint64_t stub_ = 0;          // remote RWX page: trampoline +0, params +0x100, main block +0x180, hook +0x200
    uint64_t fnDomainGet_ = 0;
    uint64_t fnThreadAttach_ = 0;
    uint64_t fnThreadDetach_ = 0;

    bool     mainHooked_ = false;
    uint8_t  origUpdate_[14]{};  // original bytes at AmongUsClient.Update, restored in detach()
};

} // namespace au
