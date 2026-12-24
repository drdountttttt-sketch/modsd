#include "memory.hpp"
#include "offsets.hpp"
#include <tlhelp32.h>
#include <cstddef>
#include <cstring>
#include <algorithm>

namespace au {

namespace {
constexpr wchar_t kExeName[] = L"Among Us.exe";
constexpr wchar_t kModuleName[] = L"GameAssembly.dll";
constexpr size_t kChunk = 1u << 20;            // 1 MiB scan window
constexpr uint64_t kScanCap = 6ull << 30;      // never chew more than 6 GiB
constexpr uint64_t kRegionMax = 256ull << 20;  // metadata image / large heap blocks

// Remote trampoline. Entered by CreateRemoteThread with rcx = param block:
//   +0x00 fn, +0x08 rcx, +0x10 rdx, +0x18 r8, +0x20 r9,
//   +0x28 il2cpp_domain_get, +0x30 il2cpp_thread_attach, +0x38 il2cpp_thread_detach,
//   +0x40 rax result, +0x48 xmm0 low-64 result (written back by the trampoline).
// Attaches the thread to the IL2CPP domain around the call so managed code can
// allocate (RPC message objects, coroutines) without taking down the GC.
// push rbx; push rsi; sub rsp,0x28; mov rbx,rcx; mov rax,[rbx+0x28]; call rax;
// mov rcx,rax; mov rax,[rbx+0x30]; call rax; mov rsi,rax; mov r10,[rbx];
// mov rdx,[rbx+0x10]; mov r8,[rbx+0x18]; mov r9,[rbx+0x20]; mov rcx,[rbx+0x8];
// call r10; movsd [rbx+0x48],xmm0; mov [rbx+0x40],rax; mov rcx,rsi;
// mov rax,[rbx+0x38]; call rax; xor eax,eax; add rsp,0x28; pop rsi; pop rbx; ret
constexpr uint8_t kTrampoline[] = {
    0x53, 0x56, 0x48, 0x83, 0xEC, 0x28, 0x48, 0x89, 0xCB,
    0x48, 0x8B, 0x43, 0x28, 0xFF, 0xD0,
    0x48, 0x89, 0xC1,
    0x48, 0x8B, 0x43, 0x30, 0xFF, 0xD0,
    0x48, 0x89, 0xC6,
    0x4C, 0x8B, 0x13,
    0x48, 0x8B, 0x53, 0x10,
    0x4C, 0x8B, 0x43, 0x18,
    0x4C, 0x8B, 0x4B, 0x20,
    0x48, 0x8B, 0x4B, 0x08,
    0x41, 0xFF, 0xD2,
    0xF2, 0x0F, 0x11, 0x43, 0x48,
    0x48, 0x89, 0x43, 0x40,
    0x48, 0x89, 0xF1,
    0x48, 0x8B, 0x43, 0x38, 0xFF, 0xD0,
    0x31, 0xC0, 0x48, 0x83, 0xC4, 0x28, 0x5E, 0x5B, 0xC3,
};
constexpr uint64_t kStubPageSize = 0x1000;
constexpr uint64_t kParamOff = 0x100;
constexpr size_t kParamSize = 0x50;
constexpr uint64_t kMainBlockOff = 0x180;
constexpr uint64_t kHookStubOff = 0x200;
constexpr size_t kUpdatePatchLen = 14;   // FF 25 00 00 00 00 + 8-byte target
constexpr DWORD kInvokeTimeoutMs = 2000;

// Request block shared with the main-thread hook stub (offsets are baked into
// the stub bytes: state 0x00, fn 0x08, rcx 0x10, rdx 0x18, r8 0x20, r9 0x28,
// rax ret 0x30, xmm0 float ret 0x38).
struct MainCallBlock {
    uint32_t state; // 0 idle, 1 pending, 2 completed
    uint32_t pad;
    uint64_t fn;
    uint64_t rcx;
    uint64_t rdx;
    uint64_t r8;
    uint64_t r9;
    uint64_t ret;
    float fret;
    uint32_t pad2;
};
static_assert(sizeof(MainCallBlock) == 0x40, "main-thread hook stub offsets");
} // namespace

bool Memory::attach() {
    detach();
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return false;

    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    uint32_t found = 0;
    if (Process32FirstW(snap, &pe)) {
        do {
            if (_wcsicmp(pe.szExeFile, kExeName) == 0) { found = pe.th32ProcessID; break; }
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    if (!found) return false;

    // Active features (impostor / kill all / noclip) need write + remote thread.
    // Fall back to read-only so ESP still works if the full handle is denied.
    const DWORD full = PROCESS_VM_READ | PROCESS_VM_WRITE | PROCESS_VM_OPERATION |
                       PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION;
    proc_ = OpenProcess(full, FALSE, found);
    canWrite_ = proc_ != nullptr;
    if (!proc_) proc_ = OpenProcess(PROCESS_VM_READ | PROCESS_QUERY_INFORMATION, FALSE, found);
    if (!proc_) return false;
    pid_ = found;
    if (!moduleInfo()) { detach(); return false; }
    return true;
}

bool Memory::moduleInfo() {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid_);
    if (snap == INVALID_HANDLE_VALUE) return false;
    MODULEENTRY32W me{};
    me.dwSize = sizeof(me);
    bool ok = false;
    if (Module32FirstW(snap, &me)) {
        do {
            if (_wcsicmp(me.szModule, kModuleName) == 0) {
                modBase_ = reinterpret_cast<uint64_t>(me.modBaseAddr);
                modSize_ = me.modBaseSize;
                ok = true;
                break;
            }
        } while (Module32NextW(snap, &me));
    }
    CloseHandle(snap);
    return ok && modBase_ != 0 && modSize_ >= 0x1000;
}

void Memory::detach() {
    if (proc_ && canWrite_) {
        if (mainHooked_ && modBase_) {
            // Restore AmongUsClient.Update before the page holding the hook stub is freed.
            const uint64_t updateVa = modBase_ + off::fn::kAmongUsClientUpdate;
            DWORD oldProt = 0;
            if (VirtualProtectEx(proc_, reinterpret_cast<LPVOID>(updateVa), kUpdatePatchLen,
                                 PAGE_EXECUTE_READWRITE, &oldProt)) {
                SIZE_T put = 0;
                WriteProcessMemory(proc_, reinterpret_cast<LPVOID>(updateVa), origUpdate_,
                                   kUpdatePatchLen, &put);
                FlushInstructionCache(proc_, reinterpret_cast<LPCVOID>(updateVa), kUpdatePatchLen);
                DWORD ignored = 0;
                VirtualProtectEx(proc_, reinterpret_cast<LPVOID>(updateVa), kUpdatePatchLen,
                                 oldProt, &ignored);
            }
        }
        if (stub_) VirtualFreeEx(proc_, reinterpret_cast<LPVOID>(stub_), 0, MEM_RELEASE);
    }
    mainHooked_ = false;
    stub_ = 0;
    fnDomainGet_ = fnThreadAttach_ = fnThreadDetach_ = 0;
    if (proc_) CloseHandle(proc_);
    proc_ = nullptr;
    pid_ = 0;
    modBase_ = 0;
    modSize_ = 0;
    canWrite_ = false;
}

bool Memory::alive() const {
    if (!proc_) return false;
    DWORD code = 0;
    if (!GetExitCodeProcess(proc_, &code)) return false;
    return code == STILL_ACTIVE;
}

bool Memory::read(uint64_t addr, void* out, size_t n) const {
    if (!proc_ || !addr || !n || n > (1u << 26)) return false;
    SIZE_T got = 0;
    return ReadProcessMemory(proc_, reinterpret_cast<LPCVOID>(addr), out, n, &got) && got == n;
}

bool Memory::write(uint64_t addr, const void* data, size_t n) const {
    if (!proc_ || !canWrite_ || !addr || !data || !n || n > (1u << 26)) return false;
    SIZE_T put = 0;
    return WriteProcessMemory(proc_, reinterpret_cast<LPVOID>(addr), data, n, &put) && put == n;
}

bool Memory::readIl2CppString(uint64_t strObj, std::wstring& out) const {
    out.clear();
    if (!strObj) return false;
    int32_t len = 0;
    if (!read(strObj + off::kString_Len, len)) return false;
    if (len <= 0 || len > 64) return false;
    wchar_t buf[65]{};
    if (!read(strObj + off::kString_Chars, buf, static_cast<size_t>(len) * sizeof(wchar_t))) return false;
    buf[len] = 0;
    out.assign(buf, static_cast<size_t>(len));
    return true;
}

bool Memory::findMetadata(uint64_t& base) const {
    base = 0;
    if (!proc_) return false;

    const uint32_t magic = off::kMetadataMagic;
    const uint32_t ver = off::kMetadataVersion;
    uint64_t scanned = 0;
    uint64_t addr = 0x10000;
    std::vector<uint8_t> buf(kChunk + 8);

    MEMORY_BASIC_INFORMATION mbi{};
    while (addr < 0x7FFFFFFF0000ull && scanned < kScanCap) {
        if (!VirtualQueryEx(proc_, reinterpret_cast<LPCVOID>(addr), &mbi, sizeof(mbi))) break;
        const uint64_t rbase = reinterpret_cast<uint64_t>(mbi.BaseAddress);
        const uint64_t rsize = static_cast<uint64_t>(mbi.RegionSize);
        const uint64_t next = rbase + rsize;

        const DWORD prot = mbi.Protect;
        const bool readable = mbi.State == MEM_COMMIT &&
            (prot & (PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READ | PAGE_EXECUTE_WRITECOPY)) &&
            !(prot & (PAGE_GUARD | PAGE_NOACCESS));
        if (readable && rsize >= 0x100 && rsize <= kRegionMax) {
            for (uint64_t pos = rbase; pos + 8 < rbase + rsize; ) {
                const size_t want = static_cast<size_t>(std::min<uint64_t>(kChunk + 8, rbase + rsize - pos));
                SIZE_T got = 0;
                if (!ReadProcessMemory(proc_, reinterpret_cast<LPCVOID>(pos), buf.data(), want, &got) || got < 8) {
                    pos += std::max<size_t>(got, 0x1000);
                    continue;
                }
                const size_t limit = got - 8;
                for (size_t i = 0; i + 8 <= got; i += 4) {
                    if (i > limit) break;
                    uint32_t m = 0, v = 0;
                    std::memcpy(&m, buf.data() + i, 4);
                    std::memcpy(&v, buf.data() + i + 4, 4);
                    if (m != magic || v != ver) continue;

                    const uint64_t cand = pos + i;
                    uint32_t stringsOff = 0, stringsSize = 0;
                    if (!read(cand + off::kMetaHdr_StringsOff, stringsOff)) continue;
                    if (!read(cand + off::kMetaHdr_StringsSize, stringsSize)) continue;
                    // Sanity gate on the string table before trusting the header.
                    if (stringsOff < 0x80 || stringsOff > 0x2000000) continue;
                    if (stringsSize < 0x10000 || stringsSize > 0x800000) continue;
                    if ((cand & 3) != 0) continue;
                    base = cand;
                    return true;
                }
                pos += (got > 8 ? got - 8 : got);
                scanned += got;
                if (scanned >= kScanCap) break;
            }
        }
        if (next <= addr) break;
        addr = next;
    }
    return false;
}

bool Memory::findModuleQword(uint64_t value, uint64_t& at, uint64_t fromRva) const {
    at = 0;
    if (!proc_ || !modBase_ || !modSize_) return false;
    if (fromRva >= modSize_) return false;
    fromRva &= ~7ull;
    std::vector<uint8_t> buf(kChunk + 8);
    for (uint64_t off = fromRva; off + 8 <= modSize_; ) {
        const size_t want = static_cast<size_t>(std::min<uint64_t>(kChunk + 8, modSize_ - off));
        SIZE_T got = 0;
        if (!ReadProcessMemory(proc_, reinterpret_cast<LPCVOID>(modBase_ + off), buf.data(), want, &got) || got < 8) {
            off += kChunk;
            continue;
        }
        for (size_t i = 0; i + 8 <= got; i += 8) {
            uint64_t q = 0;
            std::memcpy(&q, buf.data() + i, 8);
            if (q == value) {
                at = modBase_ + off + i;
                return true;
            }
        }
        if (got <= 8) break;
        off += got - 8;
        off &= ~7ull;
    }
    return false;
}

std::vector<uint64_t> Memory::findPointers(uint64_t value, size_t maxHits) const {
    std::vector<uint64_t> hits;
    if (!proc_ || !value || maxHits == 0) return hits;

    std::vector<uint8_t> buf(kChunk + 8);
    uint64_t addr = 0x10000;
    uint64_t scanned = 0;
    MEMORY_BASIC_INFORMATION mbi{};

    while (addr < 0x7FFFFFFF0000ull && hits.size() < maxHits && scanned < kScanCap) {
        if (!VirtualQueryEx(proc_, reinterpret_cast<LPCVOID>(addr), &mbi, sizeof(mbi))) break;
        const uint64_t rbase = reinterpret_cast<uint64_t>(mbi.BaseAddress);
        const uint64_t rsize = static_cast<uint64_t>(mbi.RegionSize);
        const uint64_t next = rbase + rsize;
        const DWORD prot = mbi.Protect;
        const bool readable = mbi.State == MEM_COMMIT &&
            (prot & (PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READ | PAGE_EXECUTE_WRITECOPY)) &&
            !(prot & (PAGE_GUARD | PAGE_NOACCESS));
        if (readable && rsize >= 0x40 && rsize <= kRegionMax) {
            for (uint64_t pos = rbase; pos + 8 <= rbase + rsize && hits.size() < maxHits; ) {
                const size_t want = static_cast<size_t>(std::min<uint64_t>(kChunk + 8, rbase + rsize - pos));
                SIZE_T got = 0;
                if (!ReadProcessMemory(proc_, reinterpret_cast<LPCVOID>(pos), buf.data(), want, &got) || got < 8) {
                    pos += std::max<size_t>(got, 0x1000);
                    continue;
                }
                const size_t first = static_cast<size_t>((8 - (pos & 7)) & 7);
                for (size_t i = first; i + 8 <= got; i += 8) {
                    uint64_t q = 0;
                    std::memcpy(&q, buf.data() + i, 8);
                    if (q == value) {
                        hits.push_back(pos + i);
                        if (hits.size() >= maxHits) break;
                    }
                }
                pos += (got > 8 ? got - 8 : got);
                scanned += got;
                if (scanned >= kScanCap) break;
            }
        }
        if (next <= addr) break;
        addr = next;
    }
    return hits;
}

bool Memory::readModule(uint64_t rva, void* out, size_t n) const {
    if (!modBase_ || !modSize_ || rva > modSize_ || n > modSize_ - rva) return false;
    return read(modBase_ + rva, out, n);
}

bool Memory::exportAddress(const char* name, uint64_t& va) const {
    va = 0;
    if (!modBase_ || !modSize_ || !name) return false;

    uint32_t lfanew = 0;
    if (!readModule(0x3C, lfanew)) return false;
    uint32_t sig = 0;
    if (!readModule(lfanew, sig) || sig != 0x00004550u) return false;
    uint16_t optSize = 0;
    if (!readModule(lfanew + 20, optSize) || optSize < 0x70) return false;
    const uint64_t opt = static_cast<uint64_t>(lfanew) + 24;
    uint16_t magic = 0;
    if (!readModule(opt, magic) || magic != 0x20B) return false; // PE32+ only

    uint32_t exportRva = 0, exportSize = 0;
    if (!readModule(opt + 112, exportRva) || !readModule(opt + 116, exportSize)) return false;
    if (!exportRva || exportSize < 0x28) return false;

    uint32_t numNames = 0, funcsRva = 0, namesRva = 0, ordsRva = 0;
    if (!readModule(exportRva + 24, numNames) ||
        !readModule(exportRva + 28, funcsRva) ||
        !readModule(exportRva + 32, namesRva) ||
        !readModule(exportRva + 36, ordsRva)) return false;
    if (numNames == 0 || numNames > 8192) return false;

    char buf[128];
    for (uint32_t i = 0; i < numNames; ++i) {
        uint32_t nameRva = 0;
        if (!readModule(namesRva + static_cast<uint64_t>(i) * 4, nameRva) || !nameRva) continue;
        if (!readModule(nameRva, buf, sizeof(buf))) continue;
        buf[sizeof(buf) - 1] = 0;
        if (std::strcmp(buf, name) != 0) continue;
        uint16_t ord = 0;
        uint32_t funcRva = 0;
        if (!readModule(ordsRva + static_cast<uint64_t>(i) * 2, ord)) return false;
        if (!readModule(funcsRva + static_cast<uint64_t>(ord) * 4, funcRva) || !funcRva) return false;
        va = modBase_ + funcRva;
        return true;
    }
    return false;
}

bool Memory::ensureStub() {
    if (stub_) return true;
    if (!proc_ || !canWrite_) return false;
    if (!exportAddress("il2cpp_domain_get", fnDomainGet_) ||
        !exportAddress("il2cpp_thread_attach", fnThreadAttach_) ||
        !exportAddress("il2cpp_thread_detach", fnThreadDetach_)) return false;

    void* remote = VirtualAllocEx(proc_, nullptr, kStubPageSize, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!remote) return false;
    stub_ = reinterpret_cast<uint64_t>(remote);
    if (!write(stub_, kTrampoline, sizeof(kTrampoline))) {
        VirtualFreeEx(proc_, remote, 0, MEM_RELEASE);
        stub_ = 0;
        return false;
    }
    return true;
}

bool Memory::ensureMainHook() {
    if (mainHooked_) return true;
    if (!ensureStub()) return false;

    const uint64_t updateVa = modBase_ + off::fn::kAmongUsClientUpdate;
    const uint64_t baseUpdateVa = modBase_ + off::fn::kInnerNetClientUpdate;
    uint8_t cur[kUpdatePatchLen]{};
    if (!read(updateVa, cur, sizeof(cur))) return false;
    // Only patch the exact thunk this build ships: xor edx,edx; jmp InnerNetClient.Update + CC padding.
    if (cur[0] != 0x33 || cur[1] != 0xD2 || cur[2] != 0xE9) return false;
    int32_t rel = 0;
    std::memcpy(&rel, cur + 3, sizeof(rel));
    if (updateVa + 7 + static_cast<int64_t>(rel) != baseUpdateVa) return false;
    for (size_t i = 7; i < kUpdatePatchLen; ++i) {
        if (cur[i] != 0xCC) return false;
    }

    const uint64_t block = stub_ + kMainBlockOff;
    const uint64_t hook = stub_ + kHookStubOff;

    // Runs at AmongUsClient.Update entry on Unity's main thread:
    //   push rcx; sub rsp,0x20; mov r11,block; mov eax,[r11]; cmp eax,1; jne after
    //   mov rax,[r11+8]; mov rcx,[r11+0x10]; mov rdx,[r11+0x18];
    //   mov r8,[r11+0x20]; mov r9,[r11+0x28]; call rax
    //   mov r11,block; mov [r11+0x30],rax; movsd [r11+0x38],xmm0; mov dword [r11],2
    // after: add rsp,0x20; pop rcx; xor edx,edx; mov rax,InnerNetClient.Update; jmp rax
    std::vector<uint8_t> code;
    auto emit = [&code](std::initializer_list<uint8_t> b) { code.insert(code.end(), b.begin(), b.end()); };
    auto emit64 = [&code](uint64_t v) {
        for (int i = 0; i < 8; ++i) code.push_back(static_cast<uint8_t>(v >> (8 * i)));
    };
    emit({0x51});                          // push rcx (original 'this')
    emit({0x48, 0x83, 0xEC, 0x20});        // sub rsp, 0x20
    emit({0x49, 0xBB}); emit64(block);     // mov r11, block
    emit({0x41, 0x8B, 0x03});              // mov eax, [r11] (state)
    emit({0x83, 0xF8, 0x01});              // cmp eax, 1
    emit({0x75, 0x00});                    // jne after (displacement patched below)
    const size_t jneOperand = code.size() - 1;
    emit({0x49, 0x8B, 0x43, 0x08});        // mov rax, [r11+0x08]
    emit({0x49, 0x8B, 0x4B, 0x10});        // mov rcx, [r11+0x10]
    emit({0x49, 0x8B, 0x53, 0x18});        // mov rdx, [r11+0x18]
    emit({0x4D, 0x8B, 0x43, 0x20});        // mov r8,  [r11+0x20]
    emit({0x4D, 0x8B, 0x4B, 0x28});        // mov r9,  [r11+0x28]
    emit({0xFF, 0xD0});                    // call rax
    emit({0x49, 0xBB}); emit64(block);     // mov r11, block (call clobbers r11)
    emit({0x49, 0x89, 0x43, 0x30});        // mov [r11+0x30], rax
    emit({0xF2, 0x41, 0x0F, 0x11, 0x43, 0x38}); // movsd [r11+0x38], xmm0
    emit({0x41, 0xC7, 0x03, 0x02, 0x00, 0x00, 0x00}); // mov dword [r11], 2
    const size_t afterPos = code.size();
    if (afterPos - (jneOperand + 1) > 0x7F) return false;
    code[jneOperand] = static_cast<uint8_t>(afterPos - (jneOperand + 1));
    emit({0x48, 0x83, 0xC4, 0x20});        // add rsp, 0x20
    emit({0x59});                          // pop rcx
    emit({0x33, 0xD2});                    // xor edx, edx (replay the original thunk)
    emit({0x48, 0xB8}); emit64(baseUpdateVa); // mov rax, InnerNetClient.Update
    emit({0xFF, 0xE0});                    // jmp rax

    if (kHookStubOff + code.size() > kStubPageSize) return false;
    if (!write(hook, code.data(), code.size())) return false;

    uint8_t patch[kUpdatePatchLen] = {0xFF, 0x25, 0x00, 0x00, 0x00, 0x00};
    std::memcpy(patch + 6, &hook, sizeof(hook));

    DWORD oldProt = 0;
    if (!VirtualProtectEx(proc_, reinterpret_cast<LPVOID>(updateVa), kUpdatePatchLen,
                          PAGE_EXECUTE_READWRITE, &oldProt)) return false;
    const bool patched = write(updateVa, patch, kUpdatePatchLen);
    FlushInstructionCache(proc_, reinterpret_cast<LPCVOID>(updateVa), kUpdatePatchLen);
    DWORD ignored = 0;
    VirtualProtectEx(proc_, reinterpret_cast<LPVOID>(updateVa), kUpdatePatchLen, oldProt, &ignored);
    if (!patched) return false;

    std::memcpy(origUpdate_, cur, sizeof(cur));
    mainHooked_ = true;
    return true;
}

bool Memory::invokeMainCore(uint64_t fn, uint64_t rcx, uint64_t rdx, uint64_t r8, uint64_t r9,
                            uint64_t* ret, float* fret) {
    if (ret) *ret = 0;
    if (fret) *fret = 0.0f;
    if (!fn || !ensureMainHook()) return false;
    const uint64_t addr = stub_ + kMainBlockOff;

    MainCallBlock b{};
    b.fn = fn;
    b.rcx = rcx;
    b.rdx = rdx;
    b.r8 = r8;
    b.r9 = r9;
    if (!write(addr, &b, sizeof(b))) return false;
    const uint32_t pending = 1;
    if (!write(addr, pending)) return false; // arms the hook; args are already in place

    const DWORD start = GetTickCount();
    bool done = false;
    while (GetTickCount() - start < kInvokeTimeoutMs) {
        uint32_t state = 0;
        if (!read(addr, state)) return false;
        if (state == 2) { done = true; break; }
        Sleep(1);
    }
    if (!done) {
        const uint32_t idle = 0;
        write(addr, idle); // cancel: the stub only dispatches on state == 1
        return false;
    }
    if (ret) {
        uint64_t result = 0;
        if (!read(addr + offsetof(MainCallBlock, ret), result)) return false;
        *ret = result;
    }
    if (fret) {
        float result = 0.0f;
        if (!read(addr + offsetof(MainCallBlock, fret), result)) return false;
        *fret = result;
    }
    return true;
}

bool Memory::invokeMain(uint64_t fn, uint64_t rcx, uint64_t rdx, uint64_t r8, uint64_t r9, uint64_t* ret) {
    return invokeMainCore(fn, rcx, rdx, r8, r9, ret, nullptr);
}

bool Memory::invokeMainFloat(uint64_t fn, uint64_t rcx, uint64_t rdx, uint64_t r8, uint64_t r9, float* ret) {
    return invokeMainCore(fn, rcx, rdx, r8, r9, nullptr, ret);
}

bool Memory::invokeCore(uint64_t fn, uint64_t rcx, uint64_t rdx, uint64_t r8, uint64_t r9,
                        uint64_t* ret, float* fret) {
    if (ret) *ret = 0;
    if (fret) *fret = 0.0f;
    if (!fn || !ensureStub()) return false;

    uint64_t block[10]{};
    block[0] = fn;
    block[1] = rcx;
    block[2] = rdx;
    block[3] = r8;
    block[4] = r9;
    block[5] = fnDomainGet_;
    block[6] = fnThreadAttach_;
    block[7] = fnThreadDetach_;
    block[8] = 0;
    block[9] = 0;
    if (!write(stub_ + kParamOff, block, kParamSize)) return false;

    HANDLE th = CreateRemoteThread(proc_, nullptr, 0,
                                   reinterpret_cast<LPTHREAD_START_ROUTINE>(stub_),
                                   reinterpret_cast<LPVOID>(stub_ + kParamOff), 0, nullptr);
    if (!th) return false;
    const DWORD wait = WaitForSingleObject(th, kInvokeTimeoutMs);
    DWORD code = 0;
    if (wait == WAIT_OBJECT_0) GetExitCodeThread(th, &code);
    CloseHandle(th);
    if (wait != WAIT_OBJECT_0) return false;

    if (ret) {
        uint64_t result = 0;
        if (!read(stub_ + kParamOff + 0x40, result)) return false;
        *ret = result;
    }
    if (fret) {
        float result = 0.0f;
        if (!read(stub_ + kParamOff + 0x48, result)) return false;
        *fret = result;
    }
    return true;
}

bool Memory::invoke(uint64_t fn, uint64_t rcx, uint64_t rdx, uint64_t r8, uint64_t r9, uint64_t* ret) {
    return invokeCore(fn, rcx, rdx, r8, r9, ret, nullptr);
}

bool Memory::invokeFloat(uint64_t fn, uint64_t rcx, uint64_t rdx, uint64_t r8, uint64_t r9, float* ret) {
    return invokeCore(fn, rcx, rdx, r8, r9, nullptr, ret);
}

} // namespace au
