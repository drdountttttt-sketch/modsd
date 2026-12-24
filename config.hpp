#pragma once
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace au {

struct CustomLabel {
    std::wstring name;
    std::wstring label;
};

struct Config {
    // --- ESP / visuals --------------------------------------------------------
    bool master = true;
    bool boxes = true;
    bool names = true;
    bool roles = true;
    bool distance = true;
    bool tracers = false;
    bool dead = true;
    bool fill = false;
    bool showLocal = false;
    bool arrows = true;      // off-screen edge arrows
    bool hud = true;         // top-centre match summary
    bool plates = true;      // translucent label plates
    bool glow = true;        // pulsing impostor glow
    bool playerList = true;  // Live Player List panel
    bool noclip = false;     // walk through walls (collider -> trigger)
    bool autoTasks = false;  // auto-complete the local player's tasks
    float walkSpeed = 1.0f;  // 0.5..3.0 multiplier on PlayerPhysics.Speed
    bool wallVisibility = false; // through-wall ESP (private testing)
    float maxDistance = 120.0f;
    float orthoSize = 3.0f;  // gameplay camera orthographicSize on 16:9

    // --- ESP styles / visual feature set -------------------------------------
    bool box3d = false;          // 3D wireframe boxes
    bool cornerBoxes = true;     // corner brackets
    bool skeleton = false;       // skeleton display
    bool outlines = false;       // player outlines (outer stroke + soft halo)
    bool healthStatus = true;    // health / status bar under the box
    int tracerStyle = 0;         // 0 line, 1 beam, 2 arrow, 3 dashed
    float tracerThickness = 1.6f;
    bool tracerCustomColor = false;
    uint32_t tracerColor = 0x5AA0FF;
    float boxThickness = 2.0f;   // 1..6 px
    float boxOpacity = 100.0f;   // 10..100 %
    float nameSize = 13.0f;      // 8..24 px
    float glowStrength = 1.0f;   // 0..2 multiplier on impostor glow
    float hudScale = 1.0f;       // 0.6..1.6 HUD scale
    float cameraZoom = 1.0f;     // 0.5..3.0 ESP geometry zoom around the player centre (never moves positions)
    bool screenEffects = false;  // vignette + scanlines
    bool fpsCounter = false;
    bool pingCounter = false;

    // --- Player list / markers ------------------------------------------------
    bool playerColors = true;
    bool playerStatus = true;
    bool localHighlight = true;
    bool friendMarkers = true;
    bool hostIndicator = true;
    bool playerCount = true;
    bool lobbyInfo = true;
    bool customLabels = false;
    int playerSort = 0;      // 0 distance, 1 name, 2 role

    // --- Match features -------------------------------------------------------
    bool dashboard = true;   // Live Match Dashboard overlay
    bool notifications = true; // Event Notifications
    bool notifyJoins = true;
    bool notifyDeaths = true;
    bool notifyMeetings = true;
    bool notifyRoles = true;
    bool notifyTasks = true;
    float notifyDuration = 4.0f;

    // --- System / performance -------------------------------------------------
    bool perfMonitor = false;
    bool showVersion = true;
    bool quickPanel = false;
    bool loadingScreen = true;
    bool startupAnim = true;
    bool menuAnim = true;
    bool debugInfo = false;
    bool perfMode = false;
    int fpsLimit = 0;        // 0 = unlimited, else 30..240

    // --- Menu / theme ---------------------------------------------------------
    int menuX = -1;
    int menuY = -1;
    int menuOpacity = 255;       // 100..255
    float blurStrength = 4.0f;   // 0..10 frosted-glass strength
    float uiScale = 1.0f;        // 0.75..1.5
    uint32_t themeAccent = 0x5AA0FF; // 0xRRGGBB accent

    // --- Keybinds (Win32 VK codes) -------------------------------------------
    int menuKey = 0xA1;        // Right Shift
    int masterKey = 0x23;      // End
    int panicKey = 0x78;       // F9
    int quickKey = 0x77;       // F8 (Quick Access Panel)
    int quickToggleKey = 0x76; // F7 (Quick Toggle)
    bool quickToggle = true;   // enable Quick Toggle hotkey

    // --- Quick Access Panel position -----------------------------------------
    int panelX = -1;
    int panelY = -1;

    // --- Runtime-loaded lists (not persisted in the main cfg) -----------------
    std::vector<std::wstring> friends;
    std::vector<CustomLabel> labels;

    void load(const std::wstring& path);
    void save(const std::wstring& path) const;
};

// Config profiles live beside the main config as au-profile-<name>.cfg.
std::wstring configDir(const std::wstring& cfgPath);
std::vector<std::wstring> listProfiles(const std::wstring& cfgPath);
std::wstring profilePath(const std::wstring& cfgPath, const std::wstring& name);
bool validProfileName(const std::wstring& name);

// Sidecar lists beside the config: au-friends.txt, au-labels.txt (Name=Label).
void loadFriends(const std::wstring& path, std::vector<std::wstring>& out);
void loadLabels(const std::wstring& path, std::vector<CustomLabel>& out);

} // namespace au
