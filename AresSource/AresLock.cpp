// AresLock.asi - GTA VI jaisa: locked gaadi me ghusne ki koshish karo to driver ki khidki tut jati hai aur gaadi khul jati hai.
// Chhota, apna likha code (koi download nahi). Mission wali gaadiyon ko nahi chhuta.
// Band karna ho: AresLock.asi hata do. Ctrl+F6 se in-game on/off.
#include <windows.h>
#include <cstdio>
#include <cstdarg>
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

static char gLog[MAX_PATH];
static void Log(const char* fmt, ...) {
    FILE* f = nullptr; if (fopen_s(&f, gLog, "a") || !f) return;
    va_list a; va_start(a, fmt); vfprintf(f, fmt, a); va_end(a); fputc('\n', f); fclose(f);
}
static void Notify(const char* msg) {
    UI::_SET_NOTIFICATION_TEXT_ENTRY((char*)"STRING"); UI::_ADD_TEXT_COMPONENT_STRING((char*)msg); UI::_DRAW_NOTIFICATION(false, false);
}

void ScriptMain() {
    Log("AresLock started");
    bool on = true, keyDown = false;
    Vehicle lastVeh = 0; DWORD tryStart = 0, cooldownUntil = 0;
    int logged = 0;
    while (true) {
        DWORD now = GetTickCount();
        bool k = (GetAsyncKeyState(VK_CONTROL) & 0x8000) && (GetAsyncKeyState(VK_F6) & 0x8000);
        if (k && !keyDown) { on = !on; Notify(on ? "AresLock: ON" : "AresLock: OFF"); }
        keyDown = k;

        Ped ped = PLAYER::PLAYER_PED_ID();
        if (on && ENTITY::DOES_ENTITY_EXIST(ped) && !ENTITY::IS_ENTITY_DEAD(ped) && !PED::IS_PED_IN_ANY_VEHICLE(ped, false)
            && now >= cooldownUntil) {
            if (PED::IS_PED_TRYING_TO_ENTER_A_LOCKED_VEHICLE(ped)) {
                Vehicle v = PED::GET_VEHICLE_PED_IS_TRYING_TO_ENTER(ped);
                if (v && ENTITY::DOES_ENTITY_EXIST(v)) {
                    if (v != lastVeh) { lastVeh = v; tryStart = now; }
                    else if (now - tryStart >= 450) {          // thoda "koshish" ka waqt, phir khidki tuti
                        int st = VEHICLE::GET_VEHICLE_DOOR_LOCK_STATUS(v);
                        if (st == 2 || st == 3) {                // normal locked (mission wale special status ko nahi chhuta)
                            VEHICLE::SMASH_VEHICLE_WINDOW(v, 0);   // driver ki khidki
                            VEHICLE::SET_VEHICLE_DOORS_LOCKED(v, 1);
                            if ((now / 7) % 2 == 0) { VEHICLE::SET_VEHICLE_ALARM(v, true); VEHICLE::START_VEHICLE_ALARM(v); }   // kabhi kabhi alarm
                            Notify("Khidki tod di - gaadi khul gayi");
                            if (logged++ < 200) Log("[%lu] window smashed, vehicle unlocked (status %d)", now, st);
                        }
                        cooldownUntil = now + 4000; lastVeh = 0; tryStart = 0;
                    }
                }
            } else { lastVeh = 0; tryStart = 0; }
        } else if (!on) { lastVeh = 0; tryStart = 0; }
        WAIT(50);
    }
}

BOOL APIENTRY DllMain(HMODULE hInst, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        GetModuleFileNameA(hInst, gLog, MAX_PATH);
        char* d = strrchr(gLog, '.'); if (d) strcpy_s(d, 5, ".log");
        if (!BindSHV()) return TRUE;
        scriptRegister(hInst, ScriptMain);
    } else if (reason == DLL_PROCESS_DETACH) { if (s_unreg) scriptUnregister(hInst); }
    return TRUE;
}
