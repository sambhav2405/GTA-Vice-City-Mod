// AresHaptics.asi - event-driven rumble for GTA V Enhanced (ScriptHookV)
// Two-motor (XInput) controllers: left = heavy/low freq, right = light/sharp.
// Design goals: tiny CPU cost, never leaves motors stuck, tunable from AresHaptics.ini.
#include <winsock2.h>
#include <windows.h>
#include <cstdarg>
#include <xinput.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include "main.h"
#include "natives.h"


// ---- ScriptHookV binding: resolve exports at runtime (no MSVC .lib needed) ----
static void  (*s_wait)(DWORD) = nullptr;
static void  (*s_reg)(HMODULE, void(*)()) = nullptr;
static void  (*s_unreg)(HMODULE) = nullptr;
static void  (*s_ninit)(UINT64) = nullptr;
static void  (*s_npush)(UINT64) = nullptr;
static PUINT64 (*s_ncall)() = nullptr;
void scriptWait(DWORD t) { s_wait(t); }
void scriptRegister(HMODULE m, void(*f)()) { s_reg(m, f); }
void scriptUnregister(HMODULE m) { s_unreg(m); }
void nativeInit(UINT64 h) { s_ninit(h); }
void nativePush64(UINT64 v) { s_npush(v); }
PUINT64 nativeCall() { return s_ncall(); }
static bool BindSHV() {
    HMODULE m = GetModuleHandleA("ScriptHookV.dll"); if (!m) return false;
#define B(v, n) *(FARPROC*)&v = GetProcAddress(m, n); if (!v) return false;
    B(s_wait,  "?scriptWait@@YAXK@Z")
    B(s_reg,   "?scriptRegister@@YAXPEAUHINSTANCE__@@P6AXXZ@Z")
    B(s_unreg, "?scriptUnregister@@YAXPEAUHINSTANCE__@@@Z")
    B(s_ninit, "?nativeInit@@YAX_K@Z")
    B(s_npush, "?nativePush64@@YAX_K@Z")
    B(s_ncall, "?nativeCall@@YAPEA_KXZ")
    return true;
}

// ------------------------------------------------------------------ config
struct Cfg {
    bool enabled = true;
    float master = 1.0f;
    float engine = 1.0f, weapons = 1.0f, crash = 1.0f, explosion = 1.0f,
          damage = 1.0f, heartbeat = 1.0f, landing = 1.0f, melee = 1.0f, misc = 1.0f, alerts = 1.0f, rough = 1.0f;
    int   minStart = 6000;       // ERM motors don't spin below this; low values are lifted to it
    int   maxOut = 65535;        // hard cap per motor
    int   updateMs = 8;          // min gap between XInputSetState calls (~120 Hz)
    bool  heartbeatInVehicle = true;
    bool  debug = false;         // write every event to AresHaptics.log
    int   udpPort = 0;           // >0: also send "L,R" to 127.0.0.1:port (phone bridge)
} C;

static char gIni[MAX_PATH], gLog[MAX_PATH];
static FILETIME gIniTime = {};

