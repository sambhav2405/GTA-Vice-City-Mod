// AresSpawn.asi - F7 "Ares Menu": categories + settings + crash guard.
//   F7 = menu kholo/band | Up/Down = chuno | Enter = select | Backspace = peeche/band | PageUp/PageDown = tezi se
//   Menu: [Add-on cars (auto)] + AresSpawn.txt ke sections ([Supercars], [Military] ...) + [Settings] (on/off switch).
//   AresSpawn.txt format:  [Section naam]  phir  model|Dikhne wala naam   ya   weapon:WEAPON_X|naam
//   Crash guard: spawn se pehle AresSpawn.pending likhi jati hai; agar spawn hote hi game crash ho jaye, agli baar wo
//   gaadi apne aap "blocked" ([X]) ho jati hai. Blocked par Delete = unblock.
#include <windows.h>
#include <cstdio>
#include <cstdarg>
#include <vector>
#include <string>
#include <algorithm>
#include "main.h"
#include "natives.h"

// ---- ScriptHookV binding via GetProcAddress (no .lib needed)
static void (*s_wait)(DWORD) = nullptr;  static void (*s_reg)(HMODULE, void(*)()) = nullptr;
static void (*s_unreg)(HMODULE) = nullptr; static void (*s_ninit)(UINT64) = nullptr;
static void (*s_npush)(UINT64) = nullptr;  static PUINT64 (*s_ncall)() = nullptr;
void scriptWait(DWORD t) { s_wait(t); }
void scriptRegister(HMODULE m, void(*f)()) { s_reg(m, f); }
void scriptUnregister(HMODULE m) { s_unreg(m); }
void nativeInit(UINT64 h) { s_ninit(h); }
void nativePush64(UINT64 v) { s_npush(v); }
PUINT64 nativeCall() { return s_ncall(); }
static bool BindSHV() {
    HMODULE m = GetModuleHandleA("ScriptHookV.dll"); if (!m) return false;
#define B(v, n) *(FARPROC*)&v = GetProcAddress(m, n); if (!v) return false;
    B(s_wait, "?scriptWait@@YAXK@Z") B(s_reg, "?scriptRegister@@YAXPEAUHINSTANCE__@@P6AXXZ@Z")
    B(s_unreg, "?scriptUnregister@@YAXPEAUHINSTANCE__@@@Z") B(s_ninit, "?nativeInit@@YAX_K@Z")
    B(s_npush, "?nativePush64@@YAX_K@Z") B(s_ncall, "?nativeCall@@YAPEA_KXZ")
    return true;
}

// ---- paths / log
static char gDir[MAX_PATH], gTxt[MAX_PATH], gLog[MAX_PATH], gPending[MAX_PATH], gBlocked[MAX_PATH], gASLog[MAX_PATH];
static char gIniWar[MAX_PATH], gIniHap[MAX_PATH], gIniTraffic[MAX_PATH];
static void Log(const char* fmt, ...) {
    FILE* f = nullptr; if (fopen_s(&f, gLog, "a") || !f) return;
    va_list a; va_start(a, fmt); vfprintf(f, fmt, a); va_end(a); fputc('\n', f); fclose(f);
}
static void Notify(const char* msg) {
    UI::_SET_NOTIFICATION_TEXT_ENTRY((char*)"STRING");
    UI::_ADD_TEXT_COMPONENT_STRING((char*)msg);
    UI::_DRAW_NOTIFICATION(false, false);
}
static bool GameFocused() {
    DWORD pid = 0; GetWindowThreadProcessId(GetForegroundWindow(), &pid); return pid == GetCurrentProcessId();
}

// ---- data
enum ItemType { T_VEHICLE, T_WEAPON, T_TOGGLE, T_ACTION };
struct Item { std::string label, model; ItemType type = T_VEHICLE; bool blocked = false; };
struct Cat { std::string name; std::vector<Item> items; };

