// Sea Trial. SDL3, bgfx and Dear ImGui. Public domain (Unlicense).
//
// Run with `--frames N` to auto-exit after N frames (scripted verification);
// otherwise runs until the window is closed or Escape is pressed.
#define SDL_MAIN_HANDLED
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h> // SDL_SetMainReady (main is ours; not hijacked)

#include <bgfx/bgfx.h>

#include <imgui.h>
#include "imgui/imgui_bgfx.h"
#include "ship_view.h"
#include "ship_mesh.h"
#include "shadow_gpu.h"
#include "screenshot.h"

#include "ship_model.hpp"
#include "yard_ui.hpp"
#include "shore.hpp"
#include "harbor.hpp"
#include "duel.hpp"
#include "controls.hpp"
#include "stability.hpp"
#include "wake.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {

constexpr uint16_t kShadowView = 0; // sun's depth pass (renders first, lowest id)
constexpr uint16_t kClearView = 1;  // main scene
constexpr uint16_t kImGuiView = 200;

// Sun direction (must match the lighting in the shaders).
constexpr float kSunX = 0.42f, kSunY = 0.68f, kSunZ = -0.55f;

bool configureWindow(SDL_Window* window, bgfx::PlatformData& platform) {
    const SDL_PropertiesID props = SDL_GetWindowProperties(window);
#if defined(_WIN32)
    platform.nwh = SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr);
#elif defined(__APPLE__)
    platform.nwh = SDL_GetPointerProperty(props, SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, nullptr);
#else
    // bgfx creates the Vulkan surface itself. X11 supplies a numeric Window ID.
    platform.ndt = SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WAYLAND_DISPLAY_POINTER, nullptr);
    if (platform.ndt) {
        platform.type = bgfx::NativeWindowHandleType::Wayland;
        platform.nwh = SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WAYLAND_SURFACE_POINTER, nullptr);
    } else {
        platform.ndt = SDL_GetPointerProperty(props, SDL_PROP_WINDOW_X11_DISPLAY_POINTER, nullptr);
        const auto xid = SDL_GetNumberProperty(props, SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0);
        platform.nwh = reinterpret_cast<void*>(static_cast<uintptr_t>(xid));
    }
    if (!platform.ndt) return false;
#endif
    return platform.nwh != nullptr;
}

// A masthead wind vane HUD (top-right): bow-up compass with the no-go zone and
// best-reach arcs, a TRUE and an APPARENT wind arrow (both pointing the way the
// wind blows over the boat), and two telltales that stream aft when the sail is
// drawing and flutter when it luffs. Bearings are signed radians of where the
// wind comes FROM relative to the bow (0 = dead ahead, + = starboard).
void drawWindVane(int width, float trueSrcRel, float appSrcRel, float awaDeg,
                  float drive, float appSpeed, float trueSpeed,
                  const char* pointName, bool luffing, float timeSec,
                  float homeBearing, float enemyBearing, bool showEnemy) {
    const float PI = 3.14159265f;
    const float dial = 150.0f;
    ImGui::SetNextWindowPos(ImVec2(float(width) - 20.0f, 20.0f), ImGuiCond_Always, ImVec2(1, 0));
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove
        | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_AlwaysAutoResize
        | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav;
    ImGui::Begin("WindVane", nullptr, flags);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(dial, dial)); // reserve the dial's space in the layout
    const ImVec2 c = ImVec2(p0.x + dial * 0.5f, p0.y + dial * 0.5f);
    const float R = dial * 0.42f;
    auto pt = [&](float bearing, float rr) {
        return ImVec2(c.x + rr * std::sin(bearing), c.y - rr * std::cos(bearing));
    };
    const float noGo = 43.0f * PI / 180.0f;

    // No-go wedge at the bow (red), then the best-reach arcs (green).
    { ImVec2 v[20]; int n = 0; v[n++] = c;
      for (int i = 0; i <= 16; ++i) v[n++] = pt(-noGo + 2.0f * noGo * i / 16.0f, R);
      dl->AddConvexPolyFilled(v, n, IM_COL32(210, 70, 55, 70)); }
    for (int side = -1; side <= 1; side += 2) {
        ImVec2 v[16]; int n = 0; v[n++] = c;
        const float a0 = side * 75.0f * PI / 180.0f, a1 = side * 120.0f * PI / 180.0f;
        for (int i = 0; i <= 12; ++i) v[n++] = pt(a0 + (a1 - a0) * i / 12.0f, R);
        dl->AddConvexPolyFilled(v, n, IM_COL32(70, 190, 110, 45));
    }
    for (int i = 0; i < 36; ++i) {
        const float angle = i * PI / 18;
        dl->AddLine(pt(angle, R - (i % 3 == 0 ? 7 : 3)), pt(angle, R), IM_COL32(249, 213, 142, 180));
    }
    dl->AddCircle(c, R, IM_COL32(249, 213, 142, 230), 64, 1.6f);
    dl->AddLine(pt(0, R), pt(PI, R), IM_COL32(255, 255, 255, 40), 1.0f);          // bow-stern
    dl->AddLine(pt(PI * 0.5f, R), pt(-PI * 0.5f, R), IM_COL32(255, 255, 255, 40), 1.0f); // beam
    dl->AddTriangleFilled(pt(0, R + 12), pt(0.14f, R + 1), pt(-0.14f, R + 1), IM_COL32(240, 240, 245, 230));

    // Bearings stay relative to the bow even when looking over a rail.
    const ImVec2 home = pt(homeBearing, R - 10);
    dl->AddCircleFilled(home, 5, IM_COL32(17, 49, 57, 255));
    dl->AddCircle(home, 4, IM_COL32(96, 238, 212, 255), 12, 2);
    if (showEnemy) {
        const auto a = pt(enemyBearing, R + 11), b = pt(enemyBearing + 0.10f, R - 2),
                   d = pt(enemyBearing - 0.10f, R - 2);
        dl->AddTriangleFilled(a, b, d, IM_COL32(255, 108, 82, 255));
        dl->AddTriangle(a, b, d, IM_COL32(255, 214, 165, 255));
    }

    // Wind arrows, pointing inward (wind blows from the source toward the boat).
    auto arrow = [&](float bearing, ImU32 col, float thick) {
        const ImVec2 a = pt(bearing, R - 2.0f), b = pt(bearing, R * 0.30f);
        dl->AddLine(a, b, col, thick);
        dl->AddTriangleFilled(b, pt(bearing + 0.16f, R * 0.30f + 11.0f),
                              pt(bearing - 0.16f, R * 0.30f + 11.0f), col);
    };
    arrow(trueSrcRel, IM_COL32(90, 160, 240, 220), 2.0f); // true wind (blue)
    arrow(appSrcRel, IM_COL32(250, 210, 90, 240), 3.0f);  // apparent wind (amber)

    // Telltales at the sail: stream aft (down) when drawing, flutter when luffing.
    const float lift = luffing ? 1.0f : (1.0f - std::min(1.0f, drive / 0.55f));
    for (int s = 0; s < 2; ++s) {
        const float side = s == 0 ? -1.0f : 1.0f;
        const ImU32 col = s == 0 ? IM_COL32(235, 90, 80, 235) : IM_COL32(90, 210, 120, 235);
        const ImVec2 anchor(c.x + side * 6.0f, c.y - 2.0f);
        const float d = lift * 1.5f + std::sin(timeSec * 15.0f + s * 2.0f) * lift * 0.6f;
        const float len = 15.0f;
        const ImVec2 mid(anchor.x + std::sin(d) * side * len * 0.5f, anchor.y + std::cos(d) * len * 0.5f);
        const ImVec2 end(mid.x + std::sin(d * 1.4f) * side * len * 0.5f, mid.y + std::cos(d) * len * 0.5f);
        dl->AddLine(anchor, mid, col, 2.0f);
        dl->AddLine(mid, end, col, 2.0f);
    }

    ImGui::PushStyleColor(ImGuiCol_Text, luffing ? IM_COL32(240, 120, 110, 255) : IM_COL32(210, 230, 215, 255));
    ImGui::Text(" %s", luffing ? "IN IRONS - bear away" : pointName);
    ImGui::PopStyleColor();
    ImGui::Text(" %.0f deg   %.0f%% drive", awaDeg, drive * 100.0f);
    ImGui::TextColored(ImVec4(0.51f, 0.80f, 1, 1), " True %.0f", trueSpeed);
    ImGui::SameLine();
    ImGui::TextColored(ImVec4(0.98f, 0.82f, 0.46f, 1), "App. %.0f", appSpeed);
    ImGui::End();
}