static float F(const char* sec, const char* key, float def) {
    char b[32], d[32]; sprintf_s(d, "%g", def);
    GetPrivateProfileStringA(sec, key, d, b, sizeof b, gIni);
    return (float)atof(b);
}
static void LoadCfg() {
    C.enabled   = F("General", "Enabled", 1) != 0;
    C.master    = F("General", "Master", 100) / 100.f;
    C.minStart  = (int)F("General", "MinStart", 6000);
    C.maxOut    = (int)F("General", "MaxOutput", 65535);
    C.updateMs  = std::max(4, (int)F("General", "UpdateMs", 8));
    C.engine    = F("Gain", "Engine", 100) / 100.f;
    C.weapons   = F("Gain", "Weapons", 100) / 100.f;
    C.crash     = F("Gain", "Crash", 100) / 100.f;
    C.explosion = F("Gain", "Explosion", 100) / 100.f;
    C.damage    = F("Gain", "Damage", 100) / 100.f;
    C.heartbeat = F("Gain", "Heartbeat", 100) / 100.f;
    C.landing   = F("Gain", "Landing", 100) / 100.f;
    C.melee     = F("Gain", "Melee", 100) / 100.f;
    C.misc      = F("Gain", "Misc", 100) / 100.f;
    C.alerts    = F("Gain", "Alerts", 100) / 100.f;
    C.rough     = F("Gain", "Rough", 100) / 100.f;
    C.heartbeatInVehicle = F("Heartbeat", "InVehicle", 1) != 0;
    C.debug   = F("Debug", "Enabled", 0) != 0;
    C.udpPort = (int)F("Debug", "PhonePort", 0);
}
static void Log(const char* fmt, ...) {
    FILE* f = nullptr; if (fopen_s(&f, gLog, "a") || !f) return;
    va_list a; va_start(a, fmt); vfprintf(f, fmt, a); va_end(a); fputc('\n', f); fclose(f);
}

static void DbgLog(const char* fmt, ...) {
    static int n = 0; if (++n > 6000) return;            // cap log size
    char b[200]; va_list a; va_start(a, fmt); vsnprintf(b, sizeof b, fmt, a); va_end(a);
    Log("[%lu] %s", GetTickCount(), b);
}
static SOCKET gSock = INVALID_SOCKET; static sockaddr_in gDst; static DWORD gUdpT = 0; static int gUL = -1, gUR = -1;
static void PhoneSend(int l, int r) {
    if (C.udpPort <= 0) return;
    if (gSock == INVALID_SOCKET) {
        WSADATA w; if (WSAStartup(MAKEWORD(2, 2), &w)) return;
        gSock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP); if (gSock == INVALID_SOCKET) return;
        gDst.sin_family = AF_INET; gDst.sin_port = htons((u_short)C.udpPort); gDst.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    }
    DWORD now = GetTickCount();
    bool changed = abs(l - gUL) > 1500 || abs(r - gUR) > 1500 || ((l | r) == 0) != ((gUL | gUR) == 0);
    if (!changed && now - gUdpT < 200) return;
    if (now - gUdpT < 30 && (l | r) != 0) return;
    char b[24]; int n = sprintf_s(b, "%d,%d", l, r);
    sendto(gSock, b, n, 0, (sockaddr*)&gDst, sizeof gDst);
    gUL = l; gUR = r; gUdpT = now;
}

// ------------------------------------------------------------------ output
// XInput loaded at runtime (same xinput1_4.dll the game already uses)
typedef DWORD (WINAPI *PFN_Set)(DWORD, XINPUT_VIBRATION*);
typedef DWORD (WINAPI *PFN_Get)(DWORD, XINPUT_STATE*);
static PFN_Set pSet = nullptr; static PFN_Get pGet = nullptr;
static bool LoadXInput() {
    if (pSet) return true;
    HMODULE m = GetModuleHandleA("xinput1_4.dll"); if (!m) m = LoadLibraryA("xinput1_4.dll");
    if (!m) return false;
    pSet = (PFN_Set)GetProcAddress(m, "XInputSetState"); pGet = (PFN_Get)GetProcAddress(m, "XInputGetState");
    return pSet && pGet;
}
#define XInputSetState pSet
#define XInputGetState pGet

static int   gPad = -1;
static DWORD gLastScan = 0, gLastSend = 0;
static int   gSentL = 0, gSentR = 0;

