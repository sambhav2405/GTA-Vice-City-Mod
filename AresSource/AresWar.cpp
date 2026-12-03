// AresWar.asi - Vice City jaisa "military response" (EXPERIMENTAL, apna likha code).
//   Jab wanted level TriggerLevel (default 5 star) par pahunche, kuch second baad police gaadiyan, military jeep,
//   tank (Rhino) aur fighter jets tumhe rokne aate rehte hain (squad har kuch second me, max units tak).
//   Ctrl+F5 = test ke liye turant ek squad bula lo. Settings: AresWar.ini (2 second me reload nahi, game restart par).
// Crash guard: agar squad spawn hote hi game crash ho jaye, agli baar ye mod apne aap band ho jata hai
// (AresWar.disabled file banti hai). Dobara chalu karna ho to wo file delete kar do.
#include <windows.h>
#include <cstdio>
#include <cstdarg>
#include <cmath>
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

static char gLog[MAX_PATH], gIni[MAX_PATH], gPending[MAX_PATH], gDisabled[MAX_PATH];
static void Log(const char* fmt, ...) {
    FILE* f = nullptr; if (fopen_s(&f, gLog, "a") || !f) return;
    va_list a; va_start(a, fmt); vfprintf(f, fmt, a); va_end(a); fputc('\n', f); fclose(f);
}
static void Notify(const char* msg) {
    UI::_SET_NOTIFICATION_TEXT_ENTRY((char*)"STRING"); UI::_ADD_TEXT_COMPONENT_STRING((char*)msg); UI::_DRAW_NOTIFICATION(false, false);
}
static bool Exists(const char* p) { return GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES; }
static Hash H(const char* s) { return GAMEPLAY::GET_HASH_KEY((char*)s); }

// ---- settings (AresWar.ini)
static int cfgTrigger = 5, cfgFirstDelay = 6, cfgSquadEvery = 16, cfgMaxUnits = 10, cfgJets = 1, cfgTanks = 3, cfgSixAfter = 45;
static bool gSix = false, gJetsOn = true; static int cfgEnabled = 1;
static void LoadCfg() {
    cfgEnabled    = GetPrivateProfileIntA("War", "Enabled", 1, gIni);
    cfgTrigger    = GetPrivateProfileIntA("War", "TriggerLevel", 5, gIni);
    cfgFirstDelay = GetPrivateProfileIntA("War", "FirstDelaySec", 6, gIni);
    cfgSquadEvery = GetPrivateProfileIntA("War", "SquadEverySec", 16, gIni);
    cfgMaxUnits   = GetPrivateProfileIntA("War", "MaxUnits", 10, gIni);
    cfgJets       = GetPrivateProfileIntA("War", "Jets", 1, gIni);
    cfgTanks      = GetPrivateProfileIntA("War", "Tanks", 3, gIni);
    cfgSixAfter   = GetPrivateProfileIntA("War", "SixStarAfterSec", 45, gIni);
    if (cfgMaxUnits > 12) cfgMaxUnits = 12; if (cfgMaxUnits < 1) cfgMaxUnits = 1; if (cfgTanks > 6) cfgTanks = 6;
}

static bool LoadModel(Hash h) {
    if (!STREAMING::IS_MODEL_IN_CDIMAGE(h)) return false;
    STREAMING::REQUEST_MODEL(h);
    for (int i = 0; i < 150 && !STREAMING::HAS_MODEL_LOADED(h); i++) { STREAMING::REQUEST_MODEL(h); WAIT(10); }
    return STREAMING::HAS_MODEL_LOADED(h) != 0;
}

enum Kind { K_CAR, K_TANK, K_JET };
struct Unit { Vehicle veh = 0; Ped ped = 0, ped2 = 0; Kind kind = K_CAR; DWORD born = 0; };
static Unit gU[12]; static int gN = 0;
static Hash gArmy = 0;

static void Arm(Ped p, bool rifle) {
    PED::SET_PED_RELATIONSHIP_GROUP_HASH(p, gArmy);
    PED::SET_PED_COMBAT_ATTRIBUTES(p, 5, true); PED::SET_PED_COMBAT_ATTRIBUTES(p, 46, true);
    PED::SET_PED_ACCURACY(p, 35); PED::SET_PED_KEEP_TASK(p, true);
    if (rifle) WEAPON::GIVE_WEAPON_TO_PED(p, H("WEAPON_CARBINERIFLE"), 400, false, true);
}
static void EnsureGroup() {
    if (gArmy) return;
    PED::ADD_RELATIONSHIP_GROUP((char*)"ARESARMY", &gArmy);
    Hash pg = H("PLAYER");
    PED::SET_RELATIONSHIP_BETWEEN_GROUPS(5, gArmy, pg); PED::SET_RELATIONSHIP_BETWEEN_GROUPS(5, pg, gArmy);   // 5 = hate
}
static int EffMax() { int m = cfgMaxUnits + (gSix ? 2 : 0); return m > 12 ? 12 : m; }   // 6-star mode me thodi zyada gaadiyan
static int Count(Kind k) { int c = 0; for (int i = 0; i < gN; i++) if (gU[i].kind == k) c++; return c; }

