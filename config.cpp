#include "config.hpp"
#include <windows.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <fstream>
#include <sstream>
#include <vector>

namespace au {

namespace {

std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) ++a;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) --b;
    return s.substr(a, b - a);
}

std::wstring trimW(const std::wstring& s) {
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == L' ' || s[a] == L'\t' || s[a] == L'\r' || s[a] == L'\n')) ++a;
    while (b > a && (s[b - 1] == L' ' || s[b - 1] == L'\t' || s[b - 1] == L'\r' || s[b - 1] == L'\n')) --b;
    return s.substr(a, b - a);
}

bool parseBool(const std::string& v, bool& out) {
    if (v == "true" || v == "1") { out = true; return true; }
    if (v == "false" || v == "0") { out = false; return true; }
    return false;
}

bool parseNum(const std::string& v, double& out) {
    char* end = nullptr;
    out = std::strtod(v.c_str(), &end);
    return end && end != v.c_str();
}

void setBool(const std::string& key, const std::string& val, const char* name, bool& field) {
    if (key == name) parseBool(val, field);
}

} // namespace

void Config::load(const std::wstring& path) {
    std::ifstream in(path.c_str(), std::ios::binary);
    if (!in) return;
    std::stringstream ss;
    ss << in.rdbuf();
    const std::string text = ss.str();

    // Flat JSON object: "key": value. Enough for this schema, no deps.
    size_t pos = 0;
    while (true) {
        const size_t q1 = text.find('"', pos);
        if (q1 == std::string::npos) break;
        const size_t q2 = text.find('"', q1 + 1);
        if (q2 == std::string::npos) break;
        const std::string key = text.substr(q1 + 1, q2 - q1 - 1);
        const size_t colon = text.find(':', q2 + 1);
        if (colon == std::string::npos) break;
        size_t eol = text.find_first_of(",}\r\n", colon + 1);
        if (eol == std::string::npos) eol = text.size();
        const std::string val = trim(text.substr(colon + 1, eol - colon - 1));
        pos = eol;

        double d = 0;
        setBool(key, val, "master", master);
        setBool(key, val, "boxes", boxes);
        setBool(key, val, "names", names);
        setBool(key, val, "roles", roles);
        setBool(key, val, "distance", distance);
        setBool(key, val, "tracers", tracers);
        setBool(key, val, "dead", dead);
        setBool(key, val, "fill", fill);
        setBool(key, val, "show_local", showLocal);
        setBool(key, val, "arrows", arrows);
        setBool(key, val, "hud", hud);
        setBool(key, val, "plates", plates);
        setBool(key, val, "glow", glow);
        setBool(key, val, "player_list", playerList);
        setBool(key, val, "noclip", noclip);
        setBool(key, val, "wall_visibility", wallVisibility);
        setBool(key, val, "player_colors", playerColors);
        setBool(key, val, "player_status", playerStatus);
        setBool(key, val, "local_highlight", localHighlight);
        setBool(key, val, "friend_markers", friendMarkers);
        setBool(key, val, "host_indicator", hostIndicator);
        setBool(key, val, "player_count", playerCount);
        setBool(key, val, "lobby_info", lobbyInfo);
        setBool(key, val, "custom_labels", customLabels);
        setBool(key, val, "dashboard", dashboard);
        setBool(key, val, "notifications", notifications);
        setBool(key, val, "notify_joins", notifyJoins);
        setBool(key, val, "notify_deaths", notifyDeaths);
        setBool(key, val, "notify_meetings", notifyMeetings);
        setBool(key, val, "notify_roles", notifyRoles);
        setBool(key, val, "notify_tasks", notifyTasks);
        setBool(key, val, "perf_monitor", perfMonitor);
        setBool(key, val, "show_version", showVersion);
        setBool(key, val, "quick_panel", quickPanel);
        setBool(key, val, "loading_screen", loadingScreen);
        setBool(key, val, "startup_anim", startupAnim);
        setBool(key, val, "menu_anim", menuAnim);
        setBool(key, val, "debug_info", debugInfo);
        setBool(key, val, "perf_mode", perfMode);
        setBool(key, val, "quick_toggle", quickToggle);
        setBool(key, val, "auto_tasks", autoTasks);
        setBool(key, val, "box_3d", box3d);
        setBool(key, val, "corner_boxes", cornerBoxes);
        setBool(key, val, "skeleton", skeleton);
        setBool(key, val, "outlines", outlines);
        setBool(key, val, "health_status", healthStatus);
        setBool(key, val, "tracer_custom_color", tracerCustomColor);
        setBool(key, val, "screen_effects", screenEffects);
        setBool(key, val, "fps_counter", fpsCounter);
        setBool(key, val, "ping_counter", pingCounter);

        if (key == "max_distance" && parseNum(val, d)) maxDistance = static_cast<float>(d);
        else if (key == "ortho_size" && parseNum(val, d)) orthoSize = static_cast<float>(d);
        else if (key == "player_sort" && parseNum(val, d)) playerSort = static_cast<int>(d);
        else if (key == "notify_duration" && parseNum(val, d)) notifyDuration = static_cast<float>(d);
        else if (key == "fps_limit" && parseNum(val, d)) fpsLimit = static_cast<int>(d);
        else if (key == "menu_x" && parseNum(val, d)) menuX = static_cast<int>(d);
        else if (key == "menu_y" && parseNum(val, d)) menuY = static_cast<int>(d);
        else if (key == "menu_opacity" && parseNum(val, d)) menuOpacity = static_cast<int>(d);
        else if (key == "blur_strength" && parseNum(val, d)) blurStrength = static_cast<float>(d);
        else if (key == "ui_scale" && parseNum(val, d)) uiScale = static_cast<float>(d);
        else if (key == "theme_accent" && parseNum(val, d)) themeAccent = static_cast<uint32_t>(d);
        else if (key == "menu_key" && parseNum(val, d)) menuKey = static_cast<int>(d);
        else if (key == "master_key" && parseNum(val, d)) masterKey = static_cast<int>(d);
        else if (key == "panic_key" && parseNum(val, d)) panicKey = static_cast<int>(d);
        else if (key == "quick_key" && parseNum(val, d)) quickKey = static_cast<int>(d);
        else if (key == "quick_toggle_key" && parseNum(val, d)) quickToggleKey = static_cast<int>(d);
        else if (key == "panel_x" && parseNum(val, d)) panelX = static_cast<int>(d);
        else if (key == "panel_y" && parseNum(val, d)) panelY = static_cast<int>(d);
        else if (key == "tracer_style" && parseNum(val, d)) tracerStyle = static_cast<int>(d);
        else if (key == "tracer_thickness" && parseNum(val, d)) tracerThickness = static_cast<float>(d);
        else if (key == "tracer_color" && parseNum(val, d)) tracerColor = static_cast<uint32_t>(d);
        else if (key == "box_thickness" && parseNum(val, d)) boxThickness = static_cast<float>(d);
        else if (key == "box_opacity" && parseNum(val, d)) boxOpacity = static_cast<float>(d);
        else if (key == "name_size" && parseNum(val, d)) nameSize = static_cast<float>(d);
        else if (key == "glow_strength" && parseNum(val, d)) glowStrength = static_cast<float>(d);
        else if (key == "hud_scale" && parseNum(val, d)) hudScale = static_cast<float>(d);
        else if (key == "camera_zoom" && parseNum(val, d)) cameraZoom = static_cast<float>(d);
        else if (key == "walk_speed" && parseNum(val, d)) walkSpeed = static_cast<float>(d);
    }

    if (maxDistance < 5.0f) maxDistance = 5.0f;
    if (maxDistance > 500.0f) maxDistance = 500.0f;
    if (orthoSize < 0.5f) orthoSize = 0.5f;
    if (orthoSize > 20.0f) orthoSize = 20.0f;
    if (menuOpacity < 100 || menuOpacity > 255) menuOpacity = 255;
    if (blurStrength < 0.0f || blurStrength > 10.0f) blurStrength = 4.0f;
    if (uiScale < 0.75f || uiScale > 1.5f) uiScale = 1.0f;
    if (playerSort < 0 || playerSort > 2) playerSort = 0;
    if (notifyDuration < 1.0f || notifyDuration > 10.0f) notifyDuration = 4.0f;
    if (fpsLimit != 0 && (fpsLimit < 30 || fpsLimit > 240)) fpsLimit = 0;
    themeAccent &= 0xFFFFFFu;
    if (menuKey <= 0 || menuKey > 255) menuKey = 0xA1;
    if (masterKey <= 0 || masterKey > 255) masterKey = 0x23;
    if (panicKey <= 0 || panicKey > 255) panicKey = 0x78;
    if (quickKey <= 0 || quickKey > 255) quickKey = 0x77;
    if (quickToggleKey <= 0 || quickToggleKey > 255) quickToggleKey = 0x76;
    if (tracerStyle < 0 || tracerStyle > 3) tracerStyle = 0;
    if (tracerThickness < 0.5f || tracerThickness > 6.0f) tracerThickness = 1.6f;
    if (boxThickness < 1.0f || boxThickness > 6.0f) boxThickness = 2.0f;
    if (boxOpacity < 10.0f || boxOpacity > 100.0f) boxOpacity = 100.0f;
    if (nameSize < 8.0f || nameSize > 24.0f) nameSize = 13.0f;
    if (glowStrength < 0.0f || glowStrength > 2.0f) glowStrength = 1.0f;
    if (hudScale < 0.6f || hudScale > 1.6f) hudScale = 1.0f;
    if (cameraZoom < 0.5f || cameraZoom > 3.0f) cameraZoom = 1.0f;
    if (walkSpeed < 0.5f || walkSpeed > 3.0f) walkSpeed = 1.0f;
    tracerColor &= 0xFFFFFFu;
}