static void Send(int l, int r, bool force = false) {
    DWORD now = GetTickCount();
    if (!LoadXInput()) return;
    if (gPad < 0) {
        if (now - gLastScan < 1000) return;      // rescan once a second while no pad
        gLastScan = now;
        for (int i = 0; i < 4; i++) { XINPUT_STATE s; if (XInputGetState(i, &s) == ERROR_SUCCESS) { gPad = i; Log("pad slot %d", i); break; } }
        if (gPad < 0) return;
    }
    bool changed = abs(l - gSentL) > 300 || abs(r - gSentR) > 300;
    bool zeroNow = (l == 0 && r == 0) && (gSentL || gSentR);
    if (!force && !zeroNow) {
        if (now - gLastSend < (DWORD)C.updateMs) return;
        if (!changed && now - gLastSend < 60) return;   // keep-alive every 60 ms
    }
    XINPUT_VIBRATION v; v.wLeftMotorSpeed = (WORD)l; v.wRightMotorSpeed = (WORD)r;
    if (XInputSetState(gPad, &v) == ERROR_DEVICE_NOT_CONNECTED) { gPad = -1; gSentL = gSentR = 0; return; }
    gSentL = l; gSentR = r; gLastSend = now;
}
static void Stop() { if (gSentL || gSentR) Send(0, 0, true); }   // sirf tab zero bhejo jab kuch chal raha ho: mod OFF ho to game ki apni vibration na kate

// ------------------------------------------------------------------ pulses
struct Pulse { float l, r; DWORD start, dur; bool on; };   // start may be in the future (delayed pulse)
static Pulse gP[10];
static void AddPulseT(float l, float r, DWORD ms, float gain, const char* tag, DWORD delay = 0) {
    l *= gain; r *= gain; if (l < 1 && r < 1) return;
    if (C.debug) DbgLog("EVENT %-10s L=%5.0f R=%5.0f %lums", strncmp(tag, "C.", 2) ? "other" : tag + 2, l, r, ms);
    DWORD now = GetTickCount(); int slot = 0; float weakest = 1e9f;
    for (int i = 0; i < 10; i++) {
        float p = gP[i].on ? std::max(gP[i].l, gP[i].r) : -1.f;
        if (p < weakest) { weakest = p; slot = i; }
    }
    gP[slot] = { std::min(l, 65535.f), std::min(r, 65535.f), now + delay, ms, true };
}
#define AddPulse(l, r, ms, g) AddPulseT((l), (r), (ms), (g), #g)
static void MixPulses(DWORD now, float& L, float& R) {
    for (auto& p : gP) {
        if (!p.on) continue;
        if (now < p.start) continue;                  // delayed pulse not started yet
        DWORD age = now - p.start;
        if (age >= p.dur) { p.on = false; continue; }
        float k = 1.f - (float)age / p.dur;           // linear decay -> punchy "kick"
        k = 0.35f + 0.65f * k;                        // but keep body for the first moments
        if (age < 12) k = 1.f;
        L = std::max(L, p.l * k); R = std::max(R, p.r * k);
    }
}

// ------------------------------------------------------------------ helpers
static bool GameFocused() {
    DWORD pid = 0; GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    return pid == GetCurrentProcessId();
}
static float Clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }

// weapon group hashes
enum : unsigned { G_MELEE = 3566412244u, G_PISTOL = 416676503u, G_SMG = 3337201093u, G_RIFLE = 970310034u,
                  G_MG = 1159398588u, G_SHOTGUN = 860033945u, G_SNIPER = 3082541095u, G_HEAVY = 2725924767u,
                  G_THROWN = 1548507267u, G_UNARMED = 2685387236u };

// ------------------------------------------------------------------ main loop
static int   gGear = 0;
static float gRpm = 0.2f;
static float gSpdHist[16]; static DWORD gSpdT[16]; static int gSpdI = 0;
static float gPrevVehHealth = -1, gPrevPedHealth = -1, gPrevVz = 0;
static DWORD gLastCrash = 0, gLastShot = 0, gLastExpl = 0, gLastExplPoll = 0, gLastLand = 0;
static DWORD gNextBeat = 0, gBeat2 = 0, gLastFocus = 0; static bool gFocus = true;
static Vehicle gPrevVeh = 0;
static DWORD gTestDub = 0;
static bool gWasEng = false;
static bool gStarted = false; static int gLastIniEn = -1;   // pehli baar ini padhne ke baad hotkey wala ON/OFF ini se override na ho

