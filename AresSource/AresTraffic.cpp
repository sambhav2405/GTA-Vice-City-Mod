// AresTraffic.asi - aam log (traffic) bhi mehngi gaadiyan chalayen: supercar, sports, muscle, luxury aur add-on cars.
//   Tank / military kabhi nahi. Gaadiyan door aur camera se bahar banti hain, aam driver ke saath normal chalti hain.
//   Ctrl+F2 = on/off. Settings: AresTraffic.ini, gaadiyon ki list: AresTraffic.txt
//   Crash guard: jis gaadi ko banate waqt game crash ho, wo agli baar se list se bahar (AresTraffic_blocked.txt).
//   Mission, cutscene ya andar (interior) me ye kuch nahi karta.
#include <windows.h>
#include <cstdio>
#include <cstdarg>
#include <cmath>
#include <vector>
#include <string>
#include <algorithm>
#include "main.h"
#include "natives.h"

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

static char gLog[MAX_PATH], gIni[MAX_PATH], gTxt[MAX_PATH], gPending[MAX_PATH], gBlocked[MAX_PATH];
static void Log(const char* fmt, ...) {
    static int n = 0; if (++n > 600) return;
    FILE* f = nullptr; if (fopen_s(&f, gLog, "a") || !f) return;
    va_list a; va_start(a, fmt); vfprintf(f, fmt, a); va_end(a); fputc('\n', f); fclose(f);
}
static void Notify(const char* msg) {
    UI::_SET_NOTIFICATION_TEXT_ENTRY((char*)"STRING"); UI::_ADD_TEXT_COMPONENT_STRING((char*)msg); UI::_DRAW_NOTIFICATION(false, false);
}
static std::vector<std::string> ReadList(const char* path) {
    std::vector<std::string> v; FILE* f = nullptr;
    if (fopen_s(&f, path, "r") || !f) return v;
    char b[128];
    while (fgets(b, sizeof b, f)) {
        std::string s(b);
        while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ' || s.back() == '\t')) s.pop_back();
        if (s.empty() || s[0] == '#') continue;
        std::transform(s.begin(), s.end(), s.begin(), ::tolower);
        v.push_back(s);
    }
    fclose(f); return v;
}

static int cfgOn = 1, cfgMax = 6, cfgEvery = 5, cfgMin = 80, cfgMaxDist = 170;
static void LoadCfg() {
    cfgOn      = GetPrivateProfileIntA("Traffic", "Enabled", 1, gIni);
    cfgMax     = std::max(1, std::min(10, (int)GetPrivateProfileIntA("Traffic", "MaxCars", 6, gIni)));
    cfgEvery   = std::max(3, (int)GetPrivateProfileIntA("Traffic", "EverySec", 5, gIni));
    cfgMin     = std::max(50, (int)GetPrivateProfileIntA("Traffic", "MinDistance", 80, gIni));
    cfgMaxDist = std::max(cfgMin + 20, (int)GetPrivateProfileIntA("Traffic", "MaxDistance", 170, gIni));
}

struct Car { Vehicle v; Ped d; DWORD born; std::string model; };
static std::vector<Car> gCars;

static void Release(size_t i) {           // gaadi ko game ke hawale: door hone par game khud hata deta hai
    Ped d = gCars[i].d; Vehicle v = gCars[i].v;
    if (d && ENTITY::DOES_ENTITY_EXIST(d)) ENTITY::SET_ENTITY_AS_NO_LONGER_NEEDED(&d);
    if (v && ENTITY::DOES_ENTITY_EXIST(v)) ENTITY::SET_ENTITY_AS_NO_LONGER_NEEDED(&v);
    gCars.erase(gCars.begin() + i);
}
static void ReleaseAll() { while (!gCars.empty()) Release(gCars.size() - 1); }