void Config::save(const std::wstring& path) const {
    std::ofstream out(path.c_str(), std::ios::binary | std::ios::trunc);
    if (!out) return;
    auto B = [](bool v) { return v ? "true" : "false"; };
    out << "{\n";
    out << "  \"master\": " << B(master) << ",\n";
    out << "  \"boxes\": " << B(boxes) << ",\n";
    out << "  \"names\": " << B(names) << ",\n";
    out << "  \"roles\": " << B(roles) << ",\n";
    out << "  \"distance\": " << B(distance) << ",\n";
    out << "  \"tracers\": " << B(tracers) << ",\n";
    out << "  \"dead\": " << B(dead) << ",\n";
    out << "  \"fill\": " << B(fill) << ",\n";
    out << "  \"show_local\": " << B(showLocal) << ",\n";
    out << "  \"arrows\": " << B(arrows) << ",\n";
    out << "  \"hud\": " << B(hud) << ",\n";
    out << "  \"plates\": " << B(plates) << ",\n";
    out << "  \"glow\": " << B(glow) << ",\n";
    out << "  \"player_list\": " << B(playerList) << ",\n";
    out << "  \"noclip\": " << B(noclip) << ",\n";
    out << "  \"wall_visibility\": " << B(wallVisibility) << ",\n";
    out << "  \"max_distance\": " << maxDistance << ",\n";
    out << "  \"ortho_size\": " << orthoSize << ",\n";
    out << "  \"player_colors\": " << B(playerColors) << ",\n";
    out << "  \"player_status\": " << B(playerStatus) << ",\n";
    out << "  \"local_highlight\": " << B(localHighlight) << ",\n";
    out << "  \"friend_markers\": " << B(friendMarkers) << ",\n";
    out << "  \"host_indicator\": " << B(hostIndicator) << ",\n";
    out << "  \"player_count\": " << B(playerCount) << ",\n";
    out << "  \"lobby_info\": " << B(lobbyInfo) << ",\n";
    out << "  \"custom_labels\": " << B(customLabels) << ",\n";
    out << "  \"player_sort\": " << playerSort << ",\n";
    out << "  \"dashboard\": " << B(dashboard) << ",\n";
    out << "  \"notifications\": " << B(notifications) << ",\n";
    out << "  \"notify_joins\": " << B(notifyJoins) << ",\n";
    out << "  \"notify_deaths\": " << B(notifyDeaths) << ",\n";
    out << "  \"notify_meetings\": " << B(notifyMeetings) << ",\n";
    out << "  \"notify_roles\": " << B(notifyRoles) << ",\n";
    out << "  \"notify_tasks\": " << B(notifyTasks) << ",\n";
    out << "  \"notify_duration\": " << notifyDuration << ",\n";
    out << "  \"perf_monitor\": " << B(perfMonitor) << ",\n";
    out << "  \"show_version\": " << B(showVersion) << ",\n";
    out << "  \"quick_panel\": " << B(quickPanel) << ",\n";
    out << "  \"loading_screen\": " << B(loadingScreen) << ",\n";
    out << "  \"startup_anim\": " << B(startupAnim) << ",\n";
    out << "  \"menu_anim\": " << B(menuAnim) << ",\n";
    out << "  \"debug_info\": " << B(debugInfo) << ",\n";
    out << "  \"perf_mode\": " << B(perfMode) << ",\n";
    out << "  \"fps_limit\": " << fpsLimit << ",\n";
    out << "  \"menu_x\": " << menuX << ",\n";
    out << "  \"menu_y\": " << menuY << ",\n";
    out << "  \"menu_opacity\": " << menuOpacity << ",\n";
    out << "  \"blur_strength\": " << blurStrength << ",\n";
    out << "  \"ui_scale\": " << uiScale << ",\n";
    out << "  \"theme_accent\": " << themeAccent << ",\n";
    out << "  \"menu_key\": " << menuKey << ",\n";
    out << "  \"master_key\": " << masterKey << ",\n";
    out << "  \"panic_key\": " << panicKey << ",\n";
    out << "  \"quick_key\": " << quickKey << ",\n";
    out << "  \"quick_toggle_key\": " << quickToggleKey << ",\n";
    out << "  \"quick_toggle\": " << B(quickToggle) << ",\n";
    out << "  \"panel_x\": " << panelX << ",\n";
    out << "  \"panel_y\": " << panelY << ",\n";
    out << "  \"auto_tasks\": " << B(autoTasks) << ",\n";
    out << "  \"walk_speed\": " << walkSpeed << ",\n";
    out << "  \"box_3d\": " << B(box3d) << ",\n";
    out << "  \"corner_boxes\": " << B(cornerBoxes) << ",\n";
    out << "  \"skeleton\": " << B(skeleton) << ",\n";
    out << "  \"outlines\": " << B(outlines) << ",\n";
    out << "  \"health_status\": " << B(healthStatus) << ",\n";
    out << "  \"tracer_style\": " << tracerStyle << ",\n";
    out << "  \"tracer_thickness\": " << tracerThickness << ",\n";
    out << "  \"tracer_custom_color\": " << B(tracerCustomColor) << ",\n";
    out << "  \"tracer_color\": " << tracerColor << ",\n";
    out << "  \"box_thickness\": " << boxThickness << ",\n";
    out << "  \"box_opacity\": " << boxOpacity << ",\n";
    out << "  \"name_size\": " << nameSize << ",\n";
    out << "  \"glow_strength\": " << glowStrength << ",\n";
    out << "  \"hud_scale\": " << hudScale << ",\n";
    out << "  \"camera_zoom\": " << cameraZoom << ",\n";
    out << "  \"screen_effects\": " << B(screenEffects) << ",\n";
    out << "  \"fps_counter\": " << B(fpsCounter) << ",\n";
    out << "  \"ping_counter\": " << B(pingCounter) << "\n";
    out << "}\n";
}