static const float kGearTop[7] = { 0, 9.f, 17.f, 26.f, 36.f, 47.f, 90.f };   // m/s upper bound of each gear (generic car)

void ScriptMain() {
    LoadCfg();
    Log("AresHaptics started");
    DWORD lastCfgCheck = 0;
    while (true) {
        DWORD now = GetTickCount();

        // hot-reload ini + toggle (Ctrl+F10)
        if (now - lastCfgCheck > 2000) {
            lastCfgCheck = now;
            WIN32_FILE_ATTRIBUTE_DATA d;
            if (GetFileAttributesExA(gIni, GetFileExInfoStandard, &d) && CompareFileTime(&d.ftLastWriteTime, &gIniTime)) {
                gIniTime = d.ftLastWriteTime; { bool keep = C.enabled; LoadCfg(); int ini = C.enabled ? 1 : 0; if (gStarted && ini == gLastIniEn) C.enabled = keep; gLastIniEn = ini; if (!C.enabled) Stop(); } gStarted = true; Log("ini reloaded");
            }
            gFocus = GameFocused();
        }
        static bool keyDown = false;
        bool k = (GetAsyncKeyState(VK_CONTROL) & 0x8000) && (GetAsyncKeyState(VK_F10) & 0x8000);
        if (k && !keyDown) { C.enabled = !C.enabled; Log("mod %s", C.enabled ? "ON" : "OFF"); WritePrivateProfileStringA("General", "Enabled", C.enabled ? "1" : "0", gIni); gLastIniEn = C.enabled ? 1 : 0; if (!C.enabled) Stop(); else AddPulse(0, 30000, 80, 1.f);
            UI::_SET_NOTIFICATION_TEXT_ENTRY((char*)"STRING"); UI::_ADD_TEXT_COMPONENT_STRING((char*)(C.enabled ? "AresHaptics: ON (game vibration OFF rakho)" : "AresHaptics: OFF (game ki apni vibration)")); UI::_DRAW_NOTIFICATION(false, false); }
        keyDown = k;
        {   // Ctrl+F9: har dabane par agla test jhatka (gun, shotgun, crash, explosion, heartbeat, engine)
            static bool k9 = false; static int ti = 0;
            bool kk = (GetAsyncKeyState(VK_CONTROL) & 0x8000) && (GetAsyncKeyState(VK_F9) & 0x8000);
            if (kk && !k9) {
                switch (ti++ % 6) {
                    case 0: AddPulse(8000, 27000, 55, 1.f); break;
                    case 1: AddPulse(58000, 50000, 160, 1.f); break;
                    case 2: AddPulse(65535, 49000, 350, 1.f); break;
                    case 3: AddPulse(65535, 52000, 700, 1.f); break;
                    case 4: AddPulse(40000, 0, 90, 1.f); gTestDub = now + 170; break;
                    default: AddPulse(25000, 8000, 1500, 1.f); break;
                }
            }
            k9 = kk;
        }

        Ped ped = PLAYER::PLAYER_PED_ID();
        bool paused = UI::IS_PAUSE_MENU_ACTIVE() || DLC2::GET_IS_LOADING_SCREEN_ACTIVE();
        bool alive = ENTITY::DOES_ENTITY_EXIST(ped) && !ENTITY::IS_ENTITY_DEAD(ped);

        if (!C.enabled || !gFocus || paused || !alive) {
            for (auto& p : gP) p.on = false;
            gPrevVehHealth = gPrevPedHealth = -1;
            Stop(); PhoneSend(0, 0); WAIT(paused || !gFocus ? 100 : 0); continue;
        }

        float cL = 0, cR = 0;   // continuous layers
        bool inVeh = PED::IS_PED_IN_ANY_VEHICLE(ped, false);
        Vehicle veh = inVeh ? PED::GET_VEHICLE_PED_IS_IN(ped, false) : 0;
        Entity body = inVeh ? (Entity)veh : (Entity)ped;
        if (veh != gPrevVeh) { gPrevVeh = veh; gPrevVehHealth = -1; gGear = 0; gSpdI = 0; memset(gSpdT, 0, sizeof gSpdT); }

        Vector3 vel = ENTITY::GET_ENTITY_VELOCITY(body);
        float spd = sqrtf(vel.x * vel.x + vel.y * vel.y + vel.z * vel.z);

        // ---------------- ENGINE / vehicle continuous
        if (inVeh) {
            bool engineOn = VEHICLE::_IS_VEHICLE_ENGINE_ON(veh) != 0;
            if (engineOn) {
                float thr = Clamp01(CONTROLS::GET_CONTROL_NORMAL(0, 71));   // accelerate
                bool heli = PED::IS_PED_IN_ANY_HELI(ped), plane = PED::IS_PED_IN_ANY_PLANE(ped),
                     boat = PED::IS_PED_IN_ANY_BOAT(ped);
                if (heli) {
                    float beat = 0.5f + 0.5f * sinf(now * 0.044f);            // ~7 Hz blade throb
                    cL = (13000 + 7000 * beat) * (0.8f + 0.4f * thr); cR = 3500;
                } else if (plane) {
                    cL = 11000 + std::min(spd / 80.f, 1.f) * 14000; cR = 5000 + thr * 7000;
                } else if (boat) {
                    cL = 9000 + std::min(spd / 30.f, 1.f) * 14000 + thr * 5000; cR = 2500 + thr * 4000;
                } else {
                    // simulated gearbox -> RPM sawtooth + shift kick
                    int g = 1; while (g < 6 && spd > kGearTop[g]) g++;
                    float lo = kGearTop[g - 1], hi = kGearTop[g];
                    float target = 0.28f + 0.72f * Clamp01((spd - lo) / (hi - lo));
                    if (spd < 1.0f) target = 0.20f + 0.55f * thr;               // idle / revving on the spot
                    else target = std::max(target, 0.22f + 0.45f * thr * (g == 1 ? 1.f : 0.5f));
                    gRpm += (target - gRpm) * 0.25f;
                    if (g > gGear && gGear > 0 && thr > 0.3f) {
                        AddPulse(12000, 30000, 70, C.engine);                                   // upshift kick
                        if (thr > 0.85f) {                                                       // full gas par "bum bum" exhaust pops
                            AddPulseT(22000, 34000, 50, C.engine, "C.engine_pop", 90);
                            AddPulseT(16000, 26000, 45, C.engine, "C.engine_pop", 190);
                        }
                    }
                    gGear = g;
                    // naya feel: gas dabate hi halka rev-surge jo 0.5s me ghat jata hai, uske baad sirf bahut halka sadak ka ehsaas
                    static float surge = 0.f, prevThr = 0.f; static DWORD surgeT = 0;
                    float dt = surgeT ? std::min((now - surgeT) / 1000.f, 0.1f) : 0.f; surgeT = now;
                    surge *= expf(-dt / 0.55f);
                    if (thr > 0.5f && prevThr < 0.3f) surge = 1.0f;                           // gas dabate hi
                    else if (thr > 0.85f && spd < 7.f && spd > 0.5f) surge = std::max(surge, 0.8f);   // launch / burnout
                    prevThr = thr;
                    float base = spd > 1.0f ? (2200.f + std::min(spd / 45.f, 1.f) * 4300.f) : 0.f;   // simple sadak par halka
                    cL = base + surge * 18000.f;
                    cR = surge * 5000.f;
                    if (thr > 0.85f && spd < 7.f && spd > 0.5f) cR = std::max(cR, 18000.f);   // burnout / wheelspin
                    {   // boost / tez acceleration: speed bahut tezi se badhe to zyada vibration (nitro, rocket boost, launch)
                        static float lastSpd = 0.f, accel = 0.f; static DWORD lastAT = 0;
                        if (lastAT && now - lastAT >= 50) {
                            float a = (spd - lastSpd) / ((now - lastAT) / 1000.f);
                            accel += (a - accel) * 0.5f; lastSpd = spd; lastAT = now;
                        } else if (!lastAT) { lastSpd = spd; lastAT = now; }
                        if (thr > 0.6f && accel > 5.f) {
                            float k = Clamp01((accel - 5.f) / 10.f);
                            cL = std::max(cL, 9000.f + k * 21000.f); cR = std::max(cR, k * 11000.f);
                        }
                    }
                    if (!gWasEng) AddPulse(24000, 8000, 320, C.engine);                        // engine start
                    gWasEng = true;
                }
                cL *= C.engine; cR *= C.engine;
            } else { gGear = 0; gWasEng = false; }
        } else { gGear = 0; gWasEng = false; }

        // ---------------- CRASH / impacts (windowed speed drop + vehicle health)
        {
            gSpdI = (gSpdI + 1) & 15; gSpdHist[gSpdI] = spd; gSpdT[gSpdI] = now;
            float ref = spd;
            for (int i = 0; i < 16; i++) if (gSpdT[i] && now - gSpdT[i] <= 140) ref = std::max(ref, gSpdHist[i]);
            float drop = ref - spd;
            bool hit = ENTITY::HAS_ENTITY_COLLIDED_WITH_ANYTHING(body) != 0;
            float vh = inVeh ? (float)ENTITY::GET_ENTITY_HEALTH(veh) : -1.f;
            float hdrop = (inVeh && gPrevVehHealth >= 0) ? gPrevVehHealth - vh : 0.f;
            if (inVeh) gPrevVehHealth = vh;
            float sev = std::max(Clamp01((drop - 1.5f) / 16.f), Clamp01(hdrop / 350.f));
            if (inVeh && (hit || hdrop > 5) && sev > 0.07f && now - gLastCrash > 130) {
                gLastCrash = now;
                AddPulse(22000 + 43535 * sev, 9000 + 40000 * sev, (DWORD)(90 + 260 * sev), C.crash);
                if (sev > 0.45f) AddPulseT(12000 + 20000 * sev, 5000 + 14000 * sev, 140, C.crash, "C.crash_after", 130);   // metal ka rebound/aftershock
            }
            // landing from a jump / fall
            float dz = vel.z - gPrevVz; gPrevVz = vel.z;
            if (dz > 5.5f && gPrevVz > -2.f && now - gLastLand > 250) {
                gLastLand = now; float s = Clamp01(dz / 18.f);
                AddPulse(18000 + 40000 * s, 8000 + 20000 * s, (DWORD)(80 + 160 * s), C.landing);
            }
        }

        // ---------------- on-foot damage taken
        {
            float hp = (float)ENTITY::GET_ENTITY_HEALTH(ped);
            if (gPrevPedHealth >= 0 && gPrevPedHealth - hp >= 3) {
                float s = Clamp01((gPrevPedHealth - hp) / 60.f);
                AddPulse(14000 + 30000 * s, 10000 + 14000 * s, (DWORD)(70 + 110 * s), C.damage);
            }
            gPrevPedHealth = hp;
        }

        // ---------------- WEAPONS
        if (PED::IS_PED_SHOOTING(ped)) {
            Hash w = 0; WEAPON::GET_CURRENT_PED_WEAPON(ped, &w, true);
            unsigned grp = (unsigned)WEAPON::GET_WEAPONTYPE_GROUP(w);
            DWORD gap = 38;
            switch (grp) {
                case G_PISTOL:  if (now - gLastShot > gap) AddPulse(8000, 27000, 55, C.weapons); break;
                case G_SMG:     if (now - gLastShot > gap) AddPulse(7000, 23000, 42, C.weapons); break;
                case G_RIFLE:   if (now - gLastShot > gap) AddPulse(16000, 29000, 55, C.weapons); break;
                case G_MG:      if (now - gLastShot > gap) AddPulse(26000, 31000, 60, C.weapons); break;
                case G_SHOTGUN: AddPulse(58000, 50000, 160, C.weapons); break;
                case G_SNIPER:  AddPulse(65535, 42000, 190, C.weapons); break;
                case G_HEAVY:   AddPulse(52000, 38000, 120, C.weapons); break;
                default:        if (now - gLastShot > gap) AddPulse(8000, 22000, 45, C.weapons); break;
            }
            gLastShot = now;
        } else if (!inVeh && CONTROLS::IS_CONTROL_JUST_PRESSED(0, 140)) {      // melee light attack
            Hash w = 0; WEAPON::GET_CURRENT_PED_WEAPON(ped, &w, true);
            unsigned grp = (unsigned)WEAPON::GET_WEAPONTYPE_GROUP(w);
            if (grp == G_MELEE || grp == G_UNARMED) AddPulse(20000, 16000, 55, C.melee);
        }

        // ---------------- EXPLOSIONS (polled at ~20 Hz, distance-scaled)
        if (now - gLastExplPoll > 50) {
            gLastExplPoll = now;
            if (now - gLastExpl > 500) {
                Vector3 p = ENTITY::GET_ENTITY_COORDS(ped, true);
                static const float rad[4] = { 7.f, 16.f, 32.f, 60.f };
                static const float inten[4] = { 1.0f, 0.78f, 0.52f, 0.30f };
                for (int i = 0; i < 4; i++) {
                    if (FIRE::IS_EXPLOSION_IN_SPHERE(-1, p.x, p.y, p.z, rad[i])) {
                        gLastExpl = now;
                        AddPulse(65535 * inten[i], 52000 * inten[i], (DWORD)(250 + 450 * inten[i]), C.explosion);
                        break;
                    }
                }
            }
        }

        // ---------------- HEARTBEAT (low health), faster as health falls
        {
            float hp = (float)ENTITY::GET_ENTITY_HEALTH(ped) - 100.f;
            float mx = (float)ENTITY::GET_ENTITY_MAX_HEALTH(ped) - 100.f;
            float frac = mx > 0 ? hp / mx : 1.f;
            if (frac < 0.30f && hp > 0 && (C.heartbeatInVehicle || !inVeh)) {
                float urgency = Clamp01((0.30f - frac) / 0.25f);          // 0 at 30%, 1 at 5%
                if (now >= gNextBeat) {
                    gNextBeat = now + (DWORD)(1100 - 450 * urgency);
                    gBeat2 = now + 170;
                    AddPulse(30000 + 22000 * urgency, 0, 90, C.heartbeat);               // lub
                } else if (gBeat2 && now >= gBeat2) {
                    gBeat2 = 0;
                    AddPulse(0, 20000 + 12000 * urgency, 95, C.heartbeat);               // dub
                }
            }
        }

        // ---------------- EXTRA: reload, weapon switch, wanted level, door, braking, road bumps
        {
            static bool wasReload = false, wasInVeh = false; static Hash lastW = 0;
            static DWORD lastWpoll = 0, wantedT2 = 0, lastBump = 0; static int lastWanted = 0; static float prevVz2 = 0;
            if (gTestDub && now >= gTestDub) { gTestDub = 0; AddPulse(0, 25000, 90, 1.f); }
            bool rl = PED::IS_PED_RELOADING(ped) != 0;
            if (rl && !wasReload) AddPulse(12000, 16000, 40, C.weapons);       // magazine out
            if (!rl && wasReload) AddPulse(22000, 26000, 55, C.weapons);       // magazine in (click)
            wasReload = rl;
            if (now - lastWpoll > 100) {
                lastWpoll = now; Hash w = 0; WEAPON::GET_CURRENT_PED_WEAPON(ped, &w, true);
                if (lastW && w != lastW) AddPulse(5000, 15000, 35, C.weapons); // weapon switch tick
                lastW = w;
            }
            int wl = PLAYER::GET_PLAYER_WANTED_LEVEL(PLAYER::PLAYER_ID());
            if (wl > lastWanted) { AddPulse(0, 28000, 80, C.alerts); wantedT2 = now + 140; }   // wanted level up: double tap
            lastWanted = wl;
            if (wantedT2 && now >= wantedT2) { wantedT2 = 0; AddPulse(30000, 0, 80, C.alerts); }
            if (inVeh != wasInVeh) { AddPulse(20000, 8000, 80, C.misc); wasInVeh = inVeh; }    // door thud
            float dz2 = vel.z - prevVz2; prevVz2 = vel.z;
            static float rough = 0.f;
            if (inVeh && spd > 5.f && !ENTITY::IS_ENTITY_IN_AIR(veh)) rough += (fabsf(dz2) - rough) * 0.08f; else rough *= 0.9f;
            if (inVeh && rough > 0.35f) cR = std::max(cR, std::min((rough - 0.35f) * 9000.f, 14000.f) * C.rough);   // sirf ooba-khaabad raste par halka buzz
            if (inVeh) {
                float brk = Clamp01(CONTROLS::GET_CONTROL_NORMAL(0, 72));
                if (brk > 0.5f && spd > 10.f) cR = std::max(cR, (8000.f + std::min(spd / 40.f, 1.f) * 12000.f) * C.misc);   // ABS/skid buzz
                if (spd > 6.f && dz2 > 1.2f && dz2 < 5.5f && !ENTITY::IS_ENTITY_IN_AIR(veh) && now - lastBump > 90) {
                    lastBump = now; float b = (dz2 - 1.2f) / 4.3f;
                    AddPulse(6000 + 18000 * b, 8000 + 16000 * b, 45, C.misc);          // road bump
                }
            }
        }

        if (C.debug) {
            static DWORD lastSt = 0;
            if (now - lastSt > 1000) {
                lastSt = now;
                float hp = (float)ENTITY::GET_ENTITY_HEALTH(ped) - 100.f, mx = (float)ENTITY::GET_ENTITY_MAX_HEALTH(ped) - 100.f;
                DbgLog("STATE veh=%d speed=%.1fm/s gear=%d rpm=%.2f hp=%.0f%% contL=%.0f contR=%.0f pad=%d",
                       inVeh ? 1 : 0, spd, gGear, gRpm, mx > 0 ? 100.f * hp / mx : 0.f, cL, cR, gPad);
            }
        }
        // ---------------- mix & output
        float L = cL, R = cR;
        MixPulses(now, L, R);
        auto shape = [&](float v) -> int {
            if (v < 1.f) return 0;
            v *= C.master;
            v = (float)C.minStart + v * (65535.f - C.minStart) / 65535.f;     // lift above motor dead zone
            return (int)std::min(v, (float)C.maxOut);
        };
        int sl = shape(L), sr = shape(R);
        Send(sl, sr); PhoneSend(sl, sr);
        WAIT(0);
    }
}

BOOL APIENTRY DllMain(HMODULE hInst, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        GetModuleFileNameA(hInst, gIni, MAX_PATH);
        strcpy_s(gLog, gIni);
        char* dot = strrchr(gIni, '.'); if (dot) strcpy_s(dot, 5, ".ini");
        dot = strrchr(gLog, '.');       if (dot) strcpy_s(dot, 5, ".log");
        if (!BindSHV()) return TRUE;      // not running under ScriptHookV: do nothing, never crash
        scriptRegister(hInst, ScriptMain);
    } else if (reason == DLL_PROCESS_DETACH) {
        if (s_unreg) { Stop(); scriptUnregister(hInst); }
    }
    return TRUE;
}