static bool SpawnOne(const std::vector<std::string>& list) {
    if (list.empty()) return false;
    // aisi gaadi chuno jo abhi sadak par humari taraf se nahi hai
    std::string model;
    for (int t = 0; t < 8; t++) {
        model = list[GAMEPLAY::GET_RANDOM_INT_IN_RANGE(0, (int)list.size()) % list.size()];
        bool dup = false; for (auto& c : gCars) if (c.model == model) dup = true;
        if (!dup) break;
    }
    Hash h = GAMEPLAY::GET_HASH_KEY((char*)model.c_str());
    if (!STREAMING::IS_MODEL_IN_CDIMAGE(h) || !STREAMING::IS_MODEL_A_VEHICLE(h)) return false;

    Ped player = PLAYER::PLAYER_PED_ID();
    Vector3 pp = ENTITY::GET_ENTITY_COORDS(player, true), pos; float head = 0.f; bool found = false;
    for (int t = 0; t < 5 && !found; t++) {
        float a = GAMEPLAY::GET_RANDOM_INT_IN_RANGE(0, 628) / 100.f;
        float d = (float)GAMEPLAY::GET_RANDOM_INT_IN_RANGE(cfgMin, cfgMaxDist);
        if (!PATHFIND::GET_CLOSEST_VEHICLE_NODE_WITH_HEADING(pp.x + cosf(a) * d, pp.y + sinf(a) * d, pp.z, &pos, &head, 1, 3.f, 0)) continue;
        float dx = pos.x - pp.x, dy = pos.y - pp.y;
        if (dx * dx + dy * dy < (float)(cfgMin * cfgMin) * 0.64f) continue;      // bahut paas
        if (CAM::IS_SPHERE_VISIBLE(pos.x, pos.y, pos.z, 4.f)) continue;          // saamne achanak prakat na ho
        if (VEHICLE::GET_CLOSEST_VEHICLE(pos.x, pos.y, pos.z, 7.f, 0, 71)) continue;   // jagah bhari hai
        found = true;
    }
    if (!found) return false;

    STREAMING::REQUEST_MODEL(h);
    for (int i = 0; i < 100 && !STREAMING::HAS_MODEL_LOADED(h); i++) { WAIT(10); STREAMING::REQUEST_MODEL(h); }
    if (!STREAMING::HAS_MODEL_LOADED(h)) return false;

    { FILE* f = nullptr; if (!fopen_s(&f, gPending, "w") && f) { fputs(model.c_str(), f); fclose(f); } }
    Vehicle v = VEHICLE::CREATE_VEHICLE(h, pos.x, pos.y, pos.z + 0.4f, head, false, false);
    STREAMING::SET_MODEL_AS_NO_LONGER_NEEDED(h);
    if (!v) return false;
    VEHICLE::SET_VEHICLE_ON_GROUND_PROPERLY(v);
    Ped d = PED::CREATE_RANDOM_PED_AS_DRIVER(v, true);
    if (!d) { VEHICLE::DELETE_VEHICLE(&v); return false; }
    VEHICLE::SET_VEHICLE_ENGINE_ON(v, true, true, false);
    AI::TASK_VEHICLE_DRIVE_WANDER(d, v, 17.f, 786603);          // 786603 = normal driving: signal, doosri gaadi ka dhyaan
    gCars.push_back({ v, d, GetTickCount(), model });
    Log("traffic: %s (%d on road)", model.c_str(), (int)gCars.size());
    return true;
}