// ground vehicle: gaadi + driver (+ passenger). vehicleName/pedName model naam, pedType 6=cop 27=swat 29=army
static bool SpawnGround(const char* vehName, const char* pedName, int pedType, Kind kind, bool passenger, float ang, float dist) {
    if (gN >= EffMax()) return false;
    Hash vh = H(vehName), ph = H(pedName);
    if (!LoadModel(vh) || !LoadModel(ph)) { Log("model missing: %s / %s", vehName, pedName); return false; }
    Ped player = PLAYER::PLAYER_PED_ID();
    Vector3 pp = ENTITY::GET_ENTITY_COORDS(player, true), node;
    float tx = pp.x + cosf(ang) * dist, ty = pp.y + sinf(ang) * dist;
    if (!PATHFIND::GET_CLOSEST_VEHICLE_NODE(tx, ty, pp.z, &node, 1, 3.f, 0.f)) { Log("no road node"); return false; }
    float dx = pp.x - node.x, dy = pp.y - node.y;
    if (dx * dx + dy * dy < 60.f * 60.f) return false;            // bahut paas: skip
    Vehicle v = VEHICLE::CREATE_VEHICLE(vh, node.x, node.y, node.z + 0.8f, -atan2f(dx, dy) * 57.29578f, false, false);
    if (!v) return false;
    Ped d = PED::CREATE_PED_INSIDE_VEHICLE(v, pedType, ph, -1, false, false);
    if (!d) { VEHICLE::DELETE_VEHICLE(&v); return false; }
    Arm(d, false); AI::TASK_VEHICLE_CHASE(d, player); AI::TASK_VEHICLE_SHOOT_AT_PED(d, player, 20.f);
    if (kind == K_CAR) VEHICLE::SET_VEHICLE_SIREN(v, true);
    Unit u; u.veh = v; u.ped = d; u.kind = kind; u.born = GetTickCount();
    if (passenger) {
        Ped p2 = PED::CREATE_PED_INSIDE_VEHICLE(v, pedType, ph, 0, false, false);
        if (p2) { Arm(p2, true); AI::TASK_COMBAT_PED(p2, player, 0, 16); u.ped2 = p2; }
    }
    gU[gN++] = u;
    STREAMING::SET_MODEL_AS_NO_LONGER_NEEDED(vh); STREAMING::SET_MODEL_AS_NO_LONGER_NEEDED(ph);
    Log("spawned %s (%d units)", vehName, gN);
    return true;
}
static bool SpawnJetPair() {
    Hash lazer = H("lazer"), marine = H("s_m_y_marine_01");
    if (!LoadModel(lazer) || !LoadModel(marine)) return false;
    Ped player = PLAYER::PLAYER_PED_ID(); Vector3 pp = ENTITY::GET_ENTITY_COORDS(player, true);
    float ang = (float)(GetTickCount() % 628) / 100.f; int made = 0;
    for (int i = 0; i < 1 && gN < 12; i++) {
        float a = ang + i * 0.5f, dx = cosf(a) * 700.f, dy = sinf(a) * 700.f;
        Vehicle v = VEHICLE::CREATE_VEHICLE(lazer, pp.x + dx, pp.y + dy, pp.z + 250.f + i * 40.f, -atan2f(-dx, -dy) * 57.29578f, false, false);
        if (!v) continue;
        Ped d = PED::CREATE_PED_INSIDE_VEHICLE(v, 29, marine, -1, false, false);
        if (!d) continue;
        Arm(d, false); VEHICLE::SET_VEHICLE_ENGINE_ON(v, true, true, false); VEHICLE::SET_VEHICLE_FORWARD_SPEED(v, 90.f);
        AI::TASK_PLANE_MISSION(d, v, 0, player, 0.f, 0.f, 0.f, 6, 120.f, 0.f, 0.f, 500.f, 80.f);
        Unit u; u.veh = v; u.ped = d; u.kind = K_JET; u.born = GetTickCount(); gU[gN++] = u; made++;
    }
    STREAMING::SET_MODEL_AS_NO_LONGER_NEEDED(lazer); STREAMING::SET_MODEL_AS_NO_LONGER_NEEDED(marine);
    Log("jets: %d", made); return made > 0;
}