void drawPort(const sea::Shore& shore, const sea::Ledger& ledger, float yaw, int width, int height) {
    const auto& walker = shore.walker;
    const auto& goal = port::stations()[shore.destination];
    const auto* npc = walker.nearby();
    const ImVec4 brass(0.96f, 0.79f, 0.47f, 1), mint(0.54f,0.93f,0.82f,1);
    const auto flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs |
                       ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings;
    ImGui::SetNextWindowPos({20,20});
    ImGui::Begin("Shore leave",nullptr,flags);
    ImGui::TextColored(brass,"CAYO PERDIDO   /   ASHORE");
    ImGui::Text("%d crowns    %d crates", ledger.crowns, ledger.plunder);
    ImGui::Separator();
    for (const auto& stop : port::stations()) {
        const bool selected = &goal == &stop;
        ImGui::TextColored(selected ? mint : ImGui::GetStyleColorVec4(ImGuiCol_Text),
            "[%d]  %-12s  %3.0f m",int(stop.stop)+1,stop.name,std::hypot(stop.x-walker.x,stop.z-walker.z));
    }
    if (ledger.delivery) ImGui::TextColored(brass,"Provisions for Salt Kraken");
    if (ledger.reward) ImGui::TextColored(brass,"Claim bounty at Salt Kraken");
    if (ledger.bounty) ImGui::TextColored(brass,"Patrol bounty   60 crowns");
    ImGui::End();

    // The arrow follows the next few metres of walkable ground, including
    // stairs and detours, relative to the camera.
    if (width > 720 && npc != &goal) {
        ImGui::SetNextWindowPos({width/2.0f,20},ImGuiCond_Always,{0.5f,0});
        ImGui::Begin("Route",nullptr,flags);
        const auto pos = ImGui::GetCursorScreenPos();
        const float a = walker.bearing(goal.stop) - walker.heading - yaw;
        auto tip = [&](float delta, float r) {
            return ImVec2(pos.x+15+std::sin(a+delta)*r,pos.y+15-std::cos(a+delta)*r);
        };
        auto* draw = ImGui::GetWindowDrawList();
        draw->AddCircle(tip(0,0),14,IM_COL32(127,223,197,180),24,1.5f);
        draw->AddTriangleFilled(tip(0,12),tip(-2.5f,8),tip(2.5f,8),IM_COL32(255,206,116,255));
        ImGui::Dummy({30,30});
        ImGui::SameLine();
        ImGui::SetCursorPosY(ImGui::GetCursorPosY()+6);
        ImGui::Text("%s",goal.name);
        ImGui::End();
    }
    ImGui::SetNextWindowPos({width/2.0f,height-18.0f},ImGuiCond_Always,{0.5f,1});
    ImGui::Begin("Talk",nullptr,flags);
    if (shore.notice>0) ImGui::TextColored(brass,"%s",shore.message.c_str());
    if (npc) {
        const char* action[] = {"Return to the helm", "Sell crates and take provisions",
                                "Enter the shipyard", "Collect rewards and take a bounty"};
        ImGui::TextColored(mint,"[E]  %s   /   %s",npc->name,action[int(npc->stop)]);
    }
    ImGui::TextUnformatted(width >= 750 ? "W/S  Walk     A/D  Turn     Shift  Run     Tab  Route     Right drag  Look" :
                                          "W/S Walk   A/D Turn   Shift Run   Tab Route");
    ImGui::End();
}

} // namespace

int main(int argc, char** argv) {
    int maxFrames = -1;
    // Headless screenshot capture for scripted / gauntlet-loop verification:
    //   --shot <path>        write a clean PNG frame and exit
    //   --scene sail|build|town|deck   which scene to capture (default sail)
    //   --pos <x> <z>        initial ship world position (framing)
    //   --head <rad>         initial ship heading
    //   --shot-frames <n>    frames to render before capture (default 90, lets waves settle)
    std::string shotPath;
    std::string shotScene = "sail";
    float shotPosX = 0.0f, shotPosZ = 0.0f, shotHead = 0.0f;
    bool shotWalk = false, shotHud = false;
    int shotFrames = 90, shotPieces = -1;
    bool usePos = false;
    float shotCam[6] = { 0, 0, 0, 0, 0, 0 }; // --cam ex ey ez  ax ay az (scene space free camera)
    bool useCam = false;
    bool wallDebug = false;                  // --walldebug: colour + number each wall panel
    bool auditOnly = false;                  // --audit: one isolated building, walls coloured + numbered
    int isoId = -1, isoView = 0;             // --isolate N [--iview V]: building N alone, orbit view V
    bool listBuildings = false;              // --list-buildings: print the numbered building registry
    bool noShadow = false;                   // --noshadow: skip every caster (A/B the shadow map)
    bool charOn = false;                     // --char x z heading [y]: a person in the town
    float charDX = 0.0f, charDZ = 0.0f, charDH = 0.0f, charDY = 0.0f;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--frames") == 0 && i + 1 < argc) maxFrames = std::atoi(argv[++i]);
        else if (std::strcmp(argv[i], "--shot") == 0 && i + 1 < argc) shotPath = argv[++i];
        else if (std::strcmp(argv[i], "--scene") == 0 && i + 1 < argc) shotScene = argv[++i];
        else if (std::strcmp(argv[i], "--pos") == 0 && i + 2 < argc) { usePos = true; shotPosX = float(std::atof(argv[++i])); shotPosZ = float(std::atof(argv[++i])); }
        else if (std::strcmp(argv[i], "--head") == 0 && i + 1 < argc) shotHead = float(std::atof(argv[++i]));
        else if (std::strcmp(argv[i], "--hud") == 0) shotHud = true;
        else if (std::strcmp(argv[i], "--pieces") == 0 && i + 1 < argc) shotPieces = std::atoi(argv[++i]);
        else if (std::strcmp(argv[i], "--walk") == 0) shotWalk = true;
        else if (std::strcmp(argv[i], "--cam") == 0 && i + 6 < argc) { for (int k = 0; k < 6; ++k) shotCam[k] = float(std::atof(argv[++i])); useCam = true; }
        else if (std::strcmp(argv[i], "--shot-frames") == 0 && i + 1 < argc) shotFrames = std::atoi(argv[++i]);
        else if (std::strcmp(argv[i], "--walldebug") == 0) wallDebug = true;
        else if (std::strcmp(argv[i], "--audit") == 0) { wallDebug = true; auditOnly = true; }
        else if (std::strcmp(argv[i], "--isolate") == 0 && i + 1 < argc) isoId = std::atoi(argv[++i]);
        else if (std::strcmp(argv[i], "--iview") == 0 && i + 1 < argc) isoView = std::atoi(argv[++i]);
        else if (std::strcmp(argv[i], "--list-buildings") == 0) listBuildings = true;
        else if (std::strcmp(argv[i], "--noshadow") == 0) noShadow = true;
        else if (std::strcmp(argv[i], "--char") == 0 && i + 3 < argc) {
            charOn = true;
            charDX = float(std::atof(argv[++i]));
            charDZ = float(std::atof(argv[++i]));
            charDH = float(std::atof(argv[++i]));
            if (i + 1 < argc && argv[i + 1][0] != '-') charDY = float(std::atof(argv[++i]));
        }
    }
    if (listBuildings) return ship_view::printBuildings() == 0 ? 0 : 3; // no window needed
    const bool shotMode = !shotPath.empty();
    const bool hideUI = shotMode && !shotHud;      // clean frame for the critic — no debug panel
    if (shotMode && maxFrames < 0) maxFrames = shotFrames;

    SDL_SetMainReady();
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }

    int width = 1280, height = 720;
    SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE;
#if defined(SEA_TRIAL_VULKAN)
    flags |= SDL_WINDOW_VULKAN;
#endif
    SDL_Window* window = SDL_CreateWindow("Sea Trial", width, height, flags);
    if (!window) {
        std::fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }

    SDL_SetWindowMinimumSize(window,640,400);
    bgfx::Init init;
    if (!configureWindow(window, init.platformData)) {
        std::fprintf(stderr, "Missing native window handles for SDL video driver %s\n", SDL_GetCurrentVideoDriver());
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }
#if defined(SEA_TRIAL_VULKAN)
    init.type = bgfx::RendererType::Vulkan;
#else
    init.type = bgfx::RendererType::Direct3D11;