void ScriptMain() {
    {   // crash guard
        auto p = ReadList(gPending);
        if (!p.empty()) {
            FILE* f = nullptr; if (!fopen_s(&f, gBlocked, "a") && f) { fprintf(f, "%s\n", p[0].c_str()); fclose(f); }
            Log("CRASH GUARD: '%s' banate waqt crash -> blocked", p[0].c_str());
        }
        DeleteFileA(gPending);
    }
    LoadCfg();
    Log("AresTraffic started");
    DWORD t0 = GetTickCount(); while (GetTickCount() - t0 < 30000) WAIT(500);

    std::vector<std::string> list; DWORD lastCfg = 0, nextSpawn = 0, pendingClear = 0, lastTick = 0; bool key = false;
    while (true) {
        DWORD now = GetTickCount();
        bool k = (GetAsyncKeyState(VK_CONTROL) & 0x8000) && (GetAsyncKeyState(VK_F2) & 0x8000);
        if (k && !key) {
            cfgOn = !cfgOn; WritePrivateProfileStringA("Traffic", "Enabled", cfgOn ? "1" : "0", gIni);
            Notify(cfgOn ? "Mehngi traffic: ON" : "Mehngi traffic: OFF");
        }
        key = k;
        if (now - lastTick < 400) { WAIT(0); continue; }
        lastTick = now;
        if (pendingClear && now >= pendingClear) { pendingClear = 0; DeleteFileA(gPending); }
        if (!lastCfg || now - lastCfg > 3000) {
            lastCfg = now; LoadCfg();
            auto blocked = ReadList(gBlocked);
            list.clear();
            for (auto& m : ReadList(gTxt)) if (std::find(blocked.begin(), blocked.end(), m) == blocked.end()) list.push_back(m);
        }

        Ped player = PLAYER::PLAYER_PED_ID();
        if (!ENTITY::DOES_ENTITY_EXIST(player) || ENTITY::IS_ENTITY_DEAD(player)) { ReleaseAll(); WAIT(500); continue; }
        Vector3 pp = ENTITY::GET_ENTITY_COORDS(player, true);

        for (int i = (int)gCars.size() - 1; i >= 0; i--) {
            Car& c = gCars[i];
            bool drop = !ENTITY::DOES_ENTITY_EXIST(c.v);
            if (!drop) {
                Vector3 q = ENTITY::GET_ENTITY_COORDS(c.v, true);
                float dx = q.x - pp.x, dy = q.y - pp.y;
                drop = dx * dx + dy * dy > 300.f * 300.f || now - c.born > 240000
                    || PED::IS_PED_IN_VEHICLE(player, c.v, false)                    // player ne le li: ab uski
                    || !ENTITY::DOES_ENTITY_EXIST(c.d) || ENTITY::IS_ENTITY_DEAD(c.d);
            }
            if (drop) Release((size_t)i);
        }

        bool quiet = !cfgOn || GAMEPLAY::GET_MISSION_FLAG() || CUTSCENE::IS_CUTSCENE_PLAYING();
        if (quiet) { ReleaseAll(); WAIT(500); continue; }
        if (INTERIOR::GET_INTERIOR_FROM_ENTITY(player) != 0 || pp.z > 350.f) continue;     // andar ya aasman me: naya mat banao
        if (now >= nextSpawn && (int)gCars.size() < cfgMax) {
            bool ok = SpawnOne(list);
            if (ok) pendingClear = GetTickCount() + 2500; else DeleteFileA(gPending);
            nextSpawn = GetTickCount() + (ok ? cfgEvery * 1000UL : 1500UL);
        }
        WAIT(0);
    }
}

BOOL APIENTRY DllMain(HMODULE hInst, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        GetModuleFileNameA(hInst, gLog, MAX_PATH);
        strcpy_s(gIni, gLog); strcpy_s(gTxt, gLog); strcpy_s(gPending, gLog); strcpy_s(gBlocked, gLog);
        char* d = strrchr(gLog, '.'); if (d) strcpy_s(d, 5, ".log");
        d = strrchr(gIni, '.'); if (d) strcpy_s(d, 5, ".ini");
        d = strrchr(gTxt, '.'); if (d) strcpy_s(d, 5, ".txt");
        d = strrchr(gPending, '.'); if (d) strcpy_s(d, 9, ".pending");
        d = strrchr(gBlocked, '.'); if (d) strcpy_s(d, 13, "_blocked.txt");
        if (!BindSHV()) return TRUE;
        scriptRegister(hInst, ScriptMain);
    } else if (reason == DLL_PROCESS_DETACH) { if (s_unreg) scriptUnregister(hInst); }
    return TRUE;
}