std::wstring configDir(const std::wstring& cfgPath) {
    const size_t slash = cfgPath.find_last_of(L"\\/");
    return slash == std::wstring::npos ? L".\\" : cfgPath.substr(0, slash + 1);
}

std::wstring profilePath(const std::wstring& cfgPath, const std::wstring& name) {
    return configDir(cfgPath) + L"au-profile-" + name + L".cfg";
}

bool validProfileName(const std::wstring& name) {
    if (name.empty() || name.size() > 24) return false;
    for (wchar_t c : name) {
        const bool ok = (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') ||
                        (c >= L'0' && c <= L'9') || c == L' ' || c == L'-' || c == L'_';
        if (!ok) return false;
    }
    return true;
}

std::vector<std::wstring> listProfiles(const std::wstring& cfgPath) {
    std::vector<std::wstring> out;
    const std::wstring pattern = configDir(cfgPath) + L"au-profile-*.cfg";
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW(pattern.c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return out;
    do {
        std::wstring fn = fd.cFileName;
        const std::wstring pre = L"au-profile-";
        const std::wstring suf = L".cfg";
        if (fn.size() > pre.size() + suf.size() && fn.compare(0, pre.size(), pre) == 0 &&
            fn.compare(fn.size() - suf.size(), suf.size(), suf) == 0) {
            out.push_back(fn.substr(pre.size(), fn.size() - pre.size() - suf.size()));
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    std::sort(out.begin(), out.end());
    return out;
}

void loadFriends(const std::wstring& path, std::vector<std::wstring>& out) {
    out.clear();
    std::wifstream in(path.c_str());
    if (!in) return;
    std::wstring line;
    while (std::getline(in, line)) {
        line = trimW(line);
        if (line.empty() || line[0] == L'#') continue;
        out.push_back(line);
        if (out.size() >= 64) break;
    }
}

void loadLabels(const std::wstring& path, std::vector<CustomLabel>& out) {
    out.clear();
    std::wifstream in(path.c_str());
    if (!in) return;
    std::wstring line;
    while (std::getline(in, line)) {
        line = trimW(line);
        if (line.empty() || line[0] == L'#') continue;
        size_t sep = line.find(L'=');
        if (sep == std::wstring::npos) sep = line.find(L'|');
        if (sep == std::wstring::npos || sep == 0 || sep + 1 >= line.size()) continue;
        CustomLabel cl;
        cl.name = trimW(line.substr(0, sep));
        cl.label = trimW(line.substr(sep + 1));
        if (!cl.name.empty() && !cl.label.empty()) out.push_back(std::move(cl));
        if (out.size() >= 64) break;
    }
}

} // namespace au