#endif
    init.fallback = false; // The bundled shader bytecode targets this renderer only.
    init.resolution.width = (uint32_t)width;
    init.resolution.height = (uint32_t)height;
    init.resolution.reset = shotMode ? BGFX_RESET_NONE : BGFX_RESET_VSYNC; // no vsync wait when capturing
    init.callback = shot::callback(); // handles bgfx::requestScreenShot -> PNG
    bgfx::renderFrame(); // single-threaded
    if (!bgfx::init(init)) {
        std::fprintf(stderr, "bgfx::init failed for %s\n", bgfx::getRendererName(init.type));
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }
    bgfx::setViewClear(kClearView, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH, 0x1e2a3aff, 1.0f, 0);

    imgui_bgfx::init();
    // The color field and lettering use desktop text. Region copy/paste
    // stays within the ship painter and never replaces the text clipboard.
    ImGui::GetPlatformIO().Platform_GetClipboardTextFn=[](ImGuiContext*) -> const char* {
        static std::string text;
        char* value=SDL_GetClipboardText();
        text=value ? value : "";
        SDL_free(value);
        return text.c_str();
    };
    ImGui::GetPlatformIO().Platform_SetClipboardTextFn=[](ImGuiContext*,const char* text) {
        SDL_SetClipboardText(text);
    };

    // Model diagnostics for the ship log.
    const auto results = sea::runSelfTest();
    int passing = 0;
    for (const auto& r : results) if (r.pass) ++passing;
    const int total = (int)results.size();
    sea::ShipConfig cfg;
    cfg.name = "Test Sloop";
    sea::Ship ship = sea::makeShipFromConfig(cfg); // mutable: cargo/damage are live
    const std::vector<sea::Wave> waves = sea::makeWaveField("sea-trial-native");

    ship_view::init();
    shadow::init(2048); // covers the whole town when it's in view, so needs the texels

    std::printf("self-tests: %d / %d passing\n", passing, total);
    std::printf("renderer: %s\n", bgfx::getRendererName(bgfx::getRendererType()));
    std::fflush(stdout);

    const ImVec4 kGreen(0.55f, 0.95f, 0.60f, 1.0f);
    const ImVec4 kRed(1.0f, 0.55f, 0.55f, 1.0f);

    uint64_t last = SDL_GetTicksNS();
    float timeSec = 0.0f;
    sea::Stability stability;
    sea::Sails sails;
    sea::Orbit seaCamera, yardCamera;
    bool panning=false;
    bool dragging = false, paused = false;
    float yardTime = 0;
    float speed = 0.0f, heading = 0.0f, worldX = 0.0f, worldZ = 0.0f;
    float windDir = 1.65f;             // wind blows toward this heading (radians); drifts

    sea::Duel duel;
    using Stage = sea::Duel::Stage;
    sea::Orders orders;

    bool buildMode = false, showPanel = false, ashore = false, onDeck = false;
    shipyard::Workbench yard;
    auto& walker = yard.walker;
    auto& refit = yard.refit;
    auto& walkMode = yard.walk;
    sea::DeckWalker deck;
    sea::Shore shore;
    sea::Ledger ledger;
    sea::Orbit townCamera, deckCamera;
    sea::Handling handling;
    std::array<sea::WakeTrail, 2> wakes;
    auto& [playerWake, patrolWake] = wakes;
    sea::HullProfile activeProfile = sea::bakeHullProfile(ship);
    duel.holdFire = true;

    // A large island with a port + shipyard, moored at a fixed spot to the north.
    const float islandX = 0.0f, islandZ = 120.0f;
    const float kLandCutRadius = 40.0f; // sea carved out inside this (< min coastline ~42, so no dry moat)
    const float kSafeRadius = 95.0f;  // combat-free harbour truce inside this ring

    // The shifting-level sea map: danger rises in bands out from the harbour, with
    // a little overlap at each frontier so a heavier ship can prowl inward.
    sea::ZoneMap zones;
    zones.harborX = islandX; zones.harborZ = islandZ; zones.safeRadius = kSafeRadius;
    const auto yardShip = shipyard::yardHull();
    const auto yardPose = shipyard::onBlocks(yardShip, shipyard::keelBlockTop);

    auto clampf = [](float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); };
    auto isHull = [](const sea::Piece& p) { return p.type == "plank" || p.type == "rib" || p.type == "keel"; };
    auto damagePlank = [&]() {
        int n = 0;
        for (const auto& p : ship.pieces) if (isHull(p) && p.damage < 1.0) ++n;
        if (n == 0) return;
        const int target = int(std::fabs(std::sin(timeSec * 17.13 + n)) * n) % n;
        int k = 0;
        for (auto& p : ship.pieces)
            if (isHull(p) && p.damage < 1.0 && k++ == target) { p.damage = p.damage + 0.25 > 1.0 ? 1.0 : p.damage + 0.25; return; }
    };
    auto repairAll = [&]() { for (auto& p : ship.pieces) p.damage = 0.0; };
    auto resetShip = [&]() {
        ship = sea::makeShipFromConfig(cfg);
        stability = {};
        speed = heading = worldX = worldZ = timeSec = 0;
        wakes = {};
        windDir = 1.65f;
        duel = {};
        orders = {};
        sails = {};
        seaCamera = {};
        paused = false;
        onDeck = false;
        handling = {};
        ledger = {};
        duel.holdFire = true;
    };
    auto enterYard = [&] {
        yard.begin(cfg, ship);
        yardCamera = {};
        panning=false;
        yardCamera.yaw = 2.15f;
        dragging = false;
        buildMode = showPanel = true;
        orders = {};
    };
    auto leaveYard = [&](bool apply) {
        if (apply && (!yard.build.complete() || !refit.launch(cfg, ship, activeProfile))) return;
        if (apply) {
            playerWake.clear();
            onDeck = false;
            handling = {};
            handling.canvas = sails.tier == 0 ? 0.0f : sails.tier == 1 ? 0.55f : 1.0f;
            stability = {};
            if (ashore) shore.destination = int(port::Stop::Dock);
        }
        buildMode = showPanel = dragging = false;
    };
    auto moor = [&] {
        wakes = {};
        ashore = true;
        dragging = showPanel = onDeck = false;
        worldX = islandX + sea::Shore::berthX;
        worldZ = islandZ + sea::Shore::berthZ;
        heading = std::numbers::pi_v<float>;
        sails = {};
        sails.tier = 0;
        handling = {};
        handling.canvas = speed = 0;
        stability = {};
        shore = {};
        shore.time = timeSec;
        if (ledger.reward) shore.destination = int(port::Stop::Tavern);
        townCamera = {};
        orders = {};
    };

    // Shot mode: pose the scene for a clean capture (no player input arrives).
    if (shotMode) {
        worldX = shotPosX; worldZ = shotPosZ; heading = shotHead;
        if (shotScene == "build") {
            enterYard();
            if (shotWalk || shotPieces >= 0) {
                yard.planning = false;
                walkMode = shotWalk;
                yard.build.placed = shotPieces >= 0 ? std::min(shotPieces,yard.build.total()) : yard.build.total();
            }
        } else if (shotScene == "town") {
            moor();
            if (usePos) { shore.walker.x = shotPosX; shore.walker.z = shotPosZ; }
            shore.walker.heading = shotHead;
        } else if (shotScene == "deck") {
            onDeck = true;
            deck.board(ship);
        }
        if (useCam) ship_view::setFreeCamera(true, shotCam[0], shotCam[1], shotCam[2], shotCam[3], shotCam[4], shotCam[5]);
    }
    ship_view::setWallDebug(wallDebug);
    ship_view::setAuditOnly(auditOnly);
    ship_view::setIsolate(isoId, isoView);
    ship_view::setDebugCharacter(charOn, charDX, charDZ, charDH, charDY);
    const int shotAt = shotMode ? (maxFrames > 3 ? maxFrames - 3 : 0) : -1; // request a few frames before exit
    bool shotRequested = false;

    bool running = true;
    bool enteringText=false;
    const bool interactive=!shotMode && maxFrames<0;
    using YardAction=shipyard::Action;
    auto pendingExit=YardAction::Stay;
    int frame = 0;
    while (running) {
        auto camera = [&]() -> sea::Orbit& {
            if (buildMode && yard.painting() && yard.closeView) return yard.brushes.view.orbit;
            return buildMode ? yardCamera : ashore ? townCamera : onDeck ? deckCamera : seaCamera;
        };
        const auto onCloth=[&] { return buildMode && yard.painting() && yard.closeView; };
        const auto panelWidth=[&] { return showPanel && !hideUI ? yard.panelOffset(width,height) : 0.f; };
        auto canOrbit = [&] { return !shotMode && !(buildMode && walkMode); };
        auto fire = [&] {
            orders.fire = true;
            orders.weapon = dragging ? sea::weaponAt(seaCamera.yaw) : sea::Weapon::Auto;
            orders.aimYaw = seaCamera.yaw;
        };
        bool cross = false,saveOnBlur=false;
        SDL_Event e;
        if (ImGui::GetIO().WantTextInput!=enteringText) {
            enteringText=ImGui::GetIO().WantTextInput;
            if (enteringText) SDL_StartTextInput(window);
            else SDL_StopTextInput(window);
        }
        while (SDL_PollEvent(&e)) {
            if (e.type==SDL_EVENT_KEY_DOWN || e.type==SDL_EVENT_KEY_UP) {
                auto& io=ImGui::GetIO();
                const bool down=e.type==SDL_EVENT_KEY_DOWN;
                io.AddKeyEvent(ImGuiMod_Ctrl,(e.key.mod&SDL_KMOD_CTRL)!=0);
                io.AddKeyEvent(ImGuiMod_Alt,(e.key.mod&SDL_KMOD_ALT)!=0);
                io.AddKeyEvent(ImGuiMod_Shift,(e.key.mod&SDL_KMOD_SHIFT)!=0);
                switch (e.key.scancode) {
                case SDL_SCANCODE_BACKSPACE: io.AddKeyEvent(ImGuiKey_Backspace,down); break;
                case SDL_SCANCODE_DELETE: io.AddKeyEvent(ImGuiKey_Delete,down); break;
                case SDL_SCANCODE_LEFT: io.AddKeyEvent(ImGuiKey_LeftArrow,down); break;
                case SDL_SCANCODE_RIGHT: io.AddKeyEvent(ImGuiKey_RightArrow,down); break;
                case SDL_SCANCODE_HOME: io.AddKeyEvent(ImGuiKey_Home,down); break;
                case SDL_SCANCODE_END: io.AddKeyEvent(ImGuiKey_End,down); break;
                case SDL_SCANCODE_RETURN: io.AddKeyEvent(ImGuiKey_Enter,down); break;
                case SDL_SCANCODE_ESCAPE: io.AddKeyEvent(ImGuiKey_Escape,down); break;
                case SDL_SCANCODE_A: io.AddKeyEvent(ImGuiKey_A,down); break;
                case SDL_SCANCODE_C: io.AddKeyEvent(ImGuiKey_C,down); break;
                case SDL_SCANCODE_V: io.AddKeyEvent(ImGuiKey_V,down); break;
                case SDL_SCANCODE_X: io.AddKeyEvent(ImGuiKey_X,down); break;
                case SDL_SCANCODE_Z: io.AddKeyEvent(ImGuiKey_Z,down); break;
                case SDL_SCANCODE_Y: io.AddKeyEvent(ImGuiKey_Y,down); break;
                default: break;
                }
            }
            switch (e.type) {
            case SDL_EVENT_TEXT_INPUT:
                if (e.text.text) ImGui::GetIO().AddInputCharactersUTF8(e.text.text);
                break;
            case SDL_EVENT_DROP_FILE:
                if (buildMode && yard.painting() && showPanel && e.drop.data) {
                    if (shipyard::DesignFiles::matches(e.drop.data)) {
                        yard.designs.files.drop(e.drop.data);
                        break;
                    }
                    const auto& tools=yard.brushes;
                    const auto& art=refit.shape.paint;
                    yard.files.drop(e.drop.data,tools.flag,tools.sail,
                        tools.flag ? art.flag.active : art.sails[tools.sail].active);
                }
                break;
            case SDL_EVENT_QUIT: running = false; break;
            case SDL_EVENT_KEY_DOWN:
                if (e.key.key == SDLK_ESCAPE && ImGui::GetDragDropPayload()) break;
                if (e.key.key == SDLK_ESCAPE && !e.key.repeat && !enteringText &&
                    !ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopup)) {
                    if (buildMode && showPanel && yard.painting() && yard.brushes.transform.active())
                        yard.brushes.layerAction=shipyard::LayerAction::Revert;
                    else if (buildMode && showPanel && yard.painting() && yard.brushes.selection.active())
                        yard.brushes.action=shipyard::SelectAction::Done;
                    else running=false;
                }
                else if (!ImGui::GetIO().WantCaptureKeyboard && !ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopup)) {
                    const auto key = e.key.scancode;
                    if (e.key.repeat && key != SDL_SCANCODE_C && key != SDL_SCANCODE_V && key != SDL_SCANCODE_X) break;
                    if (key == SDL_SCANCODE_F && canOrbit()) {
                        if (onCloth()) {
                            yard.brushes.view={};
                            ship_mesh::clearPaint();
                        } else camera() = {};
                        if (buildMode && &camera()==&yardCamera) yardCamera.yaw = 2.15f;
                    } else if (key == SDL_SCANCODE_TAB) {
                        if (ashore && !buildMode) shore.destination = (shore.destination+1)%4;
                        else showPanel = !showPanel;
                    } else if (buildMode) {
                        if (key==SDL_SCANCODE_S && (e.key.mod & SDL_KMOD_CTRL)) {
                            showPanel=true;
                            yard.drafts.quickSave(yard);
                            break;
                        }
                        if (key == SDL_SCANCODE_B && walkMode) cross = true;
                        if (key == SDL_SCANCODE_SPACE) yard.fit(yard.nextSlot());
                        if (yard.planning && showPanel && (e.key.mod & SDL_KMOD_CTRL)) {
                            if (e.key.repeat) break;
                            if (key == SDL_SCANCODE_Z) yard.historyRequest = (e.key.mod & SDL_KMOD_SHIFT) ? 1 : -1;
                            if (key == SDL_SCANCODE_Y) yard.historyRequest = 1;
                            if (yard.painting()) {
                                auto& tools=yard.brushes;
                                const bool layer=e.key.mod & SDL_KMOD_SHIFT;
                                if (key==SDL_SCANCODE_G) tools.layerAction=layer ?
                                    shipyard::LayerAction::Ungroup : shipyard::LayerAction::Group;
                                if (key==SDL_SCANCODE_T) tools.layerAction=shipyard::LayerAction::Transform;
                                if (key==SDL_SCANCODE_C) {
                                    if (layer || tools.transform.active() || !tools.selection.active()) tools.layerAction=shipyard::LayerAction::Copy;
                                    else tools.action=shipyard::SelectAction::Copy;
                                }
                                if (key==SDL_SCANCODE_V) {
                                    if (layer || tools.layerCopied) tools.layerAction=shipyard::LayerAction::Paste;
                                    else tools.action=shipyard::SelectAction::Paste;
                                }
                                if (key==SDL_SCANCODE_A) tools.action=shipyard::SelectAction::All;
                                if (key==SDL_SCANCODE_X) tools.action=shipyard::SelectAction::Cut;
                                if (key==SDL_SCANCODE_D) tools.action=shipyard::SelectAction::Done;
                                if (key==SDL_SCANCODE_I && layer) tools.action=shipyard::SelectAction::Invert;
                            }
                            break;
                        }
                        if (yard.painting() && showPanel) {
                            if ((key==SDL_SCANCODE_RETURN || key==SDL_SCANCODE_KP_ENTER) && yard.brushes.transform.active())
                                yard.brushes.layerAction=shipyard::LayerAction::Finish;
                            if (key==SDL_SCANCODE_DELETE) yard.brushes.action=shipyard::SelectAction::Delete;
                            if (key==SDL_SCANCODE_X) std::swap(yard.brushes.ink,yard.brushes.alternate);
                            if (key==SDL_SCANCODE_LEFTBRACKET) yard.brushes.adjustSize(refit.shape.paint,-1);
                            if (key==SDL_SCANCODE_RIGHTBRACKET) yard.brushes.adjustSize(refit.shape.paint,1);
                            if (key==SDL_SCANCODE_G) yard.brushes.grid=!yard.brushes.grid;
                            auto& tools=yard.brushes;
                            const auto& art=refit.shape.paint;
                            auto single=[](const auto& stack){ return stack.count()==1 && stack.editable(); };
                            if (!tools.transform.active() && !(e.key.mod & (SDL_KMOD_ALT|SDL_KMOD_GUI)) &&
                                (tools.flag ? single(art.flag) : single(art.sails[tools.sail]))) {
                                using namespace shipyard;
                                switch (key) {
                                case SDL_SCANCODE_B: tools.chooseTool(Brush::Paint); break;
                                case SDL_SCANCODE_P: tools.chooseTool(Brush::Pencil); break;
                                case SDL_SCANCODE_E: tools.chooseTool(Brush::Erase); break;
                                case SDL_SCANCODE_I: tools.chooseTool(Brush::Pick); break;
                                case SDL_SCANCODE_K: tools.chooseTool(Brush::Fill); break;
                                case SDL_SCANCODE_U: tools.chooseTool(Brush::Shape); break;
                                case SDL_SCANCODE_D: tools.chooseTool(Brush::Gradient); break;
                                case SDL_SCANCODE_S:
                                    tools.chooseTool(Brush::Retouch);
                                    tools.retouchKind=RetouchKind::Clone;
                                    break;
                                case SDL_SCANCODE_T: tools.switchMode(PaintMode::Text); break;
                                case SDL_SCANCODE_M: tools.chooseSelection(SelectionShape::Rectangle); break;
                                case SDL_SCANCODE_L: tools.chooseSelection(SelectionShape::Lasso); break;
                                case SDL_SCANCODE_W: tools.chooseSelection(SelectionShape::Wand); break;
                                default: break;
                                }
                            }
                            break;
                        }
                        if (key == SDL_SCANCODE_BACKSPACE && !walkMode && !yard.planning) yard.build.undo();
                        if (key == SDL_SCANCODE_G) yard.grid = !yard.grid;
                        if (key == SDL_SCANCODE_V) refit.setLoad(refit.shape.cargoMass - 200);
                        if (key == SDL_SCANCODE_C) refit.setLoad(refit.shape.cargoMass + 200);
                    } else if (ashore) {
                        if (key >= SDL_SCANCODE_1 && key <= SDL_SCANCODE_4) shore.destination = key-SDL_SCANCODE_1;
                        if (key == SDL_SCANCODE_E) {
                            if (auto npc = shore.walker.nearby()) {
                                if (npc->stop == port::Stop::Dock) {
                                    ashore = dragging = false;
                                    seaCamera = {};
                                } else if (npc->stop == port::Stop::Shipwright) enterYard();
                                else shore.visit(npc->stop, ledger);
                            }
                        }
                    } else if (key == SDL_SCANCODE_P) paused = !paused;
                    else if (key == SDL_SCANCODE_Y) enterYard();
                    else if (key == SDL_SCANCODE_R) resetShip();
                    else if (!paused && !stability.lost) {
                        if (key == SDL_SCANCODE_H) {
                            onDeck = !onDeck;
                            dragging = showPanel = false;
                            if (onDeck) { deck.board(ship); deckCamera = {}; }
                            else seaCamera = {};
                        } else if (key == SDL_SCANCODE_E &&
                                   sea::Shore::canDock(worldX-islandX,worldZ-islandZ,speed,sea::zoneLevel(zones,worldX,worldZ)==0)
                                   && !stability.sinking && !sea::getShipStats(ship).sinking) moor();
                        else if (!onDeck) switch (key) {
                        case SDL_SCANCODE_W: sails.step(1); break;
                        case SDL_SCANCODE_S: sails.step(-1); break;
                        case SDL_SCANCODE_C: ship.systems.cargo_mass = ship.systems.cargo_mass + 200; break;
                        case SDL_SCANCODE_V: ship.systems.cargo_mass = std::max(ship.systems.cargo_mass - 200,0.0); break;
                        case SDL_SCANCODE_X: damagePlank(); break;
                        case SDL_SCANCODE_Z: repairAll(); break;
                        case SDL_SCANCODE_SPACE: fire(); break;
                        case SDL_SCANCODE_LSHIFT:
                        case SDL_SCANCODE_RSHIFT: orders.brace = true; break;
                        case SDL_SCANCODE_B: orders.board = true; break;
                        default: break;
                        }
                    }
                }
                break;
            case SDL_EVENT_WINDOW_RESIZED:
                if (e.window.data1 <= 0 || e.window.data2 <= 0) break;
                width = e.window.data1;
                height = e.window.data2;
                bgfx::reset((uint32_t)width, (uint32_t)height, init.resolution.reset);
                break;
            // Queue each transition. Polling only the final state loses a
            // click when press and release arrive in the same frame.
            case SDL_EVENT_MOUSE_MOTION:
                if (canOrbit() && onCloth() && (panning || (dragging && yard.flat()))) {
                    yard.brushes.view.pan(e.motion.xrel,e.motion.yrel,width,height,panelWidth());
                    ship_mesh::clearPaint();
                } else if (canOrbit() && dragging) camera().drag(e.motion.xrel,e.motion.yrel);
                ImGui::GetIO().AddMousePosEvent(e.motion.x, e.motion.y);
                break;
            case SDL_EVENT_MOUSE_BUTTON_DOWN:
            case SDL_EVENT_MOUSE_BUTTON_UP: {
                const int button = e.button.button == SDL_BUTTON_LEFT ? ImGuiMouseButton_Left
                                 : e.button.button == SDL_BUTTON_RIGHT ? ImGuiMouseButton_Right
                                 : e.button.button == SDL_BUTTON_MIDDLE ? ImGuiMouseButton_Middle : -1;
                if (button == ImGuiMouseButton_Middle)
                    panning = onCloth() && !ImGui::GetIO().WantCaptureMouse && e.type==SDL_EVENT_MOUSE_BUTTON_DOWN;
                if (button == ImGuiMouseButton_Right)
                    dragging = canOrbit() && !ImGui::GetIO().WantCaptureMouse && e.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
                if (button == ImGuiMouseButton_Left && e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && dragging &&
                    !buildMode && !ashore && !paused && !onDeck && !stability.lost && !ImGui::GetIO().WantCaptureMouse) fire();
                if (button >= 0) {
                    ImGui::GetIO().AddMousePosEvent(e.button.x, e.button.y);
                    ImGui::GetIO().AddMouseButtonEvent(button, e.type == SDL_EVENT_MOUSE_BUTTON_DOWN);
                }
                break;
            }
            case SDL_EVENT_MOUSE_WHEEL:
                if (canOrbit() && !ImGui::GetIO().WantCaptureMouse) {
                    const float delta=e.wheel.direction==SDL_MOUSEWHEEL_FLIPPED ? -e.wheel.y : e.wheel.y;
                    if (onCloth()) {
                        yard.brushes.view.scroll(delta,e.wheel.mouse_x,e.wheel.mouse_y,width,height,panelWidth());
                        ship_mesh::clearPaint();
                    } else camera().scroll(delta);
                } else ImGui::GetIO().AddMouseWheelEvent(e.wheel.x, e.wheel.y);
                break;
            case SDL_EVENT_WINDOW_FOCUS_LOST:
                saveOnBlur=true;
                dragging=panning=false;
                orders = {};
                [[fallthrough]];
            case SDL_EVENT_WINDOW_FOCUS_GAINED:
                ImGui::GetIO().AddFocusEvent(e.type == SDL_EVENT_WINDOW_FOCUS_GAINED);
                break;
            default: break;
            }
        }

        const uint64_t now = SDL_GetTicksNS();
        // Give screenshot comparisons the same simulation time on any renderer.
        const float frameDt = shotMode ? 1.0f / 60.0f : std::min(0.1f, (now - last) / 1.0e9f);
        last = now;
        const float dt = buildMode || ashore || paused || stability.sinkDepth >= 12 ? 0.0f : frameDt;
        timeSec += dt;
        if (buildMode) yardTime += frameDt;

        const bool* keys = SDL_GetKeyboardState(nullptr);
        const bool kbFree = !ImGui::GetIO().WantCaptureKeyboard;
        const float steer = kbFree ? float(keys[SDL_SCANCODE_D]) - float(keys[SDL_SCANCODE_A]) : 0;
        const float move = kbFree ? float(keys[SDL_SCANCODE_W]) - float(keys[SDL_SCANCODE_S]) : 0;
        if (ashore && !buildMode) {
            shore.walker.update(frameDt, move, steer, keys[SDL_SCANCODE_LSHIFT] || keys[SDL_SCANCODE_RSHIFT]);
            shore.time += frameDt;
            shore.notice = std::max(0.0f,shore.notice-frameDt);
        }
        if (onDeck) {
            const float strafe = kbFree ? float(keys[SDL_SCANCODE_C]) - float(keys[SDL_SCANCODE_Z]) : 0;
            deck.update(ship,dt,move,steer,strafe);
        }
        if (!stability.lost && dt>0) sails.update(dt, !onDeck && move > 0, !onDeck && move < 0);
        const int effTier = sails.tier;

        // Real points of sail: no drive in the no-go zone (you must tack upwind),
        // fastest on a reach, slower dead downwind. Wind shifts slowly.
        windDir += 0.01f * dt;
        if (windDir > 6.28318531f) windDir -= 6.28318531f;
        const float align = std::cos(heading - windDir);
        const float awaRad = std::acos(clampf(-align, -1.0f, 1.0f)); // wind angle off the bow
        const float awaDeg = awaRad * 57.2957795f;
        const float windFactor = float(sea::sailPower(awaDeg));      // 0 in irons .. 1 on a reach

        activeProfile = sea::bakeHullProfile(ship);
        float rig = float(sea::rigIntegrity(ship));
        handling.update(stability.lost ? 0 : dt,activeProfile,effTier,onDeck ? 0 : steer,
                        windFactor*float(stability.drive()),rig,speed,heading,std::sin(windDir-heading));
        handling.applyStrain(ship,activeProfile);
        float lx = worldX - islandX, lz = worldZ - islandZ;
        auto underway=activeProfile;
        underway.draft+=stability.immersion;
        const bool aground = dt > 0 && !stability.lost && harbor::sail(lx, lz, heading, speed * dt, underway);
        if (aground) speed = 0.0f;
        worldX = islandX + lx;
        worldZ = islandZ + lz;
        const float islX = islandX - worldX, islZ = islandZ - worldZ; // island vs. our ship
        const float islandDist = std::sqrt(islX * islX + islZ * islZ);
        const bool inSafeZone = sea::zoneLevel(zones, worldX, worldZ) == 0; // harbour truce - no combat

        const float sailFullness = handling.canvas;
        const bool canDock = sea::Shore::canDock(lx,lz,speed,inSafeZone);

        sea::Stats stats = sea::getShipStats(ship);
        sea::FloatPose pose = sea::computeFloatPose(ship, waves, timeSec, worldX, worldZ, heading, &activeProfile);
        // The same roll drives the deck camera, hull, shadow and shot origins.
        // Keep simulating the overturn and descent after control is lost.
        stability.update(dt,activeProfile,stats,pose,sailFullness*rig,windFactor,
                         std::sin(windDir-heading),speed,handling.rudder);
        const bool weSank = stability.lost;
        if (weSank) { speed=0; onDeck=false; }
        const sea::Helm player{worldX, worldZ, heading, speed, pose};
        const int prizes = duel.prizes, sunk = duel.sunk;
        const auto previousPatrol = duel.patrol;
        if (!weSank) duel.update(dt, timeSec, waves, zones, ship, player, orders);
        if (duel.prizes > prizes || duel.sunk > sunk) ledger.victory(duel.prizes > prizes, duel.level);
        orders = {};
        stats = sea::getShipStats(ship);
        stats.floatMargin -= stability.waterKg;
        stats.sinking = stability.sinking || stats.floatMargin<=0;
        rig = float(sea::rigIntegrity(ship));
        const auto& enemy = duel.enemy;
        const auto& patrol = duel.patrol;
        const auto enemyStats = sea::getShipStats(enemy);
        const auto aim = sea::aim(player, patrol, enemy.bounds);
        const bool enemyGone = duel.stage == Stage::Sunk;
        if (dt > 0) {
            playerWake.update(timeSec, worldX, worldZ, heading, speed,
                              float(activeProfile.waterlineLength) * 0.5f, float(activeProfile.waterlineBeam) * 0.5f);
            // The harbour boundary can stop the patrol even with its sails set.
            const float travel = std::hypot(patrol.x - previousPatrol.x, patrol.z - previousPatrol.z);
            const float way = enemyGone ? 0 : std::min(patrol.speed, travel / dt);
            patrolWake.update(timeSec, patrol.x, patrol.z, patrol.heading, way,
                              float(duel.profile.waterlineLength) * 0.5f, float(duel.profile.waterlineBeam) * 0.5f);
        }
        const bool captured = duel.stage == Stage::Captured;
        const bool boarding = duel.stage == Stage::Boarding;
        const bool boardable = !inSafeZone && duel.stage == Stage::Struck && duel.alongside(player);

        imgui_bgfx::beginFrame(width, height, frameDt);

        if (!hideUI && ashore && !buildMode) drawPort(shore, ledger, townCamera.yaw, width, height);
        else if (!hideUI && !showPanel) {
            ImGui::SetNextWindowPos(ImVec2(20, 20));
            const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings;
            ImGui::Begin("Voyage", nullptr, flags);
            const ImVec4 brass(0.96f, 0.79f, 0.47f, 1.0f);
            if (buildMode) ImGui::TextColored(brass, "SHIPYARD");
            else ImGui::TextColored(brass, "CAYO PERDIDO  /  %s", onDeck ? "ON DECK" : inSafeZone ? "HARBOUR" : "AT SEA");
            if (buildMode) {
                if (yard.planning) ImGui::TextUnformatted("Lofting preview");
                else ImGui::Text("%d / %d pieces", yard.build.placed, yard.build.total());
                if (walkMode) ImGui::TextUnformatted(walker.crossing() ? "On gangplank" : walker.onDeck() ? "On deck" : "On the dock");
            } else {
                const char* sailNames[] = { "Furled", "Half sail", "Full sail", "Travel" };
                ImGui::PushFont(nullptr, 23);
                ImGui::Text("%.1f kn", speed * 1.94384f);
                ImGui::PopFont();
                ImGui::SameLine(116);
                ImGui::TextUnformatted(sailNames[effTier]);
                auto meter = [&](const char* label, float amount) {
                    ImGui::TextUnformatted(label);
                    ImGui::SameLine(64);
                    ImDrawList* draw = ImGui::GetWindowDrawList();
                    const auto bar = ImGui::GetCursorScreenPos();
                    const ImVec2 a(bar.x, bar.y + 5);
                    draw->AddRectFilled(a, ImVec2(a.x + 112, a.y + 6), IM_COL32(54, 82, 89, 255), 3);
                    draw->AddRectFilled(a, ImVec2(a.x + 112 * amount, a.y + 6),
                                        amount < 0.4f ? IM_COL32(244, 124, 96, 255) : IM_COL32(106, 220, 192, 255), 3);
                    ImGui::Dummy(ImVec2(112, 16));
                    ImGui::SameLine();
                    ImGui::Text("%3.0f%%", amount * 100.0f);
                };
                // Zero spare buoyancy is the point at which she starts to sink.
                auto reserve = [](const sea::Stats& s) {
                    const double capacity = s.maxVolume * sea::WATER_DENSITY - s.mass + s.cargoMass;
                    return std::clamp(float(s.floatMargin / std::max(1.0, capacity)), 0.0f, 1.0f);
                };
                meter("Hull", reserve(stats));
                meter("Rig", rig);
                if (!weSank && (stability.waterKg>1 || stability.awash || stability.leaking || std::abs(pose.heel)>0.35)) {
                    ImGui::TextColored(brass,"Heel %.0f deg   %.0f kg water",std::abs(pose.heel)*57.29578,stability.waterKg);
                    if (stability.leaking) ImGui::TextColored(kRed,"Open seam   [Y] Refit");
                    if (stability.awash) ImGui::TextColored(kRed,onDeck ? "Deck awash   [H] Helm" : "Deck awash   [S] Reef");
                    else if (stability.flow < 0) ImGui::TextColored(kGreen,"Pumping %.0f kg/s",-stability.flow);
                    else if (stability.flow > 0) ImGui::TextColored(kRed,"Flooding %.0f kg/s",stability.flow);
                }
                if (rig < 0.01f) ImGui::TextColored(kRed, onDeck ? "Rig down   [H] Helm" : "Rig down   [Z] Repair");
                if (std::abs(handling.helmPull)>0.08f && !weSank)
                    ImGui::TextColored(brass,"Helm pulls %s  %.0f%%",handling.helmPull>0?"right":"left",100*std::abs(handling.helmPull));
                const bool leaking=handling.leakingBay(ship,activeProfile);
                if (leaking && !weSank && !stability.leaking)
                    ImGui::TextColored(kRed,"Bay %d leaks   %s",activeProfile.weakBay+1,onDeck ? "[H] Helm" : "[Z] Repair");
                if (handling.strainTime>0 && !weSank) {
                    ImGui::TextColored(kRed,"Bay %d   Seam strain %.0f%%",activeProfile.weakBay+1,handling.strainTime/0.12f);
                    ImGui::TextColored(brass,effTier<2 ? "Relieving load" : onDeck ? "[H] Helm to reef" : "[S] Reef to half sail");
                } else if (handling.stress>0.18f && effTier>=2 && !weSank)
                    ImGui::TextColored(brass,"Excess heel   [S] Reef");
                if (activeProfile.gm <= 0 && !weSank) ImGui::TextColored(kRed,"Unstable   [Y] Refit");
                ImGui::Separator();
                if (weSank) {
                    ImGui::TextColored(kRed,stability.capsized ? "Capsized   [R] Reset" : "Sunk   [R] Reset");
                    if (ImGui::Button("Redesign ship   [Y]",{-1,28})) enterYard();
                }
                else if (paused) ImGui::TextColored(brass, "Paused   [P] Resume");
                else if (stats.sinking && onDeck) ImGui::TextColored(kRed, "Sinking   [H] Take helm");
                else if (stats.sinking) ImGui::TextColored(kRed, stats.cargoMass > 0 ? "Sinking  [V] Drop cargo" :
                    stability.leaking ? "Sinking   [Y] Refit" : "Sinking   [Z] Repair");
                else if (canDock) ImGui::TextColored(kGreen, "[E]  Go ashore");
                else if (inSafeZone && sea::Shore::range(lx,lz) <= 22) ImGui::TextColored(brass,"[S] Slow to dock");
                else if (aground) ImGui::TextColored(brass, "Aground   [A/D] Turn");
                else if (inSafeZone || duel.holdFire) {
                    ImGui::TextColored(kGreen, "South quay   %.0f m",sea::Shore::range(lx,lz));
                    if (duel.holdFire) ImGui::TextDisabled("Patrol holding fire");
                }
                else if (captured) ImGui::TextColored(kGreen, "Prize captured  x%d", duel.prizes);
                else if (enemyGone) ImGui::TextColored(kGreen, "Enemy sunk  x%d", duel.sunk);
                else if (boarding) ImGui::TextColored(brass, "Boarding   %.1f s", duel.boardTime);
                else if (duel.stage == Stage::Foundering) ImGui::TextColored(brass, "Patrol going under");
                else if (duel.stage == Stage::Struck) {
                    ImGui::TextColored(brass, "Surrendered   %.0f s", std::ceil(duel.window));
                    if (boardable) ImGui::TextColored(kGreen, "[B] Board the prize");
                    else if (aim.range >= 12) ImGui::Text("Close to 12 m   %.0f m", aim.range);
                    else ImGui::TextUnformatted("[S] Slow below 8.7 kn");
                } else {
                    ImGui::TextColored(brass, "%s   %.0f m", enemy.display_name.c_str(), aim.range);
                    meter("Foe", reserve(enemyStats));
                    if (duel.braceTime > 0) ImGui::TextColored(kGreen, "Braced   %.1f s", duel.braceTime);
                    else if (duel.reload > 0) ImGui::Text("Reloading   %.1f s", duel.reload);
                    else if (aim.range > 42) ImGui::TextDisabled("Close to gun range");
                    else if (aim.aligned) ImGui::TextColored(kGreen, "%s   [Space] Fire", aim.side > 0 ? "Starboard" : "Port");
                    else ImGui::Text("[%s] Turn %s %.0f deg", aim.turnDegrees < 0 ? "A" : "D",
                                     aim.turnDegrees < 0 ? "left" : "right", std::abs(aim.turnDegrees));
                    if (duel.braceCooldown > 0 && duel.braceTime <= 0) ImGui::TextDisabled("Brace ready in %.1f s", duel.braceCooldown);
                    else if (!duel.incoming.empty() && duel.braceTime <= 0) ImGui::TextColored(kRed, "Incoming! [Shift] Brace");
                }
            }
            if (!buildMode && !ashore && !onDeck && !paused && !weSank) {
                if (dragging && !inSafeZone)
                    ImGui::TextColored(brass,"[LMB] %s",sea::weaponName(sea::weaponAt(seaCamera.yaw)));
                if (ledger.reward) ImGui::TextColored(brass,"Collect bounty at tavern");
                if (ImGui::Button("Shipyard    [Y]", ImVec2(-1, 28))) enterYard();
            }
            if (ImGui::Button(buildMode ? "Show yard    [Tab]" : "Ship log    [Tab]", ImVec2(-1, 28))) showPanel = true;
            ImGui::End();

            if (width >= 650 && height >= 410) {
                ImGui::SetNextWindowPos(ImVec2(width * 0.5f, height - 18.0f), ImGuiCond_Always, ImVec2(0.5f, 1));
                ImGui::Begin("Helm", nullptr, flags | ImGuiWindowFlags_NoInputs);
                if (buildMode) ImGui::TextUnformatted(walkMode ? "W/S  Walk    A/D  Turn    B  Gangplank    Tab  Yard" :
                    onCloth() ? "Middle drag  Pan    Wheel  Zoom    F  Reset    Tab  Yard" :
                    yard.planning ? "Right drag  Orbit    Wheel  Zoom    F  Reset    Tab  Yard" :
                                    "Space  Fit    Backspace  Undo    G  Guides    Tab  Yard");
                else if (paused) ImGui::TextUnformatted("P  Resume      Right drag  Orbit      Wheel  Zoom      F  Reset");
                else if (onDeck) ImGui::TextUnformatted("W/S  Walk     A/D  Turn     Z/C  Sidestep     H  Take helm");
                else if (width < 810) ImGui::TextUnformatted("W/S Sails   A/D Steer   H Deck   RMB Aim   Space Fire");
                else if (inSafeZone) ImGui::TextUnformatted("W/S  Sails    A/D  Steer    H  Walk deck    E  Dock    Right drag  Look    F  Reset view");
                else ImGui::TextUnformatted("W/S  Sails    A/D  Steer    H  Deck    Q  Track    RMB  Aim    Space  Fire    Shift  Brace");
                ImGui::End();
            }
        }
        if (!hideUI && !showPanel && !buildMode && !ashore && !paused && !weSank && width >= 640 && height >= 380 &&
            (duel.blockTime > 0 || duel.hurtTime > 0 || duel.hitTime > 0)) {
            ImGui::SetNextWindowPos(ImVec2(width * 0.5f, height - 84.0f), ImGuiCond_Always, ImVec2(0.5f, 1));
            ImGui::Begin("Volley", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs |
                ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings);
            if (duel.blockTime > 0) ImGui::TextColored(kGreen, "Braced! Damage blocked");
            if (duel.hurtTime > 0) ImGui::TextColored(kRed, "Our ship was hit");
            if (duel.hitTime > 0) ImGui::TextColored(kGreen, "Direct hit on patrol");
            ImGui::End();
        }
        auto action=YardAction::Stay;
        if (!hideUI && showPanel && buildMode) {
            const int oldSail=yard.brushes.sail;
            const bool oldFlag=yard.brushes.flag, oldFlat=yard.flat(), oldPaint=yard.painting();
            action=yard.panel(cfg,ship,showPanel,width,height);
            if (yard.draftLoaded || oldSail!=yard.brushes.sail || oldFlag!=yard.brushes.flag ||
                oldFlat!=yard.flat() || oldPaint!=yard.painting()) dragging=panning=false;
        } else if (!hideUI && showPanel && !ashore) {
            ImGui::SetNextWindowPos(ImVec2(24, 24), ImGuiCond_FirstUseEver);
            ImGui::SetNextWindowSizeConstraints(ImVec2(280, 160), ImVec2(std::max(280, width - 24), std::max(160, height - 24)));
            ImGui::SetNextWindowSize(ImVec2(std::min(436.0f, width - 48.0f), std::min(height - 48.0f, 610.0f)), ImGuiCond_FirstUseEver);
            ImGui::Begin("Ship log    [Tab]", &showPanel, ImGuiWindowFlags_NoCollapse);
            if (paused) ImGui::TextColored(kGreen, "Paused   [P] Resume");
            else ImGui::TextColored(stats.sinking ? kRed : kGreen, stats.sinking ? "Status: SINKING" : "Status: afloat");
            if (aground) ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.25f, 1.0f), "Aground - steer away from shore with A / D");
            if (captured)      ImGui::TextColored(kGreen, ">>> PRIZE TAKEN - enemy boarded & captured <<<");
            else if (enemyGone) ImGui::TextColored(kGreen, ">>> ENEMY SUNK <<<");
            else if (weSank) ImGui::TextColored(kRed,stability.capsized ? "Capsized   [R] Reset" : "Sunk   [R] Reset");
            ImGui::Separator();
            if (ImGui::CollapsingHeader("Cargo, repairs & controls")) {
                ImGui::BeginDisabled(weSank);
                float cargo = float(ship.systems.cargo_mass);
                if (ImGui::SliderFloat("Cargo (kg)", &cargo, 0.0f, std::max(cargo,float(stats.maxVolume * sea::WATER_DENSITY)), "%.0f",ImGuiSliderFlags_AlwaysClamp))
                    ship.systems.cargo_mass = cargo;
                if (ImGui::Button("Damage plank")) damagePlank();
                ImGui::SameLine();
                if (ImGui::Button("Repair")) repairAll();
                ImGui::EndDisabled();
                ImGui::SameLine();
                if (ImGui::Button("Reset")) resetShip();
                ImGui::TextWrapped("W raises sail. Hold at full for travel speed. S lowers sail. Steer with A and D.");
                ImGui::TextWrapped("Space fires. Shift braces. B boards. C/V change cargo. X damages, Z repairs and R resets.");
                ImGui::TextWrapped("Right drag to orbit, wheel to zoom, F to reset the view. Hold Q to track a patrol. P pauses.");
                ImGui::TextWrapped("The dial shows home in turquoise and the patrol in red. The bow always points up.");
            }
            if (ImGui::Button("Open shipyard   [Y]", {-1,30})) enterYard();
            ImGui::Text("%d crowns   %d crates   %d guns per side",ledger.crowns,ledger.plunder,ship.systems.cannon_count);
            ImGui::TextWrapped("H leaves or takes the helm. Approach the south quay at half sail, then press E to go ashore.");
            ImGui::TextWrapped("Hold right mouse and look ahead for chain shot, abeam for guns or astern for kegs. Left click fires.");
            if (ImGui::CollapsingHeader("Sailing", ImGuiTreeNodeFlags_DefaultOpen)) {
                const char* tierName = effTier == 0 ? "anchored"
                                     : (effTier == 1 ? "half sail"
                                     : (effTier == 2 ? "full sail" : "TRAVEL SPEED"));
                ImGui::Text("Sails:   %s", tierName);
                ImGui::Text("Speed:   %.1f kn", speed * 1.94384f);
                ImGui::TextColored(rig < 0.6f ? kRed : (rig < 0.99f ? ImVec4(1.0f, 0.8f, 0.3f, 1.0f) : kGreen),
                                   "Rig:     %.0f%%", rig * 100.0f);
                ImGui::Text("Heading: %03d deg", (360 + int(std::round(heading * 57.2957795f))) % 360);
                ImGui::Text("Wind:    %.0f deg off bow  (%s)", awaDeg, sea::pointOfSail(awaDeg));
                ImGui::TextColored(windFactor < 0.08f ? kRed : kGreen, "Drive:   %.0f%%%s",
                                   windFactor * 100.0f, windFactor < 0.08f ? "   in irons - bear away!" : "");
                ImGui::Text("Port:    %.0f m", islandDist);
                if (inSafeZone) ImGui::TextColored(kGreen, ">> SAFE ZONE - harbour truce <<");
                else {
                    const int zlvl = sea::zoneLevel(zones, worldX, worldZ);
                    ImGui::TextColored(zlvl >= 4 ? kRed : kGreen, "Zone:    level %d waters (%s patrol)",
                                       zlvl, sea::zoneShipName(zlvl));
                }
                const char* hs = activeProfile.gm <= 0 ? "unstable" : activeProfile.gm < 0.1 ? "tender"
                                 : activeProfile.gm < 0.6 ? "balanced" : "stiff";
                ImGui::Text("Hull:    %.0f%% speed, %.0f%% turn (%s)",
                            activeProfile.topSpeedFactor * 100.0, activeProfile.turnFactor * 100.0, hs);
                ImGui::Text("Masts %d   %.1f m2   %.0f%% draw",ship.systems.mast_count,activeProfile.sailArea,
                            100*activeProfile.driveEfficiency);
                ImGui::Text("Draft %.2f m   GM %+.2f m",activeProfile.draft+stability.immersion,activeProfile.gm);
                ImGui::Text("Heel %.1f deg   Water %.0f kg   %+.1f kg/s",std::abs(pose.heel)*57.29578,stability.waterKg,stability.flow);
            }
            if (ImGui::CollapsingHeader("Gunnery & boarding", ImGuiTreeNodeFlags_DefaultOpen)) {
                ImGui::Text("Patrol   %s (level %d)   %.0f m", enemy.display_name.c_str(), duel.level, aim.range);
                ImGui::Text("Voyage   %d captured   %d sunk", duel.prizes, duel.sunk);
                if (inSafeZone) ImGui::TextColored(kGreen, "Harbour truce");
                else if (duel.resolved()) ImGui::Text("Next patrol in %.1f s", duel.respawn);
                else if (boarding) ImGui::TextColored(kGreen, "Boarding...");
                else if (boardable) ImGui::TextColored(kGreen, "Alongside - press B to board!");
                else if (duel.stage == Stage::Struck) ImGui::Text("Surrendered   %.1f s to board", duel.window);
                else if (duel.stage == Stage::Foundering) ImGui::TextUnformatted("Patrol going under");
                else {
                    ImGui::Text("Incoming   %d shots", int(duel.incoming.size()));
                    ImGui::TextWrapped("Tap Shift to brace for 0.75 s. You can fire again when the brace ends.");
                }
            }
            ImGui::Separator();
            ImGui::TextColored(passing == total ? kGreen : kRed, "Model self-tests: %d / %d passing", passing, total);
            if (ImGui::CollapsingHeader("Self-tests")) {
                for (const auto& r : results)
                    ImGui::TextColored(r.pass ? kGreen : kRed, "%s  %s", r.pass ? "PASS" : "FAIL", r.name.c_str());
            }
            ImGui::Separator();
            if (ImGui::CollapsingHeader("Test Sloop - stats", ImGuiTreeNodeFlags_DefaultOpen)) {
                ImGui::Text("Pieces:       %d", stats.pieceCount);
                ImGui::Text("Mass:         %.0f kg", stats.mass);
                ImGui::Text("Buoyancy:     %.0f kg-eq", stats.buoyancyScore);
                ImGui::Text("Cargo:        %.0f kg", stats.cargoMass);
                ImGui::Text("Damage:       %.0f%%", stats.damageRatio * 100.0);
                ImGui::TextColored(stats.floatMargin > 0 ? kGreen : kRed, "Float margin: %.0f kg", stats.floatMargin);
            }
            if (ImGui::CollapsingHeader("Buoyancy (live)", ImGuiTreeNodeFlags_DefaultOpen)) {
                ImGui::Text("Heave: %+.2f m", pose.heaveY);
                ImGui::Text("Pitch: %+.2f deg", pose.pitch * 57.2957795);
                ImGui::Text("Heel:  %+.2f deg", pose.heel * 57.2957795);
            }
            ImGui::Separator();
            ImGui::Text("Frame %d   %.1f FPS", frame, ImGui::GetIO().Framerate);
            ImGui::TextDisabled("%s   /   Esc to quit", bgfx::getRendererName(bgfx::getRendererType()));
            ImGui::End();
        } // !hideUI

        // Wind vane HUD (hidden while building on the stocks, or capturing a clean shot).
        if (!buildMode && !ashore && !hideUI && width >= (showPanel ? 690 : 510) && height >= 300) {
            auto norm = [](float a) {
                while (a > 3.14159265f) a -= 6.28318531f;
                while (a <= -3.14159265f) a += 6.28318531f;
                return a;
            };
            const float kTrueWind = 12.0f;
            const float trueSrcRel = norm((windDir + 3.14159265f) - heading);
            const sea::ApparentWind aw = sea::apparentWind(windDir, kTrueWind, heading, speed);
            const float appSrcRel = norm((float(aw.dir) + 3.14159265f) - heading);
            drawWindVane(width, trueSrcRel, appSrcRel, awaDeg, windFactor, float(aw.speed),
                         kTrueWind, sea::pointOfSail(awaDeg), windFactor < 0.08f, timeSec,
                         std::atan2(islX + sea::Shore::berthX, islZ + sea::Shore::berthZ) - heading,
                         std::atan2(patrol.x - worldX, patrol.z - worldZ) - heading, !duel.resolved());
        }

        // 3D scene. In build mode: only the pieces placed so far, on calm water,
        // in this tradition's construction order (sailing & combat frozen).
        if (buildMode) {
            const auto shown = yard.display();
            if (walkMode) {
                if (cross && shipyard::hasDeck(shown) && !walker.crossing()) walker.cross();
                walker.update(shown, frameDt, move, steer);
            }
            const bool painting=yard.painting();
            const bool close=painting && yard.closeView;
            const float buildOrbit = shotMode ? shotHead : camera().yaw;
            const float previewTime=painting ? 0 : yardTime;
            const bool planking=yard.planning ? yard.tool==shipyard::Tool::Planks :
                !walkMode && !yard.build.complete() && yard.build.piece(refit.hull,yard.build.placed).type=="plank";
            const sea::Piece* detail=nullptr;
            if (planking && yard.planning && yard.isolate) {
                for (const auto& piece : shown.pieces) if (yard.board.matches(piece)) detail=&piece;
            }
            ship_view::ClothView cloth;
            if (painting) {
                const auto rig=sea::mastLayout(shown);
                cloth.jib=!yard.brushes.flag && yard.brushes.sail==sea::jibIndex;
                const auto& mast=yard.brushes.flag ?
                    *std::max_element(rig.begin(),rig.end(),[](auto a,auto b){return a.height<b.height;}) :
                    cloth.jib ? rig.back() : rig[yard.brushes.sail];
                const auto bp=shipyard::onBlocks(shown,shipyard::buildBlockTop);
                cloth.flag=yard.brushes.flag;
                cloth.flat=yard.flat();
                cloth.panX=yard.brushes.view.panX;
                cloth.panY=yard.brushes.view.panY;
                cloth.z=float((mast.u-0.5)*shown.bounds.length);
                cloth.top=float(bp.heaveY+0.03*shown.bounds.depth+
                                (cloth.flag ? mast.height+ship_mesh::flagHoist : mast.height*0.9));
                cloth.width=cloth.flag ? ship_mesh::flagWidth : float(mast.width);
                cloth.height=cloth.flag ? ship_mesh::flagHeight : float(mast.height*0.76);
                ship_mesh::beginPaint(close?cloth.z:999,cloth.flat,cloth.flag,yard.brushes.sail);
            }
            // Shadow pass: the hull on the stocks casts onto the dock.
            shadow::beginPass(kShadowView, kSunX, kSunY, kSunZ, 0.0f, 0.0f, 34.0f);
            if (!noShadow) {
                ship_mesh::setDepthPass(true);
                const auto bp = shipyard::onBlocks(refit.hull, shipyard::buildBlockTop);
                ship_mesh::render(kShadowView, shown, bp, 0, -0.90f, yard.previewSails(), previewTime, 0, 0, 0);
                if (!close) ship_view::renderGangplank(kShadowView,shown);
                if (walkMode)
                    ship_mesh::renderCharacter(kShadowView, walker.x, walker.y, walker.z, walker.heading, walker.phase);
                ship_mesh::setDepthPass(false);
            }
            float vp[16];
            // Leave room between the plan and the section drawing for both ends of the hull.
            const float fit = showPanel && !hideUI && yard.sideDrawing(width,height)
                ? std::clamp(0.82f*height/(width-755.0f),1.0f,1.45f) : 1.0f;
            ship_view::renderBuildScene(kClearView, shown, waves, previewTime, buildOrbit, width, height,
                                        walkMode, walker.x, walker.y, walker.z, walker.heading, walker.phase,
                                        camera().zoom*(close?1:fit),camera().elevation,vp,!hideUI && yard.grid && !painting,
                                        panelWidth(),yard.previewSails(),
                                        close?&cloth:nullptr,planking?yard.board.side:0,detail);
            if (painting) ship_mesh::endPaint(vp,width,height);
            yard.guides(vp,width,height,!hideUI && (showPanel || !yard.planning));
        } else if (ashore) {
            constexpr float x = sea::Shore::berthX, z = sea::Shore::berthZ;
            auto moored = sea::computeFloatPose(ship,waves,shore.time,x+islandX,z+islandZ,heading,&activeProfile);
            auto drawPortScene = [&](uint16_t view) {
                ship_view::renderTownScene(view,shore.walker,waves,shore.time,width,height,townCamera);
                ship_mesh::render(view,ship,moored,heading,windDir,0,shore.time,x,z);
            };
            shadow::beginPass(kShadowView,kSunX,kSunY,kSunZ,0,0,104);
            if (!noShadow) {
                ship_mesh::setDepthPass(true);
                drawPortScene(kShadowView);
                ship_mesh::setDepthPass(false);
            }
            drawPortScene(kClearView);
        } else {
            // Shadow depth pass: the sun renders the ship(s) into the shadow map
            // (view 0, before the scene) so they cast real shadows on the sea.
            // The map covers the ship at sea, and widens over the town when the
            // island is near, so buildings shadow the streets, each other and
            // themselves (eaves over walls, towers across roofs).
            const bool iso = ship_view::isolating();
            float shCx = 0.0f, shCz = 0.0f, shR = 30.0f; bool shIsland = false;
            ship_view::shadowFrame(islX, islZ, shCx, shCz, shR, shIsland);
            auto drawOtherShips = [&](uint16_t view, bool withIsland) {
                if (!enemyGone)
                    ship_mesh::render(view, enemy, patrol.pose, patrol.heading, windDir,
                                      duel.stage == Stage::Fighting ? 0.75f : 0.0f, timeSec, patrol.x - worldX, patrol.z - worldZ,
                                      float(duel.profile.heelFactor), ship_mesh::Colors::Patrol,!captured);
                if (withIsland)
                    ship_mesh::render(view, yardShip, yardPose, 0.0f, windDir, 0.0f, timeSec,
                                      islX + shipyard::slipA.x, islZ + shipyard::slipA.z);
            };
            shadow::beginPass(kShadowView, kSunX, kSunY, kSunZ, shCx, shCz, shR);
            if (!noShadow) {
                ship_mesh::setDepthPass(true);
                if (!iso) {
                    ship_mesh::render(kShadowView, ship, pose, heading, windDir, sailFullness, timeSec,
                                      0, 0, 0.0f,ship_mesh::Colors::Player,!onDeck,handling.rudder);
                    if (onDeck) {
                        float parent[16];
                        ship_mesh::shipTransform(parent,ship,pose,heading,windDir,sailFullness,timeSec,0,0,0.0f);
                        ship_mesh::renderCharacter(kShadowView,deck.x,deck.y,deck.z,deck.heading,deck.phase,0,parent);
                    }
                    drawOtherShips(kShadowView, shIsland);
                }
                if (shIsland) ship_view::renderIsland(kShadowView, islX, islZ);
                ship_mesh::setDepthPass(false);
            }
            auto view = onDeck ? deckCamera : seaCamera;
            if (!onDeck && !dragging && !view.manual) {
                view.yaw += handling.cameraLag;
                view.zoom *= 1 + 0.21f * handling.speedView;
            }
            if (!onDeck && !dragging && kbFree && keys[SDL_SCANCODE_Q] && !duel.resolved() && !shotMode) {
                view.yaw = std::atan2(patrol.x - worldX, patrol.z - worldZ) - heading;
                view.elevation = std::max(view.elevation, 0.38f);
                view.zoom = std::max(view.zoom, 1.1f);
            }
            ship_view::render(kClearView, ship, waves, pose, timeSec, heading, worldX, worldZ, windDir, sailFullness,
                              width, height, 0.0f, islandX, islandZ, kLandCutRadius, wakes, view,
                              onDeck ? &deck : nullptr, handling.rudder);
            if (!iso) drawOtherShips(kClearView, true);
            if (!iso) for (const auto& p : duel.shots) {
                const float x = float(p.x) - worldX, z = float(p.z) - worldZ;
                if (p.chain) {
                    for (float side : {-1.0f,1.0f})
                        ship_view::renderTracer(kClearView,x+side*float(p.vz)*0.006f,float(p.y),z-side*float(p.vx)*0.006f,
                                                0.31f,0.49f,0.92f,1.0f);
                } else ship_view::renderTracer(kClearView,x,float(p.y),z,0.35f);
            }
            if (!iso) for (const auto& keg : duel.kegs) {
                const float y = float(sea::sampleWater(waves,keg.x,keg.z,timeSec).height);
                ship_view::renderTracer(kClearView,keg.x-worldX,y+0.12f,keg.z-worldZ,0.7f,0.54f,0.19f,0.05f);
                ship_view::renderTracer(kClearView,keg.x-worldX,y+0.53f,keg.z-worldZ,0.24f,1,0.8f,0.15f);
            }
            if (!iso && duel.flash > 0) {
                const float t = 1-duel.flash/0.45f;
                for (int i=0; i<24; ++i) {
                    const float r = (i%6 + 1)*t;
                    ship_view::renderTracer(kClearView,duel.blastX-worldX+r*std::sin(i*2.4f), r*(1.45f-t),
                        duel.blastZ-worldZ+r*std::cos(i*2.4f),1.4f*(1-t),1,0.38f+0.44f*t,0.12f);
                }
            }
            if (!iso) for (const auto& p : duel.incoming)
                ship_view::renderTracer(kClearView, float(p.x) - worldX, float(p.y), float(p.z) - worldZ, 0.35f, 1.0f, 0.25f, 0.2f);
            // The island, the safe-zone buoy ring, and a half-built hull on the slipway.
            ship_view::renderIsland(kClearView, islX, islZ);
            const int kBuoys = iso ? 0 : 36;
            for (int i = 0; i < kBuoys; ++i) {
                const float a = 6.2831853f * i / kBuoys;
                const float bxo = islandX + kSafeRadius * std::cos(a) - worldX;
                const float bzo = islandZ + kSafeRadius * std::sin(a) - worldZ;
                const float byo = float(sea::sampleWater(waves, worldX + bxo, worldZ + bzo, timeSec).height) + 0.12f;
                ship_view::renderTracer(kClearView, bxo, byo, bzo, 0.6f, 0.86f, 0.42f, 0.12f); // weathered nav-buoy orange
                ship_mesh::renderBoxSized(kClearView, bxo, byo + 0.41f, bzo, 0.24f, 0.30f, 0.24f, 0.98f, 0.91f, 0.75f, 0);
            }
        }
        // Include the last stroke or fitted piece, even on a window close
        // with the shipwright hidden. Never discard a failed save silently.
        if (interactive && buildMode) {
            constexpr const char* warning="Could not save the editor draft";
            yard.drafts.tick(yard,saveOnBlur);
            if (!running) {
                running=true;
                action=YardAction::Quit;
            }
            if (action!=YardAction::Stay && !yard.drafts.flush(yard)) {
                pendingExit=action;
                action=YardAction::Stay;
                ImGui::OpenPopup(warning);
            }
            if (pendingExit!=YardAction::Stay &&
                ImGui::BeginPopupModal(warning,nullptr,ImGuiWindowFlags_AlwaysAutoResize)) {
                ImGui::TextUnformatted("Your last edits may be lost.");
                ImGui::PushTextWrapPos(ImGui::GetCursorPosX()+490);
                ImGui::TextWrapped("%s",yard.drafts.errorHint());
                ImGui::PopTextWrapPos();
                if (ImGui::Button("Keep editing")) {
                    showPanel=true;
                    pendingExit=YardAction::Stay;
                }
                ImGui::SameLine();
                if (ImGui::Button("Retry") && yard.drafts.flush(yard)) action=pendingExit;
                ImGui::SameLine();
                if (ImGui::Button(pendingExit==YardAction::Quit ? "Quit without saving" : "Continue without saving"))
                    action=pendingExit;
                if (action!=YardAction::Stay || pendingExit==YardAction::Stay) {
                    pendingExit=YardAction::Stay;
                    ImGui::CloseCurrentPopup();
                }
                ImGui::EndPopup();
            }
        }
        if (action==YardAction::Quit) running=false;
        else if (action!=YardAction::Stay) {
            if (action==YardAction::ApplyPaint) cfg.paint=ship.paint=refit.shape.paint;
            leaveYard(action==YardAction::Launch);
        }
        imgui_bgfx::endFrame(kImGuiView);

        // Queue the screenshot a few frames before exit so bgfx has frames to deliver it.
        if (shotMode && !shotRequested && frame >= shotAt) {
            bgfx::requestScreenShot(BGFX_INVALID_HANDLE, shotPath.c_str());
            shotRequested = true;
        }
        bgfx::frame();

        ++frame;
        if (maxFrames >= 0 && frame >= maxFrames) running = false;
    }

    shadow::shutdown();
    ship_view::shutdown();
    imgui_bgfx::shutdown();
    bgfx::shutdown();
    SDL_DestroyWindow(window);
    SDL_Quit();
    if (shotMode && !shot::saved()) {
        std::fprintf(stderr, "No screenshot saved to %s\n", shotPath.c_str());
        return 2;
    }
    std::printf("clean exit after %d frames\n", frame);
    return 0;
}