static void ReleaseUnit(int i) {
    if (gU[i].ped2) ENTITY::SET_ENTITY_AS_NO_LONGER_NEEDED(&gU[i].ped2);
    if (gU[i].ped) ENTITY::SET_ENTITY_AS_NO_LONGER_NEEDED(&gU[i].ped);
    if (gU[i].veh) ENTITY::SET_ENTITY_AS_NO_LONGER_NEEDED(&gU[i].veh);
    gU[i] = gU[--gN];
}
static void Tidy(bool all) {
    Vector3 pp = ENTITY::GET_ENTITY_COORDS(PLAYER::PLAYER_PED_ID(), true); DWORD now = GetTickCount();
    for (int i = gN - 1; i >= 0; i--) {
        bool drop = all;
        if (!drop && (!ENTITY::DOES_ENTITY_EXIST(gU[i].veh) || (gU[i].ped && ENTITY::IS_ENTITY_DEAD(gU[i].ped)))) drop = true;
        if (!drop) {
            Vector3 c = ENTITY::GET_ENTITY_COORDS(gU[i].veh, true);
            float dx = c.x - pp.x, dy = c.y - pp.y, d2 = dx * dx + dy * dy;
            if (gU[i].kind != K_JET && d2 > 650.f * 650.f) drop = true;              // bahut door reh gaye
            if (gU[i].kind == K_JET && now - gU[i].born > 420000) drop = true;         // jet lagbhag 7 minute tak peecha karta hai
            if (gU[i].kind != K_JET && now - gU[i].born > 300000) drop = true;
        }
        if (drop) ReleaseUnit(i);
    }
}

// ek "squad": rotation me alag-alag cheezein (tank zyada baar)
static int gRound = 0; static DWORD lastJets = 0;
static bool Tank(float ang, float dist) { return SpawnGround("rhino", "s_m_y_marine_01", 29, K_TANK, false, ang, dist); }
static bool SpawnSquad() {
    EnsureGroup();
    float ang = (float)(GetTickCount() % 628) / 100.f; bool any = false;
    int tanksMax = cfgTanks + (gSix ? 1 : 0);
    switch (gRound++ % 5) {
        case 0: any |= SpawnGround("police3", "s_m_y_cop_01", 6, K_CAR, true, ang, 220.f); any |= SpawnGround("police2", "s_m_y_cop_01", 6, K_CAR, true, ang + 0.4f, 260.f); break;
        case 1: any |= SpawnGround("crusader", "s_m_y_marine_01", 29, K_CAR, true, ang, 230.f); any |= SpawnGround("riot", "s_m_y_swat_01", 27, K_CAR, true, ang + 0.5f, 260.f); break;
        case 2: case 4:
            if (tanksMax > Count(K_TANK)) any |= Tank(ang, 200.f);
            if (tanksMax > Count(K_TANK)) any |= Tank(ang + 0.7f, 240.f);
            any |= SpawnGround("fbi2", "s_m_y_swat_01", 27, K_CAR, true, ang + 0.3f, 250.f); break;
        default:
            if (gJetsOn && cfgJets > 0 && Count(K_JET) == 0 && GetTickCount() - lastJets > (gSix ? 60000UL : 90000UL)) { any |= SpawnJetPair(); lastJets = GetTickCount(); }
            any |= SpawnGround("barracks", "s_m_y_marine_01", 29, K_CAR, true, ang, 240.f); break;
    }
    return any;
}

static void DrawSix() {
    UI::SET_TEXT_FONT(7); UI::SET_TEXT_SCALE(0.f, 0.62f); UI::SET_TEXT_COLOUR(255, 40, 40, 255);
    UI::SET_TEXT_JUSTIFICATION(2); UI::SET_TEXT_WRAP(0.f, 0.985f); UI::SET_TEXT_DROPSHADOW(2, 0, 0, 0, 255); UI::SET_TEXT_OUTLINE();
    UI::_SET_TEXT_ENTRY((char*)"STRING"); UI::_ADD_TEXT_COMPONENT_STRING((char*)"6 STAR"); UI::_DRAW_TEXT(0.985f, 0.135f);
}

