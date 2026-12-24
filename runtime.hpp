#pragma once
#include <windows.h>
#include <cstdint>
#include <string>
#include <vector>

namespace au {

// Live values computed by the main loop and handed to the menu / overlay.
struct RuntimeStats {
    float fps = 0.0f;
    float frameMs = 0.0f;
    float overlayMs = 0.0f;
    uint32_t memMb = 0;
    uint32_t uptimeSec = 0;
    uint32_t matchSec = 0;
    bool isHost = false;
    int hostId = -1;
    int clientId = -1;
    uint8_t gameState = 0;
    int historyCount = 0;
    DWORD pid = 0;
    std::wstring updateStatus = L"not checked";
    bool updateAvailable = false;
};

struct MatchRecord {
    std::wstring when;
    int seconds = 0;
    int players = 0;
    uint16_t role = 0;
    int taskPct = 0;
};

std::vector<MatchRecord> loadHistory(const std::wstring& path);
void saveHistory(const std::wstring& path, const std::vector<MatchRecord>& records);

struct UpdateResult {
    bool ok = false;
    bool available = false;
    std::wstring status = L"not checked";
};

// Synchronous WinHTTP GET of a plain-text manifest (first token vX.Y.Z).
UpdateResult checkForUpdate(const std::wstring& url, const std::wstring& currentVersion);

} // namespace au
