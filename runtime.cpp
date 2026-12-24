#include "runtime.hpp"
#include <winhttp.h>
#include <algorithm>
#include <cstdlib>
#include <cwchar>
#include <fstream>
#include <sstream>

namespace au {

namespace {

std::wstring trimW(const std::wstring& s) {
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == L' ' || s[a] == L'\t' || s[a] == L'\r' || s[a] == L'\n')) ++a;
    while (b > a && (s[b - 1] == L' ' || s[b - 1] == L'\t' || s[b - 1] == L'\r' || s[b - 1] == L'\n')) --b;
    return s.substr(a, b - a);
}

std::wstring lowerW(std::wstring s) {
    for (auto& c : s) if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c - L'A' + L'a');
    return s;
}

std::wstring firstToken(const std::wstring& s) {
    const std::wstring t = trimW(s);
    size_t e = 0;
    while (e < t.size() && t[e] != L'\r' && t[e] != L'\n' && t[e] != L' ' && t[e] != L'\t') ++e;
    return t.substr(0, e);
}

} // namespace

// One record per line: <when>\t<seconds>\t<players>\t<role>\t<taskPct>
std::vector<MatchRecord> loadHistory(const std::wstring& path) {
    std::vector<MatchRecord> out;
    std::wifstream in(path.c_str());
    if (!in) return out;
    std::wstring line;
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        std::wstringstream ss(line);
        std::wstring f[5];
        for (int i = 0; i < 5; ++i) {
            if (!std::getline(ss, f[i], L'\t')) f[i].clear();
        }
        if (f[0].empty()) continue;
        MatchRecord r;
        r.when = trimW(f[0]);
        r.seconds = _wtoi(f[1].c_str());
        r.players = _wtoi(f[2].c_str());
        r.role = static_cast<uint16_t>(_wtoi(f[3].c_str()));
        r.taskPct = _wtoi(f[4].c_str());
        out.push_back(std::move(r));
        if (out.size() >= 60) break;
    }
    return out;
}

void saveHistory(const std::wstring& path, const std::vector<MatchRecord>& records) {
    std::wofstream out(path.c_str(), std::ios::trunc);
    if (!out) return;
    int n = 0;
    for (auto it = records.rbegin(); it != records.rend() && n < 60; ++it, ++n) {
        out << it->when << L'\t' << it->seconds << L'\t' << it->players << L'\t'
            << static_cast<int>(it->role) << L'\t' << it->taskPct << L'\n';
    }
}

UpdateResult checkForUpdate(const std::wstring& url, const std::wstring& currentVersion) {
    UpdateResult res;
    if (url.empty()) {
        res.status = L"no manifest URL configured";
        return res;
    }
    const size_t scheme = url.find(L"://");
    if (scheme == std::wstring::npos) {
        res.status = L"bad manifest URL";
        return res;
    }
    const bool https = lowerW(url.substr(0, scheme)) == L"https";
    const size_t hostStart = scheme + 3;
    const size_t slash = url.find(L'/', hostStart);
    const std::wstring host = url.substr(hostStart, slash == std::wstring::npos ? std::wstring::npos : slash - hostStart);
    const std::wstring path = slash == std::wstring::npos ? L"/" : url.substr(slash);
    if (host.empty()) {
        res.status = L"bad manifest URL";
        return res;
    }

    HINTERNET ses = WinHttpOpen(L"stale-update-checker/1.1", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!ses) {
        res.status = L"winhttp open failed";
        return res;
    }
    WinHttpSetTimeouts(ses, 1500, 1500, 2000, 2000);

    HINTERNET con = WinHttpConnect(ses, host.c_str(), https ? INTERNET_DEFAULT_HTTPS_PORT : INTERNET_DEFAULT_HTTP_PORT, 0);
    HINTERNET req = con ? WinHttpOpenRequest(con, L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER,
                                             WINHTTP_DEFAULT_ACCEPT_TYPES, https ? WINHTTP_FLAG_SECURE : 0)
                        : nullptr;
    bool sent = req && WinHttpSendRequest(req, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
                WinHttpReceiveResponse(req, nullptr);
    DWORD statusCode = 0;
    DWORD statusLen = sizeof(statusCode);
    if (sent && WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                    WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &statusLen, WINHTTP_NO_HEADER_INDEX) &&
        statusCode == 200) {
        std::string body;
        char buf[512];
        for (;;) {
            DWORD got = 0;
            if (!WinHttpReadData(req, buf, sizeof(buf), &got) || got == 0) break;
            body.append(buf, got);
            if (body.size() >= 512) break;
        }
        std::wstring text;
        for (char c : body) {
            if (c == '\r' || c == '\n') break;
            text.push_back(static_cast<wchar_t>(static_cast<unsigned char>(c)));
        }
        const std::wstring remote = firstToken(text);
        if (!remote.empty()) {
            res.ok = true;
            const std::wstring a = lowerW(trimW(remote));
            const std::wstring b = lowerW(trimW(currentVersion));
            if (a == b) {
                res.available = false;
                res.status = std::wstring(L"up to date (") + currentVersion + L")";
            } else {
                res.available = true;
                res.status = std::wstring(L"update available: ") + remote;
            }
        } else {
            res.status = L"empty manifest";
        }
    } else {
        res.status = L"offline - check failed";
    }

    if (req) WinHttpCloseHandle(req);
    if (con) WinHttpCloseHandle(con);
    WinHttpCloseHandle(ses);
    return res;
}

} // namespace au