void ScriptMain() {
    if (Exists(gDisabled)) { Log("AresWar DISABLED (pichli baar crash hua tha). AresWar.disabled delete karo to chalu hoga."); while (true) WAIT(10000); }
    if (Exists(gPending)) {
        FILE* f = nullptr; if (!fopen_s(&f, gDisabled, "w") && f) { fputs("crashed during squad spawn", f); fclose(f); }
        DeleteFileA(gPending); Log("CRASH GUARD: pichla squad crash kar gaya -> AresWar band"); while (true) WAIT(10000);
    }
    LoadCfg(); gJetsOn = cfgJets > 0;
    Log("AresWar started (trigger=%d, first=%ds, every=%ds, max=%d, tanks=%d, six after %ds)", cfgTrigger, cfgFirstDelay, cfgSquadEvery, cfgMaxUnits, cfgTanks, cfgSixAfter);
    DWORD t0 = GetTickCount(); while (GetTickCount() - t0 < 25000) WAIT(500);
    DWORD hotSince = 0, nextSquad = 0, pendingClear = 0, calmSince = 0, lastLogic = 0, lastCfg = 0; bool key = false, keyJ = false, announced = false;
    while (true) {
        DWORD now = GetTickCount();
        bool k = (GetAsyncKeyState(VK_CONTROL) & 0x8000) && (GetAsyncKeyState(VK_F5) & 0x8000);
        bool manual = k && !key && cfgEnabled; key = k;
        bool kj = (GetAsyncKeyState(VK_CONTROL) & 0x8000) && (GetAsyncKeyState(VK_F3) & 0x8000);     // Ctrl+F3: jets on/off
        if (kj && !keyJ) {
            gJetsOn = !gJetsOn;
            if (!gJetsOn) for (int i = gN - 1; i >= 0; i--) if (gU[i].kind == K_JET) ReleaseUnit(i);
            Notify(gJetsOn ? "AresWar: Jets ON" : "AresWar: Jets OFF"); Log("jets %s", gJetsOn ? "ON" : "OFF");
        }
        keyJ = kj;
        // (6 STAR likha hua text hata diya)
        if (now - lastLogic >= 250) {
            lastLogic = now;
            if (now - lastCfg > 3000) { lastCfg = now; bool jOld = gJetsOn; int cj = cfgJets; LoadCfg(); if (cj != cfgJets) gJetsOn = cfgJets > 0; else gJetsOn = jOld; }
            int wl = PLAYER::GET_PLAYER_WANTED_LEVEL(PLAYER::PLAYER_ID());
            if (pendingClear && now >= pendingClear) { pendingClear = 0; DeleteFileA(gPending); }
            bool hot = cfgEnabled && wl >= cfgTrigger;
            if (hot) { calmSince = 0; if (!hotSince) { hotSince = now; nextSquad = now + cfgFirstDelay * 1000UL; } }
            else { hotSince = 0; announced = false; if (gSix) { gSix = false; Log("6 star mode OFF"); } if (!calmSince) calmSince = now; }
            if (hot && !gSix && hotSince && now - hotSince > cfgSixAfter * 1000UL) {
                gSix = true; Notify("~r~Military poori taaqat se aa gayi!"); Log("6 star mode ON");
                nextSquad = now;      // turant ek aur squad
            }
            bool go = (hot && now >= nextSquad) || manual;
            if (go && gN < EffMax()) {
                { FILE* f = nullptr; if (!fopen_s(&f, gPending, "w") && f) { fputs("squad", f); fclose(f); } }
                if (!announced) { Notify("~r~Military aa gayi! Police, tank aur jet tumhe rokne aa rahe hain"); announced = true; }
                bool ok = SpawnSquad();
                if (ok) pendingClear = now + 12000; else DeleteFileA(gPending);
                nextSquad = now + (gSix ? cfgSquadEvery * 600UL : cfgSquadEvery * 1000UL);
            }
            if (gN > 0) Tidy(!cfgEnabled || (!hot && calmSince && now - calmSince > 25000));
        }
        WAIT(0);
    }
}

BOOL APIENTRY DllMain(HMODULE hInst, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        GetModuleFileNameA(hInst, gLog, MAX_PATH); strcpy_s(gIni, gLog); strcpy_s(gPending, gLog); strcpy_s(gDisabled, gLog);
        char* d = strrchr(gLog, '.'); if (d) strcpy_s(d, 5, ".log");
        d = strrchr(gIni, '.'); if (d) strcpy_s(d, 5, ".ini");
        d = strrchr(gPending, '.'); if (d) strcpy_s(d, 9, ".pending");
        d = strrchr(gDisabled, '.'); if (d) strcpy_s(d, 10, ".disabled");
        if (!BindSHV()) return TRUE;
        scriptRegister(hInst, ScriptMain);
    } else if (reason == DLL_PROCESS_DETACH) { if (s_unreg) scriptUnregister(hInst); }
    return TRUE;
}