static std::vector<std::string> ReadLines(const char* path) {
    std::vector<std::string> v; FILE* f = nullptr;
    if (fopen_s(&f, path, "r") || !f) return v;
    char b[512];
    while (fgets(b, sizeof b, f)) { std::string s(b); while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ')) s.pop_back(); v.push_back(s); }
    fclose(f); return v;
}
static std::vector<std::string> Split2(const std::string& s) {      // split on runs of >=2 spaces
    std::vector<std::string> t; size_t i = 0, n = s.size();
    while (i < n) {
        while (i < n && s[i] == ' ') i++;
        size_t j = i;
        while (j < n && !(s[j] == ' ' && j + 1 < n && s[j + 1] == ' ')) j++;
        std::string x = s.substr(i, j - i); while (!x.empty() && x.back() == ' ') x.pop_back();
        if (!x.empty()) t.push_back(x);
        i = j;
    }
    return t;
}
static std::string Lower(std::string s) { std::transform(s.begin(), s.end(), s.begin(), ::tolower); return s; }

// ini helpers (doosre mods ki settings badalne ke liye)
static int GetIni(const char* file, const char* sec, const char* key, int def) { return GetPrivateProfileIntA(sec, key, def, file); }
static void SetIni(const char* file, const char* sec, const char* key, int v) { char b[16]; sprintf_s(b, "%d", v); WritePrivateProfileStringA(sec, key, b, file); }

static std::vector<std::string> gBlockedList;
static bool IsBlocked(const std::string& m) { return std::find(gBlockedList.begin(), gBlockedList.end(), Lower(m)) != gBlockedList.end(); }

static std::vector<Cat> BuildMenu() {
    std::vector<Cat> menu;
    gBlockedList = ReadLines(gBlocked); for (auto& b : gBlockedList) b = Lower(b);
    // 1) add-on cars: AddonSpawner.log ki aakhri table
    Cat addon; addon.name = "Add-on cars";
    auto L = ReadLines(gASLog); int hdr = -1;
    for (int i = (int)L.size() - 1; i >= 0; i--) if (L[i].find("Model name") != std::string::npos && L[i].find("Display name") != std::string::npos) { hdr = i; break; }
    if (hdr >= 0) for (size_t i = hdr + 1; i < L.size(); i++) {
        size_t p = L[i].find("[ INFO  ] "); if (p == std::string::npos) break;
        std::string row = L[i].substr(p + 10);
        if (row.compare(0, 2, "0x") != 0) break;
        auto t = Split2(row); if (t.size() < 4) continue;
        Item it; it.model = t[3]; it.label = (t.size() >= 5 ? t[4] : t[2]) + "  (" + t[3] + ")"; it.blocked = IsBlocked(it.model);
        addon.items.push_back(it);
    }
    if (!addon.items.empty()) menu.push_back(addon);
    // 2) AresSpawn.txt sections
    Cat* cur = nullptr;
    for (auto& s : ReadLines(gTxt)) {
        if (s.empty() || s[0] == '#') continue;
        if (s[0] == '[' && s.back() == ']') { Cat c; c.name = s.substr(1, s.size() - 2); menu.push_back(c); cur = &menu.back(); continue; }
        if (!cur) { Cat c; c.name = "Extra"; menu.push_back(c); cur = &menu.back(); }
        Item it; size_t bar = s.find('|');
        std::string model = bar == std::string::npos ? s : s.substr(0, bar);
        it.label = bar == std::string::npos ? s : s.substr(bar + 1);
        it.model = model; it.type = model.compare(0, 7, "weapon:") == 0 ? T_WEAPON : T_VEHICLE;
        if (model.compare(0, 3, "tp:") == 0 || model == "tpwp") it.type = T_ACTION;      // teleport
        it.blocked = it.type == T_VEHICLE && IsBlocked(model);
        cur->items.push_back(it);
    }
    // 3) settings (labels har baar taza state ke saath)
    Cat st; st.name = "Settings / On-Off";
    auto onoff = [](bool b) { return b ? "ON" : "OFF"; };
    auto tog = [&](const char* label, const char* id) { Item it; it.type = T_TOGGLE; it.model = id; it.label = label; st.items.push_back(it); };
    (void)onoff;
    tog("Vibration (controller)", "vib");
    tog("Engine rumble", "engine");
    tog("Mehngi gaadiyan traffic me", "traffic");
    tog("Military response", "war");
    tog("Fighter jet", "jets");
    tog("Extra fauj mode (45s baad)", "six");
    tog("Car lock-smash (Ctrl+F6)", "none");
    { Item it; it.type = T_ACTION; it.model = "wanted5"; it.label = "5 star wanted abhi"; st.items.push_back(it); }
    { Item it; it.type = T_ACTION; it.model = "wanted0"; it.label = "Wanted level saaf"; st.items.push_back(it); }
    { Item it; it.type = T_ACTION; it.model = "heal"; it.label = "Health + armor poora"; st.items.push_back(it); }
    menu.push_back(st);
    return menu;
}

static bool ToggleState(const std::string& id) {
    if (id == "vib") return GetIni(gIniHap, "General", "Enabled", 1) != 0;
    if (id == "engine") return GetIni(gIniHap, "Gain", "Engine", 100) > 0;
    if (id == "traffic") return GetIni(gIniTraffic, "Traffic", "Enabled", 1) != 0;
    if (id == "war") return GetIni(gIniWar, "War", "Enabled", 1) != 0;
    if (id == "jets") return GetIni(gIniWar, "War", "Jets", 1) != 0;
    if (id == "six") return GetIni(gIniWar, "War", "SixStarAfterSec", 45) < 1000;
    return true;
}
static void ToggleFlip(const std::string& id) {
    if (id == "vib") SetIni(gIniHap, "General", "Enabled", ToggleState(id) ? 0 : 1);
    else if (id == "engine") SetIni(gIniHap, "Gain", "Engine", ToggleState(id) ? 0 : 45);
    else if (id == "traffic") SetIni(gIniTraffic, "Traffic", "Enabled", ToggleState(id) ? 0 : 1);
    else if (id == "war") SetIni(gIniWar, "War", "Enabled", ToggleState(id) ? 0 : 1);
    else if (id == "jets") SetIni(gIniWar, "War", "Jets", ToggleState(id) ? 0 : 1);
    else if (id == "six") SetIni(gIniWar, "War", "SixStarAfterSec", ToggleState(id) ? 99999 : 45);
}

// ---- spawn with crash guard
static DWORD gPendingClearAt = 0;
static bool Spawn(const Item& c) {
    const std::string& n = c.model;
    if (c.type == T_WEAPON) {
        Hash wh = GAMEPLAY::GET_HASH_KEY((char*)n.c_str() + 7);
        WEAPON::GIVE_WEAPON_TO_PED(PLAYER::PLAYER_PED_ID(), wh, 60, false, true);
        Log("%s: weapon given", n.c_str()); return true;
    }
    Hash h = GAMEPLAY::GET_HASH_KEY((char*)n.c_str());
    if (!STREAMING::IS_MODEL_IN_CDIMAGE(h) || !STREAMING::IS_MODEL_A_VEHICLE(h)) { Log("%s: not in game", n.c_str()); return false; }
    { FILE* f = nullptr; if (!fopen_s(&f, gPending, "w") && f) { fputs(n.c_str(), f); fclose(f); } }   // crash guard marker
    Log("trying %s", n.c_str());
    STREAMING::REQUEST_MODEL(h);
    for (int i = 0; i < 300 && !STREAMING::HAS_MODEL_LOADED(h); i++) { STREAMING::REQUEST_MODEL(h); WAIT(10); }
    if (!STREAMING::HAS_MODEL_LOADED(h)) { Log("%s: failed to stream", n.c_str()); DeleteFileA(gPending); return false; }
    Ped ped = PLAYER::PLAYER_PED_ID();
    Vector3 p = ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(ped, 0.f, 6.f, 0.5f);
    Vehicle v = VEHICLE::CREATE_VEHICLE(h, p.x, p.y, p.z, ENTITY::GET_ENTITY_HEADING(ped), false, false);
    if (!v) { Log("%s: CREATE_VEHICLE failed", n.c_str()); STREAMING::SET_MODEL_AS_NO_LONGER_NEEDED(h); DeleteFileA(gPending); return false; }
    VEHICLE::SET_VEHICLE_ON_GROUND_PROPERLY(v);
    PED::SET_PED_INTO_VEHICLE(ped, v, -1);
    STREAMING::SET_MODEL_AS_NO_LONGER_NEEDED(h);
    ENTITY::SET_ENTITY_AS_NO_LONGER_NEEDED(&v);
    gPendingClearAt = GetTickCount() + 10000;        // 10 s crash-free => marker hat jata hai
    Log("%s: spawned OK (guard 10s)", n.c_str());
    return true;
}
// teleport: zamin dhoondh kar (map ki collision load hone ka intezaar), nahi mili to fallback z par
static void TeleportTo(float x, float y, float zFallback) {
    Ped ped = PLAYER::PLAYER_PED_ID();
    Entity e = PED::IS_PED_IN_ANY_VEHICLE(ped, false) ? (Entity)PED::GET_VEHICLE_PED_IS_IN(ped, false) : (Entity)ped;
    ENTITY::FREEZE_ENTITY_POSITION(e, true);
    ENTITY::SET_ENTITY_COORDS(e, x, y, zFallback + 150.f, false, false, false, true);
    float g = 0.f, target = zFallback; bool found = false;
    for (int i = 0; i < 60 && !found; i++) {
        STREAMING::REQUEST_COLLISION_AT_COORD(x, y, zFallback);
        if (GAMEPLAY::GET_GROUND_Z_FOR_3D_COORD(x, y, 1000.f, &g, 0)) { found = true; target = g + 0.8f; }
        WAIT(50);
    }
    ENTITY::SET_ENTITY_COORDS(e, x, y, target, false, false, false, true);
    ENTITY::FREEZE_ENTITY_POSITION(e, false);
    Log("teleport %.1f %.1f %.1f (ground %s)", x, y, target, found ? "found" : "NOT found");
}
static void DoAction(const std::string& id) {
    Player pl = PLAYER::PLAYER_ID(); Ped ped = PLAYER::PLAYER_PED_ID();
    if (id.compare(0, 3, "tp:") == 0) { float x = 0, y = 0, z = 100; sscanf_s(id.c_str() + 3, "%f,%f,%f", &x, &y, &z); TeleportTo(x, y, z); return; }
    if (id == "tpwp") {
        if (!UI::IS_WAYPOINT_ACTIVE()) { Notify("Pehle map par waypoint lagao"); return; }
        Blip b = UI::GET_FIRST_BLIP_INFO_ID(8);
        if (!b) { Notify("Waypoint nahi mila"); return; }
        Vector3 c = UI::GET_BLIP_INFO_ID_COORD(b); TeleportTo(c.x, c.y, 100.f); return;
    }
    if (id == "wanted5") { PLAYER::SET_PLAYER_WANTED_LEVEL(pl, 5, false); PLAYER::SET_PLAYER_WANTED_LEVEL_NOW(pl, false); }
    else if (id == "wanted0") { PLAYER::SET_PLAYER_WANTED_LEVEL(pl, 0, false); PLAYER::SET_PLAYER_WANTED_LEVEL_NOW(pl, false); }
    else if (id == "heal") { ENTITY::SET_ENTITY_HEALTH(ped, ENTITY::GET_ENTITY_MAX_HEALTH(ped)); PED::ADD_ARMOUR_TO_PED(ped, 100); }
}

// ---- drawing
static void Txt(float x, float y, const char* s, float sc, int r, int g, int b, bool centre = false) {
    UI::SET_TEXT_FONT(0); UI::SET_TEXT_SCALE(0.f, sc); UI::SET_TEXT_COLOUR(r, g, b, 255);
    UI::SET_TEXT_CENTRE(centre); UI::SET_TEXT_DROPSHADOW(1, 0, 0, 0, 200);
    UI::_SET_TEXT_ENTRY((char*)"STRING"); UI::_ADD_TEXT_COMPONENT_STRING((char*)s); UI::_DRAW_TEXT(x, y);
}
static bool Edge(int vk, bool* st) { bool d = (GetAsyncKeyState(vk) & 0x8000) != 0; bool e = d && !*st; *st = d; return e; }

void ScriptMain() {
    {   // crash guard: pichli baar spawn ke dauraan crash hua tha?
        auto p = ReadLines(gPending);
        if (!p.empty() && !p[0].empty()) {
            FILE* f = nullptr; if (!fopen_s(&f, gBlocked, "a") && f) { fprintf(f, "%s\n", p[0].c_str()); fclose(f); }
            Log("CRASH GUARD: previous spawn of '%s' crashed -> blocked", p[0].c_str());
        }
        DeleteFileA(gPending);
    }
    Log("AresSpawn started");
    DWORD t0 = GetTickCount();
    while (GetTickCount() - t0 < 20000 || !ENTITY::DOES_ENTITY_EXIST(PLAYER::PLAYER_PED_ID())) WAIT(500);
    auto menu = BuildMenu();
    for (auto& c : menu) Log("menu: %s (%d items)", c.name.c_str(), (int)c.items.size());

    bool open = false; int level = 0; int selC = 0, topC = 0, selI = 0, topI = 0;      // level 0 = categories, 1 = items
    bool kF7 = false, kUp = false, kDn = false, kEn = false, kBk = false, kDel = false, kPU = false, kPD = false;
    DWORD msgUntil = 0; char msg[160] = "";
    while (true) {
        DWORD now = GetTickCount();
        if (gPendingClearAt && now >= gPendingClearAt) { gPendingClearAt = 0; DeleteFileA(gPending); Log("guard cleared"); }
        bool foc = GameFocused();
        if (foc && Edge(VK_F7, &kF7) && !(GetAsyncKeyState(VK_CONTROL) & 0x8000)) {
            open = !open; if (open) { menu = BuildMenu(); level = 0; if (selC >= (int)menu.size()) selC = 0; }
        }
        if (open && foc) {
            CONTROLS::DISABLE_ALL_CONTROL_ACTIONS(0);
            int nC = (int)menu.size();
            Cat* cat = (level == 1 && selC < nC) ? &menu[selC] : nullptr;
            int n = level == 0 ? nC : (cat ? (int)cat->items.size() : 0);
            int& sel = level == 0 ? selC : selI; int& top = level == 0 ? topC : topI;
            if (Edge(VK_UP, &kUp) && n) sel = (sel + n - 1) % n;
            if (Edge(VK_DOWN, &kDn) && n) sel = (sel + 1) % n;
            if (Edge(VK_PRIOR, &kPU) && n) sel = std::max(0, sel - 8);
            if (Edge(VK_NEXT, &kPD) && n) sel = std::min(n - 1, sel + 8);
            if (Edge(VK_BACK, &kBk)) { if (level == 1) level = 0; else open = false; }
            if (Edge(VK_DELETE, &kDel) && level == 1 && cat && n && cat->items[selI].blocked) {
                auto all = ReadLines(gBlocked); FILE* f = nullptr;
                if (!fopen_s(&f, gBlocked, "w") && f) { for (auto& s : all) if (Lower(s) != Lower(cat->items[selI].model)) fprintf(f, "%s\n", s.c_str()); fclose(f); }
                cat->items[selI].blocked = false; strcpy_s(msg, "unblocked"); msgUntil = now + 2000;
            }
            if (Edge(VK_RETURN, &kEn) && n) {
                if (level == 0) { level = 1; selI = 0; topI = 0; }
                else if (cat) {
                    Item& it = cat->items[selI];
                    if (it.type == T_TOGGLE) { ToggleFlip(it.model); strcpy_s(msg, "badal diya (2-3 second me lagu)"); msgUntil = now + 2500; }
                    else if (it.type == T_ACTION) { bool tp = it.model.compare(0, 2, "tp") == 0; if (tp) open = false; DoAction(it.model); strcpy_s(msg, "ho gaya"); msgUntil = now + 2000; }
                    else if (it.blocked) { strcpy_s(msg, "Ye gaadi pehle crash kar chuki hai (Delete = unblock)"); msgUntil = now + 3000; }
                    else { open = false; bool ok = Spawn(it);
                           sprintf_s(msg, ok ? "%s: ho gaya" : "%s: nahi hui (AresSpawn.log)", it.label.c_str()); Notify(msg); msgUntil = 0; }
                }
            }
            // ---- state dobara nikalo (Enter/Backspace se level badal chuka ho sakta hai; purana pointer null tha -> crash)
            nC = (int)menu.size();
            cat = (level == 1 && selC >= 0 && selC < nC) ? &menu[selC] : nullptr;
            if (level == 1 && !cat) level = 0;
            n = level == 0 ? nC : (int)cat->items.size();
            int& sl = level == 0 ? selC : selI; int& tp = level == 0 ? topC : topI;
            if (sl >= n) sl = n > 0 ? n - 1 : 0;
            if (sl < 0) sl = 0;
            if (sl < tp) tp = sl; if (sl >= tp + 10) tp = sl - 9;
            if (tp < 0) tp = 0;
            // ---- panel
            GRAPHICS::DRAW_RECT(0.16f, 0.31f, 0.29f, 0.54f, 10, 10, 18, 220);
            GRAPHICS::DRAW_RECT(0.16f, 0.065f, 0.29f, 0.04f, 200, 40, 40, 235);
            std::string title = level == 0 ? std::string("ARES MENU  (F7)") : "ARES  >  " + (cat ? cat->name : std::string(""));
            Txt(0.16f, 0.048f, title.c_str(), 0.40f, 255, 255, 255, true);
            if (n == 0) Txt(0.03f, 0.10f, level == 0 ? "Menu khali hai" : "Is category me kuch nahi", 0.38f, 255, 200, 200);
            for (int i = tp; i < std::min(n, tp + 10); i++) {
                float y = 0.095f + (i - tp) * 0.042f;
                if (i == sl) GRAPHICS::DRAW_RECT(0.16f, y + 0.017f, 0.28f, 0.036f, 60, 90, 160, 200);
                char line[200]; int r = 255, g = 255, b = 255;
                if (level == 0 || !cat) sprintf_s(line, "%s   [%d]", menu[i].name.c_str(), (int)menu[i].items.size());
                else { Item& it = cat->items[i];
                    if (it.type == T_TOGGLE) { bool on = ToggleState(it.model); sprintf_s(line, "%s :  %s", it.label.c_str(), on ? "ON" : "OFF"); if (!on) { r = 255; g = 130; b = 130; } else { r = 140; g = 255; b = 140; } }
                    else if (it.blocked) { sprintf_s(line, "[X] %s", it.label.c_str()); r = 255; g = 120; b = 120; }
                    else sprintf_s(line, "%s", it.label.c_str()); }
                Txt(0.03f, y, line, 0.37f, r, g, b);
            }
            char foot[100]; sprintf_s(foot, "%d/%d   Enter = chuno   Backspace = peeche", n ? sl + 1 : 0, n);
            Txt(0.03f, 0.535f, foot, 0.31f, 170, 180, 200);
            if (now < msgUntil) Txt(0.03f, 0.565f, msg, 0.34f, 255, 220, 120);
        } else {
            kUp = (GetAsyncKeyState(VK_UP) & 0x8000) != 0; kDn = (GetAsyncKeyState(VK_DOWN) & 0x8000) != 0;
            kEn = (GetAsyncKeyState(VK_RETURN) & 0x8000) != 0; kBk = (GetAsyncKeyState(VK_BACK) & 0x8000) != 0;
            kDel = (GetAsyncKeyState(VK_DELETE) & 0x8000) != 0; kPU = (GetAsyncKeyState(VK_PRIOR) & 0x8000) != 0;
            kPD = (GetAsyncKeyState(VK_NEXT) & 0x8000) != 0;
        }
        WAIT(0);
    }
}

BOOL APIENTRY DllMain(HMODULE hInst, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        GetModuleFileNameA(hInst, gTxt, MAX_PATH); strcpy_s(gLog, gTxt); strcpy_s(gPending, gTxt); strcpy_s(gBlocked, gTxt);
        char* d = strrchr(gTxt, '.'); if (d) strcpy_s(d, 5, ".txt");
        d = strrchr(gLog, '.'); if (d) strcpy_s(d, 5, ".log");
        d = strrchr(gPending, '.'); if (d) strcpy_s(d, 9, ".pending");
        d = strrchr(gBlocked, '.'); if (d) strcpy_s(d, 17, "_blocked.txt");
        strcpy_s(gDir, gTxt); char* sl = strrchr(gDir, '\\'); if (sl) *sl = 0;
        sprintf_s(gASLog, "%s\\AddonSpawner\\AddonSpawner.log", gDir);
        sprintf_s(gIniTraffic, "%s\\AresTraffic.ini", gDir); sprintf_s(gIniWar, "%s\\AresWar.ini", gDir); sprintf_s(gIniHap, "%s\\AresHaptics.ini", gDir);
        if (!BindSHV()) return TRUE;
        scriptRegister(hInst, ScriptMain);
    } else if (reason == DLL_PROCESS_DETACH) { if (s_unreg) scriptUnregister(hInst); }
    return TRUE;
}
