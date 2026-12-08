// SupCom2 Access: speaks the Supreme Commander 2 menus through NVDA (SAPI fallback) and lets them be
// used from the keyboard. Loaded as an xinput1_3.dll proxy next to SupremeCommander2.exe (Steam build of
// 2012-02-24, image base 0x400000, no ASLR). It reads the game's own scene controls; it changes no game
// files and sends nothing over the network.
#define NOMINMAX
#include <windows.h>
#include <psapi.h>
#include <sapi.h>
#include <algorithm>
#include <climits>
#include <cmath>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

#define VERSION "0.5"

static HMODULE self;
static std::wstring dllDir, dataDir;

// ---------- xinput proxy ----------
// The game imports XInputGetState and XInputSetState by ordinal (2 and 3). Every export goes on to the
// system's xinput1_3.dll; without it the pad simply reads as not connected.
static HMODULE realXInput;
static FARPROC RealXInput(const char* name) {
    if (!realXInput) {
        wchar_t path[MAX_PATH]; GetSystemDirectoryW(path, MAX_PATH); lstrcatW(path, L"\\xinput1_3.dll");
        realXInput = LoadLibraryW(path);
    }
    return realXInput ? GetProcAddress(realXInput, name) : nullptr;
}
extern "C" {
DWORD WINAPI XInputGetState(DWORD i, void* s) { auto f = (DWORD(WINAPI*)(DWORD, void*))RealXInput("XInputGetState"); return f ? f(i, s) : ERROR_DEVICE_NOT_CONNECTED; }
DWORD WINAPI XInputSetState(DWORD i, void* v) { auto f = (DWORD(WINAPI*)(DWORD, void*))RealXInput("XInputSetState"); return f ? f(i, v) : ERROR_DEVICE_NOT_CONNECTED; }
DWORD WINAPI XInputGetCapabilities(DWORD i, DWORD fl, void* c) { auto f = (DWORD(WINAPI*)(DWORD, DWORD, void*))RealXInput("XInputGetCapabilities"); return f ? f(i, fl, c) : ERROR_DEVICE_NOT_CONNECTED; }
void WINAPI XInputEnable(BOOL e) { auto f = (void(WINAPI*)(BOOL))RealXInput("XInputEnable"); if (f) f(e); }
DWORD WINAPI XInputGetDSoundAudioDeviceGuids(DWORD i, GUID* a, GUID* b) { auto f = (DWORD(WINAPI*)(DWORD, GUID*, GUID*))RealXInput("XInputGetDSoundAudioDeviceGuids"); return f ? f(i, a, b) : ERROR_DEVICE_NOT_CONNECTED; }
DWORD WINAPI XInputGetBatteryInformation(DWORD i, BYTE t, void* b) { auto f = (DWORD(WINAPI*)(DWORD, BYTE, void*))RealXInput("XInputGetBatteryInformation"); return f ? f(i, t, b) : ERROR_DEVICE_NOT_CONNECTED; }
DWORD WINAPI XInputGetKeystroke(DWORD i, DWORD r, void* k) { auto f = (DWORD(WINAPI*)(DWORD, DWORD, void*))RealXInput("XInputGetKeystroke"); return f ? f(i, r, k) : ERROR_DEVICE_NOT_CONNECTED; }
}

// ---------- logging ----------
static std::mutex logLock;
static void Log(const std::string& line) {
    std::lock_guard<std::mutex> guard(logLock);
    HANDLE f = CreateFileW((dataDir + L"sc2access.log").c_str(), FILE_APPEND_DATA, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    char stamp[32]; wsprintfA(stamp, "%010u ", (unsigned)GetTickCount());
    std::string s = stamp + line + "\r\n"; DWORD w; WriteFile(f, s.data(), (DWORD)s.size(), &w, nullptr); CloseHandle(f);
}
static std::string Fmt(const char* f, ...) {
    char b[1024]; va_list a; va_start(a, f); _vsnprintf_s(b, sizeof b, _TRUNCATE, f, a); va_end(a); return b;
}
static void RotateLogs() {
    std::wstring cur = dataDir + L"sc2access.log", p1 = dataDir + L"sc2access-previous.log", p2 = dataDir + L"sc2access-previous2.log";
    MoveFileExW(p1.c_str(), p2.c_str(), MOVEFILE_REPLACE_EXISTING);
    MoveFileExW(cur.c_str(), p1.c_str(), MOVEFILE_REPLACE_EXISTING);
}
static void CrashLog(const char* text) {
    HANDLE f = CreateFileW((dataDir + L"sc2access.log").c_str(), FILE_APPEND_DATA, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    char s[400]; wsprintfA(s, "%010u %s\r\n", (unsigned)GetTickCount(), text); DWORD w; WriteFile(f, s, lstrlenA(s), &w, nullptr); CloseHandle(f);
}
static LPTOP_LEVEL_EXCEPTION_FILTER previousFilter;
static LONG WINAPI CrashFilter(EXCEPTION_POINTERS* e) {
    static volatile LONG once; if (InterlockedExchange(&once, 1)) return previousFilter ? previousFilter(e) : EXCEPTION_CONTINUE_SEARCH;
    void* at = e->ExceptionRecord->ExceptionAddress; HMODULE m = nullptr; char mod[MAX_PATH] = "?";
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)at, &m) && m) {
        GetModuleFileNameA(m, mod, MAX_PATH); char* slash = strrchr(mod, '\\'); if (slash) memmove(mod, slash + 1, strlen(slash));
    }
    char s[400]; wsprintfA(s, "CRASH code=%08X at %08X (%s+%X) thread=%u", e->ExceptionRecord->ExceptionCode, (DWORD)at, mod, (DWORD)at - (DWORD)m, GetCurrentThreadId());
    CrashLog(s);
    CONTEXT* c = e->ContextRecord;
    wsprintfA(s, "CRASH eax=%08X ebx=%08X ecx=%08X edx=%08X esi=%08X edi=%08X ebp=%08X esp=%08X", c->Eax, c->Ebx, c->Ecx, c->Edx, c->Esi, c->Edi, c->Ebp, c->Esp); CrashLog(s);
    return previousFilter ? previousFilter(e) : EXCEPTION_CONTINUE_SEARCH;
}

static std::wstring Wide(const std::string& s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    if (n <= 0) { n = MultiByteToWideChar(CP_ACP, 0, s.data(), (int)s.size(), nullptr, 0); std::wstring w(n, L'\0'); MultiByteToWideChar(CP_ACP, 0, s.data(), (int)s.size(), &w[0], n); return w; }
    std::wstring w(n, L'\0'); MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n); return w;
}

// ---------- speech ----------
static std::mutex speechLock;
static HANDLE speechWake;
static std::wstring pendingSpeech;
static bool pendingInterrupt;
static void Speak(const std::string& utf8, bool interrupt = true) {
    if (utf8.empty()) return;
    { std::lock_guard<std::mutex> guard(speechLock);
      if (interrupt || pendingSpeech.empty()) { pendingSpeech = Wide(utf8); pendingInterrupt = interrupt; }
      else { pendingSpeech += L", " + Wide(utf8); } }
    SetEvent(speechWake);
}
static DWORD WINAPI SpeechWorker(void*) {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    HMODULE nvda = LoadLibraryW((dllDir + L"nvdaControllerClient.dll").c_str());
    using SpeakFn = long(WINAPI*)(const wchar_t*); using VoidFn = long(WINAPI*)();
    auto speak = nvda ? (SpeakFn)GetProcAddress(nvda, "nvdaController_speakText") : nullptr;
    auto cancel = nvda ? (VoidFn)GetProcAddress(nvda, "nvdaController_cancelSpeech") : nullptr;
    auto running = nvda ? (VoidFn)GetProcAddress(nvda, "nvdaController_testIfRunning") : nullptr;
    ISpVoice* voice = nullptr;
    CoCreateInstance(CLSID_SpVoice, nullptr, CLSCTX_ALL, IID_ISpVoice, (void**)&voice);
    Log(speak ? "NVDA client loaded" : "NVDA client missing, SAPI only");
    for (;;) {
        WaitForSingleObject(speechWake, INFINITE);
        std::wstring text; bool interrupt;
        { std::lock_guard<std::mutex> guard(speechLock); text.swap(pendingSpeech); interrupt = pendingInterrupt; }
        if (text.empty()) continue;
        { int n = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), (int)text.size(), nullptr, 0, nullptr, nullptr); std::string u(n, '\0');
          WideCharToMultiByte(CP_UTF8, 0, text.c_str(), (int)text.size(), &u[0], n, nullptr, nullptr); Log(std::string("SPOKEN") + (interrupt ? "! " : " ") + u); }
        if (speak && (!running || running() == 0)) {
            if (interrupt && cancel) cancel();
            if (speak(text.c_str()) == 0) continue;
        }
        if (voice) voice->Speak(text.c_str(), SPF_ASYNC | SPF_IS_NOT_XML | (interrupt ? SPF_PURGEBEFORESPEAK : 0), nullptr);
    }
}

// ---------- game memory ----------
// Scenes (.bdf files under /ui/scenes) are loaded by LoadScene (00B26AD0) into a 0x44-byte object and
// registered in a vector of 8-byte entries at 018F2434 (begin) / 018F2438 (end).
//   scene +08/+0C  vector<UIControl*> (every control in the file, flat)
//   scene +24      byte, scene shown
//   scene +28      std::string scene name ("main_menu", "frontend_options", ...)
// UIControl (vtables at 013A4F5C..013A551C):
//   +08 left, +0C right, +10 top, +14 bottom   ints, screen pixels (hit test 00B12120)
//   +58 std::string control name ("rb_campaign")
//   +78 byte, takes the mouse (hit test skips it when 0)
// UILabel +7C std::string text, already localized (SetText 00B1B3D0).
// UIButton / UIRadioButton: +98 state (0 up, 1 over, 2 down), +9C pressed, +9D enabled.
// UICheckBox: +9C state (0 up, 1 over, 2 down).
// Keyboard focus control: [018C98A8] (AcquireKeyboardFocus 00B12160).
// MSVC 2008 std::string here is 0x1C bytes: +04 inline buffer or pointer, +14 size, +18 capacity.
static const DWORD kScenesBegin = 0x018F2434, kScenesEnd = 0x018F2438, kKeyboardFocus = 0x018C98A8;

static bool RD(DWORD a, DWORD& v) { __try { v = *(volatile DWORD*)a; return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; } }
static bool WD(DWORD a, DWORD v) { __try { *(volatile DWORD*)a = v; return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; } }
static bool RB(DWORD a, BYTE& v) { __try { v = *(volatile BYTE*)a; return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; } }
static int RStr(DWORD a, char* out, int cap) {
    __try {
        DWORD size = *(DWORD*)(a + 0x14), capacity = *(DWORD*)(a + 0x18);
        if (size > 8192 || capacity < size) return -1;
        const char* p = capacity >= 16 ? *(const char**)(a + 4) : (const char*)(a + 4);
        int n = (int)size < cap - 1 ? (int)size : cap - 1;
        memcpy(out, p, n); out[n] = 0; return n;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
static std::string Str(DWORD a) { char b[2048]; int n = RStr(a, b, sizeof b); return n > 0 ? std::string(b, n) : std::string(); }
static int RBytes(DWORD a, void* out, int n) { __try { memcpy(out, (void*)a, n); return n; } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; } }

enum Kind { K_OTHER, K_CONTROL, K_BUTTON, K_CHECK, K_EDIT, K_GROUP, K_IMAGE, K_IMAGE3, K_IMAGE9, K_LABEL, K_LAYER,
            K_LIST, K_MENUGROUP, K_MOVIE, K_RADIAL, K_RADIO, K_RADIOGROUP, K_SCROLL, K_SLIDER, K_STATUS };
static const struct { DWORD vt; Kind kind; const char* name; } kKinds[] = {
    { 0x013A4FFC, K_CONTROL, "control" }, { 0x013A4F5C, K_BUTTON, "button" }, { 0x013A4FAC, K_CHECK, "checkbox" },
    { 0x013A504C, K_EDIT, "edit" }, { 0x013A509C, K_GROUP, "group" }, { 0x013A50F4, K_IMAGE, "image" },
    { 0x013A5144, K_IMAGE3, "image3" }, { 0x013A5194, K_IMAGE9, "image9" }, { 0x013A51EC, K_LABEL, "label" },
    { 0x013A523C, K_LAYER, "layer" }, { 0x013A528C, K_LIST, "list" }, { 0x013A52DC, K_MENUGROUP, "menugroup" },
    { 0x013A532C, K_MOVIE, "movie" }, { 0x013A537C, K_RADIAL, "radial" }, { 0x013A53CC, K_RADIO, "radio" },
    { 0x013A541C, K_RADIOGROUP, "radiogroup" }, { 0x013A547C, K_SCROLL, "scrollbar" }, { 0x013A54CC, K_SLIDER, "slider" },
    { 0x013A551C, K_STATUS, "statusbar" },
};
static Kind KindOf(DWORD vt) { for (auto& k : kKinds) if (k.vt == vt) return k.kind; return K_OTHER; }
static const char* KindName(Kind k) { for (auto& e : kKinds) if (e.kind == k) return e.name; return "other"; }
static bool Interactive(Kind k) { return k == K_BUTTON || k == K_CHECK || k == K_EDIT || k == K_LIST || k == K_RADIO || k == K_SLIDER; }

struct Ctrl { DWORD p = 0; DWORD vt = 0; Kind kind = K_OTHER; std::string name, text; RECT r{}; BYTE mouse = 0; };
struct Scene { DWORD p = 0; std::string name; bool shown = false; std::vector<Ctrl> ctrls; };

static bool ReadCtrl(DWORD p, Ctrl& c) {
    c.p = p;
    if (!RD(p, c.vt)) return false;
    c.kind = KindOf(c.vt);
    if (c.kind == K_OTHER) return false;
    DWORD r[4]; if (RBytes(p + 8, r, 16) != 16) return false;
    c.r = { (LONG)r[0], (LONG)r[2], (LONG)r[1], (LONG)r[3] };
    RB(p + 0x78, c.mouse);
    c.name = Str(p + 0x58);
    if (c.kind == K_LABEL) c.text = Str(p + 0x7C);
    return true;
}
static std::vector<Scene> ReadScenes() {
    std::vector<Scene> out; DWORD b = 0, e = 0;
    if (!RD(kScenesBegin, b) || !RD(kScenesEnd, e) || !b || e < b || e - b > 8 * 256) return out;
    for (DWORD i = b; i < e; i += 8) {
        Scene s; BYTE shown = 0; DWORD cb = 0, ce = 0;
        if (!RD(i, s.p) || !s.p) continue;
        RB(s.p + 0x24, shown); s.shown = shown != 0;
        s.name = Str(s.p + 0x28);
        if (RD(s.p + 8, cb) && RD(s.p + 0xC, ce) && cb && ce >= cb && ce - cb < 4 * 4096)
            for (DWORD j = cb; j < ce; j += 4) { DWORD cp = 0; Ctrl c; if (RD(j, cp) && cp && ReadCtrl(cp, c)) s.ctrls.push_back(c); }
        out.push_back(std::move(s));
    }
    return out;
}

// ---------- Lua bridge ----------
// CON_Execute (00420DC0, command string in ECX) runs a console command on the game thread, and the console
// command "UI_Lua <code>" runs Lua in the UI state. Lua's LOG (00501C00) joins its arguments and hands the
// text to a callback whose address is pushed at 00501C08 (push 00501BF0, which writes the game log). That
// push is pointed at LuaSink, which keeps lines that start "SC2A|" for the mod and passes the rest on. So
// the mod runs Lua with RunLua and Lua answers with LOG('SC2A|...'). Both run only on the game thread.
// Console commands are split at ';', so the Lua the mod sends never contains one.
using ConExecFn = void(__fastcall*)(const char*, int);
static std::vector<std::string> luaReplies;
static bool luaReady;
// "SC2A|EV|text" lines come from the mod's Lua hooks in the game (build mode), at any time: they are
// queued and spoken by Tick.
static std::mutex eventLock;
static std::vector<std::string> luaEvents;
static void __cdecl LuaSink(void* ctx, const char* msg) {
    if (msg && !strncmp(msg, "SC2A|EV|", 8)) { std::lock_guard<std::mutex> g(eventLock); luaEvents.push_back(msg + 8); return; }
    if (msg && !strncmp(msg, "SC2A|", 5)) { luaReplies.push_back(msg + 5); return; }
    ((void(__cdecl*)(void*, const char*))0x00501BF0)(ctx, msg);
}
static bool InstallLuaBridge() {
    static const BYTE push[5] = { 0x68, 0xF0, 0x1B, 0x50, 0x00 };
    static const BYTE conExec[6] = { 0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF8 };
    BYTE* p = (BYTE*)0x00501C08;
    if (memcmp(p, push, 5) || memcmp((void*)0x00420DC0, conExec, 6)) return false;
    DWORD old; VirtualProtect(p + 1, 4, PAGE_EXECUTE_READWRITE, &old);
    *(DWORD*)(p + 1) = (DWORD)&LuaSink;
    VirtualProtect(p + 1, 4, old, &old); FlushInstructionCache(GetCurrentProcess(), p, 5);
    return true;
}
// Runs Lua and returns what it LOGged with the SC2A| prefix during the call.
static std::vector<std::string> LuaCall(const std::string& code) {
    std::vector<std::string> out;
    if (!luaReady) return out;
    luaReplies.clear();
    std::string cmd = "UI_Lua " + code;
    ((ConExecFn)0x00420DC0)(cmd.c_str(), 0);
    out.swap(luaReplies);
    return out;
}

// ---------- text ----------
static std::string Clean(const std::string& in) {
    std::string s = in, out;
    if (!s.compare(0, 5, "<LOC ")) { size_t g = s.find('>'); if (g != std::string::npos) s = s.substr(g + 1); }
    for (char c : s) {
        if (c == '\r' || c == '\n' || c == '\t') c = ' ';
        if (c == ' ' && (out.empty() || out.back() == ' ')) continue;
        out += c;
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}
// "rb_load_saved_game" -> "load saved game": the last resort when no label belongs to a control.
static std::string Humanize(const std::string& name) {
    std::string n = name;
    static const char* prefixes[] = { "rb_", "b_", "cb_", "btn_", "chk_", "eb_", "lb_", "sl_", "slider_", "edit_", "list_" };
    for (auto p : prefixes) if (!n.compare(0, strlen(p), p)) { n = n.substr(strlen(p)); break; }
    for (char& c : n) if (c == '_') c = ' ';
    return n;
}
static bool Inside(const RECT& outer, int x, int y) { return x >= outer.left - 2 && x <= outer.right + 2 && y >= outer.top - 2 && y <= outer.bottom + 2; }
static bool HasArea(const RECT& r) { return r.right > r.left && r.bottom > r.top && r.right - r.left < 10000 && r.bottom - r.top < 10000; }

static const Ctrl* ByName(const Scene& s, const std::string& name) {
    for (auto& c : s.ctrls) if (c.name == name) return &c;
    return nullptr;
}
static bool EndsWith(const std::string& s, const char* suffix) { size_t n = strlen(suffix); return s.size() >= n && !s.compare(s.size() - n, n, suffix); }
// Option rows are named controls_1_btn / controls_1_label / controls_1_value (or _statusbar, with
// _leftarr and _rightarr buttons). The row base is the name without _btn.
static std::string RowBase(const std::string& n) {
    for (auto suffix : { "_btn", "_button" }) if (EndsWith(n, suffix)) return n.substr(0, n.size() - strlen(suffix));
    return std::string();
}
static const Ctrl* Shown(const Scene& s, const std::string& name, Kind kind) {
    const Ctrl* c = ByName(s, name);
    return c && c->kind == kind && c->mouse && HasArea(c->r) ? c : nullptr;
}
static const Ctrl* RowArrow(const Scene& s, const Ctrl& c, bool right) {
    std::string b = RowBase(c.name); if (b.empty()) return nullptr;
    return Shown(s, b + (right ? "_rightarr" : "_leftarr"), K_BUTTON);
}
// Skirmish option rows: opt1_btn shows value1 and is named by key1.
static int OptNumber(const std::string& n) {
    int k = 0; char tail[8] = "";
    if (sscanf_s(n.c_str(), "opt%d_%7s", &k, tail, (unsigned)sizeof tail) == 2 && !strcmp(tail, "btn")) return k;
    return 0;
}
// Player slots: p1_name_bg, p1_team_bg_p, p1_color_bg_p, p1_faction_bg_p, p2_empty_bg.
static bool PlayerField(const std::string& n, int& slot, std::string& field) {
    char f[16] = "";
    if (sscanf_s(n.c_str(), "p%d_%15[a-z]", &slot, f, (unsigned)sizeof f) != 2) return false;
    if (!EndsWith(n, "_bg") && !EndsWith(n, "_bg_p")) return false;
    field = f; return true;
}
// A status bar's fill, 0 to 1, is the float at +A4.
static std::string RowValue(const Scene& s, const Ctrl& c) {
    if (int k = OptNumber(c.name)) { if (const Ctrl* v = Shown(s, Fmt("value%d", k), K_LABEL)) return Clean(v->text); }
    std::string b = RowBase(c.name); if (b.empty()) return std::string();
    if (const Ctrl* v = Shown(s, b + "_value", K_LABEL)) return Clean(v->text);
    if (const Ctrl* bar = Shown(s, b + "_statusbar", K_STATUS)) { float f = 0; RBytes(bar->p + 0xA4, &f, 4); return Fmt("%d percent", (int)(f * 100 + 0.5f)); }
    return std::string();
}
// Arrow and scroll buttons belong to a row or list; they are driven with Left and Right, not visited.
// A down arrow that sits against (or inside) another button opens the same dropdown as that button.
static bool Helper(const Scene& s, const Ctrl& c) {
    if (EndsWith(c.name, "_leftarr") || EndsWith(c.name, "_rightarr") || c.name.find("scrollbar_") != std::string::npos) return true;
    if (EndsWith(c.name, "_downarrow") || EndsWith(c.name, "_uparrow")) {
        int cy = (c.r.top + c.r.bottom) / 2;
        for (auto& o : s.ctrls) {
            if (o.p == c.p || !Interactive(o.kind) || !o.mouse || !HasArea(o.r) || EndsWith(o.name, "_downarrow") || EndsWith(o.name, "_uparrow")) continue;
            if (cy < o.r.top || cy > o.r.bottom) continue;
            int gap = c.r.left > o.r.right ? c.r.left - o.r.right : o.r.left > c.r.right ? o.r.left - c.r.right : 0;
            if (gap <= 8) return true;
        }
    }
    return false;
}
static std::string Capital(std::string s) { if (!s.empty() && s[0] >= 'a' && s[0] <= 'z') s[0] = (char)(s[0] - 32); return s; }
// UIImage: +84 std::string texture path. Skirmish icons say what they show by file name:
// .../skirmish/faction_uef.dds, faction_cybran, faction_illuminate, faction_random; team colors are
// .../teamcolors/tc01.dds and on.
static std::string ImageWord(const Ctrl& img) {
    if (img.kind != K_IMAGE) return std::string();
    std::string t = Str(img.p + 0x84);
    size_t slash = t.find_last_of('/'); if (slash != std::string::npos) t = t.substr(slash + 1);
    size_t dot = t.rfind('.'); if (dot != std::string::npos) t = t.substr(0, dot);
    if (!t.compare(0, 8, "faction_")) {
        std::string f = t.substr(8);
        return f == "uef" ? "UEF" : Capital(f);
    }
    int n = 0; if (sscanf_s(t.c_str(), "tc%d", &n) == 1) return Fmt("color %d", n);
    return std::string();
}
// The word for an icon-only button: the image named like it (b_faction_dropdown_1 -> faction_dropdown_1),
// else a shown image drawn inside it.
static std::string IconWord(const Scene& s, const Ctrl& c) {
    std::string bare = c.name; size_t us = bare.find('_'); if (us != std::string::npos && us <= 3) bare = bare.substr(us + 1);
    if (const Ctrl* img = ByName(s, bare)) { std::string w = ImageWord(*img); if (!w.empty()) return w; }
    for (auto& i : s.ctrls) {
        if (i.kind != K_IMAGE || !i.mouse || !HasArea(i.r)) continue;
        int cx = (i.r.left + i.r.right) / 2, cy = (i.r.top + i.r.bottom) / 2;
        if (Inside(c.r, cx, cy)) { std::string w = ImageWord(i); if (!w.empty()) return w; }
    }
    return std::string();
}
// UIListBox: +C4/+C8 vector<std::string> of rows, +D0 highlighted row, +D8 first row shown, +BC font
// (row height = font +14 plus font +24, floats; see 00B1D8B0, the row under a y position).
struct ListInfo { std::vector<std::string> rows; int current = 0, top = 0; float rowH = 0; int visible = 0; };
static ListInfo ReadList(const Ctrl& c) {
    ListInfo li; DWORD b = 0, e = 0, cur = 0, top = 0, font = 0;
    if (RD(c.p + 0xC4, b) && RD(c.p + 0xC8, e) && b && e > b && (e - b) % 0x1C == 0 && (e - b) / 0x1C < 2000)
        for (DWORD a = b; a < e; a += 0x1C) li.rows.push_back(Clean(Str(a)));
    RD(c.p + 0xD0, cur); RD(c.p + 0xD8, top); li.current = (int)cur; li.top = (int)top;
    if (RD(c.p + 0xBC, font) && font) { float a = 0, s = 0; RBytes(font + 0x14, &a, 4); RBytes(font + 0x24, &s, 4); li.rowH = a + s; }
    if (li.rowH > 1 && li.rowH < 200) li.visible = (int)((c.r.bottom - c.r.top + 1) / li.rowH); else li.rowH = 0;
    if (li.visible < 1) li.visible = 1;
    return li;
}
static std::string LabelFor(const Scene& s, const Ctrl& c) {
    static const struct { const char* name; const char* label; } fixed[] = {
        { "lb_mapsel_dropdown", "Map" }, { "button_close", "Close" }, { "dropdown_listbox", "choices" }, { "p1_select", "Player 1 slot" },
    };
    for (auto& f : fixed) if (c.name == f.name) return f.label;
    if (int k = OptNumber(c.name)) { if (const Ctrl* l = ByName(s, Fmt("key%d", k))) if (!Clean(l->text).empty()) return Clean(l->text); }
    int slot = 0; std::string field;
    if (PlayerField(c.name, slot, field)) {
        const Ctrl* l = ByName(s, Fmt("p%d_%s", slot, field.c_str()));
        // the team is a label ("1"); faction and color are images (p1_faction, p1_color)
        std::string text = !l ? std::string() : l->kind == K_LABEL ? Clean(l->text) : ImageWord(*l);
        if (field == "color" && !text.compare(0, 6, "color ")) text = text.substr(6);
        if (field == "name" || field == "empty") return Fmt("Player %d", slot) + (text.empty() ? "" : ", " + text);
        return Capital(field) + (text.empty() ? "" : " " + text);
    }
    // 1. the layout's naming habit: rb_campaign -> rb_campaign_label, b_chat -> label_chat, controls_1_btn -> controls_1_label
    std::string bare = c.name; size_t us = bare.find('_'); if (us != std::string::npos && us <= 3) bare = bare.substr(us + 1);
    std::string base = RowBase(c.name);
    std::vector<std::string> names = { c.name + "_label", "label_" + bare, bare + "_label", "lbl_" + bare };
    if (!base.empty()) names.insert(names.begin(), base + "_label");
    for (const std::string& n : names) {
        const Ctrl* l = ByName(s, n);
        if (l && l->kind == K_LABEL && !Clean(l->text).empty()) return Clean(l->text);
    }
    // 2. shown labels drawn on top of the control, in reading order (not another row's value). Not for
    // lists: a dropdown opens over other rows' text.
    if (c.kind == K_LIST) return c.name.find("dropdown") != std::string::npos ? "choices" : Humanize(c.name);
    { std::string w = IconWord(s, c); if (!w.empty()) return Capital(w); }
    std::vector<const Ctrl*> on;
    for (auto& l : s.ctrls) {
        if (l.kind != K_LABEL || !l.mouse || !HasArea(l.r) || Clean(l.text).empty() || EndsWith(l.name, "_value")) continue;
        int cx = (l.r.left + l.r.right) / 2, cy = (l.r.top + l.r.bottom) / 2;
        if (Inside(c.r, cx, cy)) on.push_back(&l);
    }
    std::sort(on.begin(), on.end(), [](const Ctrl* a, const Ctrl* b) { return a->r.top != b->r.top ? a->r.top < b->r.top : a->r.left < b->r.left; });
    std::string out;
    for (auto l : on) { std::string t = Clean(l->text); if (out.find(t) == std::string::npos) { if (!out.empty()) out += ", "; out += t; } if (out.size() > 200) break; }
    if (!out.empty()) return out;
    if (c.kind == K_LIST && c.name.find("dropdown") != std::string::npos) return "choices";
    return Humanize(c.name);
}

// Scene names to spoken screen names. Unknown scenes are read from their own name.
static std::string SceneTitle(const std::string& n) {
    static const struct { const char* name; const char* title; } t[] = {
        // names the scenes are registered under at run time (seen in the log)
        { "skirmish_menu", "Skirmish" }, { "game_browser", "Game browser" }, { "pc_frontend_adv_video_options", "Advanced video options" },
        { "mp_host", "Host game" }, { "save_load_menu", "Load game" }, { "replay_menu", "Replays" }, { "ranked", "Ranked match" },
        { "dialog", "Dialog" }, { "tutorial_dialog", "Tutorial" }, { "movieplayback", "Movie" },
        { "campaign_summary", "Mission summary" }, { "research", "Research" },
        // layout file names
        { "main_menu", "Main menu" }, { "frontend_options", "Options" }, { "frontend_options_videoadv", "Advanced video options" },
        { "frontend_options_conlayout", "Controller layout" }, { "frontend_skirmish", "Skirmish setup" },
        { "frontend_campaign", "Campaign" }, { "frontend_select_campaign", "Select campaign" }, { "frontend_custom_ai", "Custom AI" },
        { "frontend_mp_browser", "Multiplayer games" }, { "frontend_mp_host", "Host game" }, { "frontend_mp_quickmatch", "Quick match" },
        { "frontend_mp_exclusions", "Exclusions" }, { "frontend_ranked", "Ranked match" }, { "frontend_leaderboard", "Leaderboards" },
        { "frontend_summary_sp", "Game summary" }, { "frontend_summary_mp", "Game summary" }, { "frontend_pw_dialog", "Password" },
        { "frontend_popup", "Dialog" }, { "frontend_manager", "Manager" }, { "ingame_menu", "Game menu" }, { "ingame_dialog", "Dialog" },
        { "loading_screen", "Loading" }, { "challenge", "Challenge" }, { "ingame_scoreboard", "Scoreboard" }, { "demo_screen", "Demo" },
    };
    for (auto& e : t) if (n == e.name) return e.title;
    return Humanize(n);
}
// In-match HUD scenes are left alone for now: menus first.
static bool MenuScene(const std::string& n) {
    // run-time names seen in a match: strategic_view, strategic_bg, construction, hud, hud_selection, hud_commands,
    // hud_tip, research, research_tip, hover_box, pip, objectives, objective_status, pc_hud_idle_builders, chat
    static const char* hud[] = { "hud", "pc_hud", "construction", "cursor", "hover_box", "strategic", "research_tip", "pip",
                                 "objective", "chat", "ingame_abilities", "ingame_commands", "ingame_chat", "ingame_console",
                                 "ingame_info", "ingame_tutorial_tip", "group_", "wait_anim", "movie", "frontend_movie",
                                 "frontend_rings", "loading_screen" };
    for (auto h : hud) if (!n.compare(0, strlen(h), h)) return false;
    return n != "tutorial";
}

// ---------- navigation (runs on the game's window thread) ----------
static HWND gameWnd;
static WNDPROC oldProc;
static bool unicodeWnd;
static const UINT kTimerId = 0x5C2A;
static UINT msgStart;

struct SceneSeen { DWORD p; DWORD since; bool shown; };
static std::vector<SceneSeen> seen;
static DWORD focusScene, focusCtrl;
static DWORD listCtrl; static int listIndex;   // the mod's row cursor in the focused list
static int listOrig;                            // the row a dropdown opened on
static DWORD opener;                            // the item that opened a dropdown, focused again when it closes
static std::string focusSceneName;
static std::vector<DWORD> lastItems;
static std::vector<std::pair<DWORD, DWORD>> lastHover; // control, state
static int clickStage = -1; static POINT clickAt; static DWORD respeakAt, quietUntil, lastClickTick;
static bool slowRespeak;                        // research: the points counter updates a little after the click
static const Ctrl* loadReady;                   // the loading screen's "click anywhere to start", while shown

struct Model { const Scene* scene = nullptr; std::vector<const Ctrl*> items; };

// ---------- research (the menu Tab opens in a match) ----------
// Scene "research": category tabs rb_land, rb_air, rb_naval, rb_structures, rb_commander; label_research_points;
// button_close; and one button per research item, named by its id (ULB_TRAINING1, ULU_ARTILLERY). An item
// button's +A0 std::string is its current texture: .../research/grid/researched_u.dds, available_u.dds or
// locked_u.dds. Hovering an item fills the "research_tip" scene: ttip_title, ttip_cost ("-" once researched),
// ttip_type ("[Stat Boost]"), ttip_descript, ttip_affects, ttip_prerequisite (shown while locked), and the
// groups g_usage_cost and g_unit_cost. One click on an available item researches it.
static bool IsResearchScene(const Scene& s) { return s.name == "research"; }
static bool IsResearchItem(const Scene& s, const Ctrl& c) {
    if (!IsResearchScene(s) || c.kind != K_BUTTON || c.name.size() < 5 || c.name[3] != '_') return false;
    for (char ch : c.name) if (!(ch >= 'A' && ch <= 'Z') && !(ch >= '0' && ch <= '9') && ch != '_') return false;
    return true;
}
static std::string ResearchState(const Ctrl& c) {
    std::string t = Str(c.p + 0xA0);
    size_t slash = t.find_last_of('/'); if (slash != std::string::npos) t = t.substr(slash + 1);
    size_t tail = t.rfind("_u.dds"); if (tail != std::string::npos) t = t.substr(0, tail);
    for (char& ch : t) if (ch == '_') ch = ' ';
    return t;
}
static int ResearchPoints(const Scene& s) { const Ctrl* l = Shown(s, "label_research_points", K_LABEL); return l ? atoi(Clean(l->text).c_str()) : 0; }
struct ResearchInfo { std::string title; int cost = -1; };
static std::vector<std::pair<std::string, ResearchInfo>> researchInfo; // by item id, learned from the tooltip
static ResearchInfo* InfoFor(const std::string& id) {
    for (auto& r : researchInfo) if (r.first == id) return &r.second;
    researchInfo.push_back({ id, ResearchInfo() }); return &researchInfo.back().second;
}
static std::string ResearchTab(const Scene& s) {
    for (auto& c : s.ctrls) { BYTE sel = 0; if (c.kind == K_RADIO && c.mouse && RB(c.p + 0x95, sel) && sel) return LabelFor(s, c) + " tab"; }
    return std::string();
}
// Columns of the research grid, left to right (each item's left edge).
static std::vector<LONG> ResearchColumns(const std::vector<const Ctrl*>& grid) {
    std::vector<LONG> cols;
    for (auto c : grid) { bool have = false; for (auto x : cols) if (abs(x - c->r.left) < 10) have = true; if (!have) cols.push_back(c->r.left); }
    std::sort(cols.begin(), cols.end());
    return cols;
}
static int ColumnOf(const std::vector<LONG>& cols, const Ctrl& c) { for (size_t i = 0; i < cols.size(); i++) if (abs(cols[i] - c.r.left) < 10) return (int)i; return -1; }
static std::string ResearchShort(const Scene& s, const Ctrl& c) {
    ResearchInfo* info = InfoFor(c.name);
    std::string st = ResearchState(c);
    std::string out = (info->title.empty() ? Humanize(c.name) : info->title) + ", " + st;
    if (st == "available" && info->cost > ResearchPoints(s)) out += ", not enough points";
    return out;
}
// Moving to an item puts the mouse on it; the tooltip that comes up is read a moment later (Tick).
static struct { DWORD ctrl = 0; std::string id, prefix, lastTitle; DWORD due = 0, giveUp = 0; bool interrupt = true; } tipWait;
static DWORD tabSwitchAt;
static void HoverResearch(const Ctrl& c, const std::string& prefix, bool interrupt) {
    POINT pt{ (c.r.left + c.r.right) / 2, (c.r.top + c.r.bottom) / 2 }; ClientToScreen(gameWnd, &pt); SetCursorPos(pt.x, pt.y);
    DWORD now = GetTickCount();
    quietUntil = now + 400;
    tipWait.ctrl = c.p; tipWait.id = c.name; tipWait.prefix = prefix; tipWait.due = now + 120; tipWait.giveUp = now + 1500; // the tooltip can take most of a second to come back tipWait.interrupt = interrupt;
}
// Appends a sentence, with a period between unless the text so far already ends in one.
static void Sentence(std::string& s, const std::string& part) {
    if (part.empty()) return;
    if (!s.empty()) { char e = s.back(); s += (e == '.' || e == '!' || e == '?') ? " " : ". "; }
    s += part;
}
static void ReadTip(const std::vector<Scene>& scenes, const Scene& research) {
    if (!tipWait.ctrl || GetTickCount() < tipWait.due) return;
    const Ctrl* c = nullptr; for (auto& x : research.ctrls) if (x.p == tipWait.ctrl && x.name == tipWait.id) c = &x;
    if (!c) { tipWait.ctrl = 0; return; }
    const Scene* tip = nullptr; for (auto& s : scenes) if (s.shown && s.name == "research_tip") tip = &s;
    auto text = [&](const char* name) { const Ctrl* l = tip ? Shown(*tip, name, K_LABEL) : nullptr; return l ? Clean(l->text) : std::string(); };
    auto group = [&](const char* name) { return tip && Shown(*tip, name, K_GROUP) != nullptr; };
    std::string title = text("ttip_title");
    bool stale = !title.empty() && title == tipWait.lastTitle && InfoFor(c->name)->title != title;
    if ((title.empty() || stale) && GetTickCount() < tipWait.giveUp) return;
    ResearchInfo* info = InfoFor(c->name);
    if (!title.empty() && !stale) { info->title = title; std::string cost = text("ttip_cost"); info->cost = isdigit((unsigned char)(cost.empty() ? 'x' : cost[0])) ? atoi(cost.c_str()) : -1; }
    std::string s = tipWait.prefix + ResearchShort(research, *c);
    if (info->cost >= 0 && ResearchState(*c) != "researched") s += Fmt(", %d points", info->cost);
    if (!title.empty() && !stale) {
        std::string type = text("ttip_type");
        if (type.size() > 2 && type.front() == '[' && type.back() == ']') type = type.substr(1, type.size() - 2);
        for (const std::string& part : { type, text("ttip_descript"), text("ttip_affects") }) Sentence(s, part);
        if (group("g_unit_cost")) Sentence(s, "Unit cost " + text("ttip_unit_mass_val") + " mass, " + text("ttip_unit_energy_val") + " energy");
        if (group("g_usage_cost")) Sentence(s, "Usage cost " + text("ttip_usage_val"));
        if (group("g_prereq")) Sentence(s, text("ttip_prerequisite"));
        tipWait.lastTitle = title;
    }
    Speak(s, tipWait.interrupt);
    tipWait.ctrl = 0;
}

static Model Build(const std::vector<Scene>& scenes) {
    DWORD now = GetTickCount();
    std::vector<SceneSeen> next;
    for (auto& s : scenes) {
        SceneSeen e{ s.p, now, s.shown };
        for (auto& o : seen) if (o.p == s.p) { e.since = (o.shown == s.shown) ? o.since : now; }
        next.push_back(e);
    }
    seen.swap(next);
    Model m; DWORD best = 0;
    for (size_t i = 0; i < scenes.size(); i++) {
        auto& s = scenes[i];
        if (!s.shown || !MenuScene(s.name)) continue;
        bool any = false;
        for (auto& c : s.ctrls) if (Interactive(c.kind) && c.mouse && HasArea(c.r)) { any = true; break; }
        if (!any) continue;
        DWORD since = seen[i].since;
        if (!m.scene || since >= best) { m.scene = &s; best = since; }
    }
    if (!m.scene) return m;
    // The layout file's own order is the logical one (main menu: Campaign .. Quit, then the side buttons);
    // screen position is not, since the side buttons sit higher than the first menu entry.
    for (auto& c : m.scene->ctrls) if (Interactive(c.kind) && c.mouse && HasArea(c.r) && !Helper(*m.scene, c)) m.items.push_back(&c);
    // Two exceptions to file order: player slots come first, by slot and then name, team, color, faction;
    // the bottom bar (Back, Launch, OK, Cancel) comes last.
    auto key = [&](const Ctrl* c) -> int {
        int idx = (int)(c - &m.scene->ctrls[0]);
        int slot = 0; std::string field;
        if (PlayerField(c->name, slot, field)) {
            int f = field == "team" ? 1 : field == "color" ? 2 : field == "faction" ? 3 : 0;
            return slot * 10 + f;
        }
        if (sscanf_s(c->name.c_str(), "p%d_select", &slot) == 1 && EndsWith(c->name, "_select")) return slot * 10 + 4;
        // a popup of choices (b_faction_dropdown_1 .. 4): in its own numbering, which is top to bottom
        { size_t d = c->name.find("_dropdown_"); if (d != std::string::npos && c->kind == K_BUTTON) return 500 + atoi(c->name.c_str() + d + 10); }
        // research items: column by column, top to bottom, after the category tabs
        if (IsResearchItem(*m.scene, *c)) return 2000 + (c->r.left / 10) * 1000 + c->r.top;
        static const char* bottom[] = { "btn_back", "b_back", "btn_launch", "b_accept", "b_ok", "btn_ok", "b_cancel", "btn_cancel", "button_close" };
        for (auto b : bottom) if (c->name == b) return 100000 + idx;
        return 1000 + idx;
    };
    std::stable_sort(m.items.begin(), m.items.end(), [&](const Ctrl* a, const Ctrl* b) { return key(a) < key(b); });
    return m;
}

static std::string Describe(const Model& m, const Ctrl& c, bool position) {
    if (IsResearchItem(*m.scene, c)) return ResearchShort(*m.scene, c);
    std::string s = LabelFor(*m.scene, c);
    std::string value = RowValue(*m.scene, c);
    bool arrows = RowArrow(*m.scene, c, false) || RowArrow(*m.scene, c, true);
    BYTE enabled = 1, selected = 0;
    if (!value.empty()) s += ", " + value;
    switch (c.kind) {
    case K_BUTTON: RB(c.p + 0x9D, enabled); s += arrows ? ", slider" : value.empty() ? ", button" : ""; break;
    case K_RADIO:
        // +95 is the selected flag of a tab; the main menu's entries are radios too but have no selection
        RB(c.p + 0x9D, enabled); RB(c.p + 0x95, selected);
        s += m.scene->name == "main_menu" ? ", button" : selected ? ", tab, selected" : ", tab";
        break;
    case K_CHECK: s += ", checkbox"; break;
    case K_SLIDER: s += ", slider"; break;
    case K_EDIT: s += ", edit"; break;
    case K_LIST: {
        ListInfo li = ReadList(c);
        s += ", list";
        int i = (c.p == listCtrl) ? listIndex : li.current;
        if (li.rows.empty()) s += ", empty";
        else if (i >= 0 && i < (int)li.rows.size()) s += ", " + li.rows[i] + Fmt(", %d of %d", i + 1, (int)li.rows.size());
        break;
    }
    default: break;
    }
    if (!enabled) s += ", unavailable";
    if (position && c.kind != K_LIST) {
        for (size_t i = 0; i < m.items.size(); i++) if (m.items[i]->p == c.p) { s += Fmt(", %d of %d", (int)i + 1, (int)m.items.size()); break; }
    }
    return s;
}

static void Dump(const std::vector<Scene>& scenes) {
    Log(Fmt("DUMP %d scenes, keyboard focus %08X", (int)scenes.size(), [] { DWORD f = 0; RD(kKeyboardFocus, f); return f; }()));
    RECT cr{}; if (gameWnd) GetClientRect(gameWnd, &cr);
    Log(Fmt("DUMP client %dx%d", cr.right, cr.bottom));
    for (auto& s : scenes) {
        Log(Fmt("SCENE %08X '%s' shown=%d controls=%d", s.p, s.name.c_str(), s.shown, (int)s.ctrls.size()));
        for (auto& c : s.ctrls) {
            std::string line = Fmt("  %08X %-10s %-32s m=%d [%d,%d %d,%d]", c.p, KindName(c.kind), c.name.c_str(), c.mouse, c.r.left, c.r.top, c.r.right, c.r.bottom);
            if (c.kind == K_LABEL) line += " \"" + Clean(c.text) + "\"";
            BYTE raw[0xC0]; int n = RBytes(c.p, raw, sizeof raw);
            if (n == sizeof raw && c.kind != K_IMAGE) {
                line += " |";
                for (int o = 0x74; o < 0xC0; o += 4) line += Fmt(" %02X:%08X", o, *(DWORD*)(raw + o));
                line += Fmt(" 04:%02X", raw[4]);
            }
            Log(line);
        }
    }
}

static bool IsDialog(const std::string& n) { return n.find("dialog") != std::string::npos || n.find("popup") != std::string::npos; }
// Labels that name no item: a dialog's message, a screen's headings.
static std::string LooseText(const Model& m) {
    std::vector<std::string> owned;
    for (auto i : m.items) owned.push_back(LabelFor(*m.scene, *i));
    std::string s;
    for (auto& c : m.scene->ctrls) {
        if (c.kind != K_LABEL || !c.mouse || !HasArea(c.r)) continue;
        std::string t = Clean(c.text); if (t.empty()) continue;
        bool mine = false; for (auto& o : owned) if (o.find(t) != std::string::npos) mine = true;
        if (!mine && s.find(t) == std::string::npos) s += t + ". ";
    }
    return s;
}
static void SpeakFocus(const Model& m, bool withScene) {
    const Ctrl* c = nullptr;
    for (auto i : m.items) if (i->p == focusCtrl) c = i;
    std::string s;
    if (withScene) s = SceneTitle(m.scene->name) + ". ";
    if (withScene && IsDialog(m.scene->name)) s += LooseText(m);
    if (withScene && IsResearchScene(*m.scene)) s = Fmt("Research, %d points available, ", ResearchPoints(*m.scene)) + ResearchTab(*m.scene) + ". ";
    if (c && IsResearchItem(*m.scene, *c)) { HoverResearch(*c, s, GetTickCount() - tabSwitchAt > 1500); return; }
    if (c) s += Describe(m, *c, true);
    Speak(s);
}

static void ReadScreen(const Model& m) {
    std::vector<const Ctrl*> labels;
    for (auto& c : m.scene->ctrls) if (c.kind == K_LABEL && c.mouse && HasArea(c.r) && !Clean(c.text).empty()) labels.push_back(&c);
    std::stable_sort(labels.begin(), labels.end(), [](const Ctrl* a, const Ctrl* b) { return abs(a->r.top - b->r.top) > 6 ? a->r.top < b->r.top : a->r.left < b->r.left; });
    std::string s = SceneTitle(m.scene->name);
    for (auto l : labels) s += ". " + Clean(l->text);
    Speak(s);
}

// After a click the focused item is read again if what it says changed (a value, a checkbox, a tab).
static std::string clickDesc;
static DWORD clickScene, clickFocus;
static void Click(const Ctrl& c, const std::string& before) {
    clickDesc = before; clickScene = focusScene; clickFocus = focusCtrl;
    clickAt = { (c.r.left + c.r.right) / 2, (c.r.top + c.r.bottom) / 2 };
    clickStage = 0;
    Log(Fmt("CLICK %s '%s' at %d,%d", KindName(c.kind), c.name.c_str(), clickAt.x, clickAt.y));
}
static void ClickStep() {
    if (clickStage < 0) return;
    POINT pt = clickAt; ClientToScreen(gameWnd, &pt);
    INPUT in{}; in.type = INPUT_MOUSE;
    if (clickStage == 0) { SetCursorPos(pt.x, pt.y); }
    else if (clickStage == 1) { SetCursorPos(pt.x, pt.y); in.mi.dwFlags = MOUSEEVENTF_LEFTDOWN; SendInput(1, &in, sizeof in); }
    else if (clickStage == 2) { in.mi.dwFlags = MOUSEEVENTF_LEFTUP; SendInput(1, &in, sizeof in); respeakAt = GetTickCount() + (slowRespeak ? 900 : 350); slowRespeak = false; quietUntil = GetTickCount() + 300; lastClickTick = GetTickCount(); }
    clickStage = clickStage >= 2 ? -1 : clickStage + 1;
}

static void MatchTick(const std::vector<Scene>& scenes);
// Each screen remembers its last focused item (back on the main menu, Skirmish is where you were).
static std::vector<std::pair<std::string, DWORD>> remembered;
static void Remember() {
    if (!focusScene || !focusCtrl) return;
    for (auto& r : remembered) if (r.first == focusSceneName) { r.second = focusCtrl; return; }
    remembered.push_back({ focusSceneName, focusCtrl });
}
static void Tick() {
    ClickStep();
    auto scenes = ReadScenes();
    // Development log: which scenes are shown, whenever that changes, and a heartbeat once a minute.
    static std::string lastShown; static DWORD beat;
    std::string shown; for (auto& s : scenes) if (s.shown) shown += s.name + Fmt("(%d) ", (int)s.ctrls.size());
    if (shown != lastShown) { lastShown = shown; Log(Fmt("SHOWN %d scenes: %s", (int)scenes.size(), shown.c_str())); }
    if (GetTickCount() - beat > 60000) { beat = GetTickCount(); Log("TICK alive"); }
    // Loading screen: "Loading" and the tip when it comes up; when the game waits for a click to start,
    // that is said and Enter does it (see OnKey).
    static bool loadSaid, readySaid;
    loadReady = nullptr;
    const Scene* load = nullptr;
    for (auto& s : scenes) if (s.shown && s.name == "loading_screen") load = &s;
    if (load) {
        const Ctrl* tip = Shown(*load, "label_tip", K_LABEL);
        if (!loadSaid) { loadSaid = true; Speak("Loading" + (tip ? ". " + Clean(tip->text) : std::string())); }
        static Ctrl readyCtrl;
        if (const Ctrl* ready = Shown(*load, "label_load_complete", K_LABEL)) {
            readyCtrl = *ready; loadReady = &readyCtrl;
            if (!readySaid) { readySaid = true; Speak("Loading complete. Press Enter to start", false); }
        }
    } else loadSaid = readySaid = false;
    MatchTick(scenes);
    Model m = Build(scenes);
    if (!m.scene) {
        if (focusScene) { Remember(); focusScene = 0; focusSceneName.clear(); focusCtrl = 0; lastItems.clear(); Log("FOCUS none"); }
        return;
    }
    std::vector<DWORD> items; for (auto i : m.items) items.push_back(i->p);
    bool sceneChanged = m.scene->p != focusScene || m.scene->name != focusSceneName;
    if (sceneChanged) {
        Remember();
        focusScene = m.scene->p; focusSceneName = m.scene->name;
        focusCtrl = items.empty() ? 0 : items[0];
        for (auto& r : remembered) if (r.first == focusSceneName && std::find(items.begin(), items.end(), r.second) != items.end()) focusCtrl = r.second;
        // Research opens on the grid (the item last visited, else the first), not on the category tabs.
        if (IsResearchScene(*m.scene)) {
            bool onGrid = false; for (auto i : m.items) if (i->p == focusCtrl && IsResearchItem(*m.scene, *i)) onGrid = true;
            if (!onGrid) for (auto i : m.items) if (IsResearchItem(*m.scene, *i)) { focusCtrl = i->p; break; }
        }
        opener = 0; tipWait.ctrl = 0;
        Log(Fmt("FOCUS scene '%s' items=%d", m.scene->name.c_str(), (int)items.size()));
        // Development aid: the first time each screen comes up, everything the mod can see is logged.
        static std::vector<std::string> dumped;
        if (std::find(dumped.begin(), dumped.end(), m.scene->name) == dumped.end()) { dumped.push_back(m.scene->name); Dump(scenes); }
        SpeakFocus(m, true);
    } else if (items != lastItems) {
        // A list that just appeared (a dropdown) takes the focus; when it goes, the item that opened it
        // gets the focus back.
        const Ctrl* fresh = nullptr; const Ctrl* firstNew = nullptr;
        for (auto i : m.items) if (std::find(lastItems.begin(), lastItems.end(), i->p) == lastItems.end()) {
            if (!firstNew) firstNew = i;
            if (i->kind == K_LIST) fresh = i;
        }
        // Entries a click just revealed (the main menu's sub-menus) take the focus. (Not a research
        // category switch: that is handled below, once the new grid is up.)
        if (tabSwitchAt) {
        } else if (!fresh && firstNew && GetTickCount() - lastClickTick < 1500) {
            opener = focusCtrl; focusCtrl = firstNew->p;
            SpeakFocus(m, false);
        } else if (fresh) {
            opener = focusCtrl; focusCtrl = fresh->p;
            // Start on the row the opener shows as its value, else on the list's own highlight.
            ListInfo li = ReadList(*fresh);
            std::string value;
            for (auto i : m.items) if (i->p == opener) value = RowValue(*m.scene, *i);
            listCtrl = fresh->p; listIndex = li.current >= 0 && li.current < (int)li.rows.size() ? li.current : 0;
            for (size_t r = 0; r < li.rows.size(); r++) if (!value.empty() && li.rows[r] == value) listIndex = (int)r;
            listOrig = listIndex;
            SpeakFocus(m, false);
        } else if (std::find(items.begin(), items.end(), focusCtrl) == items.end()) {
            bool back = opener && std::find(items.begin(), items.end(), opener) != items.end();
            focusCtrl = back ? opener : items.empty() ? 0 : items[0];
            opener = 0;
            SpeakFocus(m, false);
        }
    }
    if (listCtrl != focusCtrl) {
        listCtrl = focusCtrl; listIndex = 0;
        for (auto i : m.items) if (i->p == focusCtrl && i->kind == K_LIST) { ListInfo li = ReadList(*i); listIndex = li.current >= 0 && li.current < (int)li.rows.size() ? li.current : 0; }
    }
    lastItems = items;
    // A control the mouse lights up becomes the spoken focus, but only when the mouse itself moved: after
    // the mod's own clicks the pointer is left over some other control.
    static POINT lastCursor; POINT cur{}; GetCursorPos(&cur);
    bool mouseMoved = (cur.x != lastCursor.x || cur.y != lastCursor.y) && clickStage < 0 && GetTickCount() >= quietUntil;
    lastCursor = cur;
    std::vector<std::pair<DWORD, DWORD>> hover;
    for (auto i : m.items) {
        DWORD st = 0; BYTE b = 0;
        if (i->kind == K_BUTTON || i->kind == K_RADIO) { RD(i->p + 0x98, st); }
        else if (i->kind == K_CHECK) { RD(i->p + 0x9C, st); }
        hover.push_back({ i->p, st });
        bool was = false; for (auto& h : lastHover) if (h.first == i->p && h.second != 0) was = true;
        if (st != 0 && st < 4 && !was && i->p != focusCtrl && !sceneChanged && mouseMoved) { focusCtrl = i->p; SpeakFocus(m, false); }
        (void)b;
    }
    lastHover.swap(hover);
    if (IsResearchScene(*m.scene)) {
        // After a category switch the new grid's first item is read (after the tab's name).
        if (tabSwitchAt && clickStage < 0 && GetTickCount() - tabSwitchAt > 450) {
            tabSwitchAt = GetTickCount() - 1000; respeakAt = 0;  // still counts as "just switched" for SpeakFocus
            for (auto i : m.items) if (IsResearchItem(*m.scene, *i)) { focusCtrl = i->p; break; }
            SpeakFocus(m, false);
            tabSwitchAt = 0;
        }
        ReadTip(scenes, *m.scene);
    }
    if (respeakAt && GetTickCount() >= respeakAt) {
        respeakAt = 0;
        if (!sceneChanged && m.scene->p == clickScene) for (auto i : m.items) if (i->p == focusCtrl && i->p == clickFocus) {
            std::string d = Describe(m, *i, false);
            if (d != clickDesc) Speak(IsResearchItem(*m.scene, *i) ? d + Fmt(", %d points left", ResearchPoints(*m.scene)) : d);
        }
    }
}

// ---------- in a match ----------
static const Scene* FindShown(const std::vector<Scene>& scenes, const char* name) {
    for (auto& s : scenes) if (s.shown && s.name == name) return &s;
    return nullptr;
}
// The HUD's top bar: label_mass_val "1869", label_mass_rate "(+1)", label_energy_val, label_energy_rate,
// label_research_val, label_unitcap_val "2/500", label_clock.
static std::string HudText(const Scene& hud, const char* name) { const Ctrl* l = Shown(hud, name, K_LABEL); return l ? Clean(l->text) : std::string(); }
static std::string Rate(std::string r) {
    r.erase(std::remove(r.begin(), r.end(), '('), r.end()); r.erase(std::remove(r.begin(), r.end(), ')'), r.end());
    if (!r.empty() && r[0] == '+') return "plus " + r.substr(1);
    if (!r.empty() && r[0] == '-') return "minus " + r.substr(1);
    return r;
}
static std::string Resources(const Scene& hud) {
    std::string units = HudText(hud, "label_unitcap_val"); size_t slash = units.find('/');
    if (slash != std::string::npos) units = units.substr(0, slash) + " of " + units.substr(slash + 1);
    return "Mass " + HudText(hud, "label_mass_val") + ", " + Rate(HudText(hud, "label_mass_rate")) +
           ". Energy " + HudText(hud, "label_energy_val") + ", " + Rate(HudText(hud, "label_energy_rate")) +
           ". Research points " + HudText(hud, "label_research_val") + ". Units " + units;
}
// Development aid: Ctrl+F11 runs %LOCALAPPDATA%\SupCom2 Access\test.lua (lines joined with spaces, so no
// -- comments and no semicolons) and speaks what it LOGs with the SC2A| prefix.
static void RunTestLua() {
    // test.lua is looked for next to the mod (the game's bin folder) first, then in the data folder.
    HANDLE f = CreateFileW((dllDir + L"test.lua").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) f = CreateFileW((dataDir + L"test.lua").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) { Speak("No test.lua"); return; }
    char buf[8192]; DWORD n = 0; ReadFile(f, buf, sizeof buf - 1, &n, nullptr); CloseHandle(f); buf[n] = 0;
    std::string code; for (DWORD i = 0; i < n; i++) { char c = buf[i]; code += (c == '\r' || c == '\n' || c == '\t') ? ' ' : c; }
    Log("LUA> " + code);
    auto r = LuaCall(code);
    std::string all; for (auto& s : r) { Log("LUA< " + s); if (all.size() < 400) all += s + ". "; }
    Speak(r.empty() ? "No reply" : all);
}
// ---------- build mode (B in a match) ----------
// B runs buildmode.lua's ToggleBuildMode; in build mode a letter calls UIBuildUnit(blueprint, count) with
// the blueprint buildmodedata.lua gives the selected builder for that key and construction tab, 1 to 5
// switch the tab (construction.lua SetCurrentTechTab), and a key with nothing behind it plays the sound
// cue UI_Menu_Error_01 (built with the Sound constructor, so that is what gets wrapped). Leaving build mode runs the toggle twice\r
// (OnKeyboardFocusChange), so on and off are said only when the state really changes. Once per match (the UI Lua state is new each game) the mod wraps those four
// functions so each reports what happened with LOG('SC2A|EV|...'), which Tick speaks:
// "Build mode, Basic. A Air Factory, E Energy Generator, ..." (keys whose unit research has not unlocked
// yet are called locked), "Mass Extractor", "Advanced. ...", "Not available", "Build mode off" and
// "Select a builder first". The selection is reported too (gamemain_pc.lua OnSelectionChanged):
// "Commander", "2 Engineers", "Nothing selected".
static const char* kBuildHookLua =
    "if not __sc2a_hooked then __sc2a_hooked = true "
    "local bm = import('/lua/ui/game/buildmode.lua') "
    "local con = import('/lua/ui/game/construction.lua') "
    "local tabs = { 'Basic', 'Advanced', 'Experimental', 'Tab 4', 'Templates' } "
    "local function say(s) LOG('SC2A|EV|' .. s) end "
    "local function name(id) local bp = GetUnitBlueprintByName(id) "
    "if bp and bp.General and bp.General.UnitName then return LOC(bp.General.UnitName) end "
    "if bp and bp.Description then return LOC(bp.Description) end return tostring(id) end "
    "local function keys() local sel = GetSelectedUnits() if not sel or not sel[1] then return '' end "
    "local d = import('/lua/ui/game/buildmodedata.lua').buildModeKeys[sel[1]:GetBlueprint().BlueprintId] "
    "local tab = con.GetCurrentTechTab() if not d or not tab or not d[tab] then return '' end "
    "local orders, toggles, cats = GetUnitCommandData(sel) local can = {} "
    "if cats then for i, id in EntityCategoryGetUnitList(cats) do can[id] = true end end "
    "local list = {} for k, id in d[tab] do table.insert(list, k) end table.sort(list) "
    "local s = '' for i, k in list do local id = d[tab][k] s = s .. k .. ' ' .. name(id) "
    "if not can[id] then s = s .. ' locked' end s = s .. ', ' end return s end "
    "local function tabname() local t = con.GetCurrentTechTab() return tabs[t] or ('Tab ' .. tostring(t)) end "
    "local oldToggle = bm.ToggleBuildMode "
    "__sc2a_bm = false "
    "bm.ToggleBuildMode = function() local was = bm.IsInBuildMode() oldToggle() local now = bm.IsInBuildMode() "
    "if now ~= __sc2a_bm then __sc2a_bm = now "
    "if now then say('Build mode, ' .. tabname() .. '. ' .. keys()) else say('Build mode off') end "
    "elseif not now and not was then say('Select a builder first') end end "
    "local oldTab = con.SetCurrentTechTab "
    "con.SetCurrentTechTab = function(t) local r = oldTab(t) say(tabname() .. '. ' .. keys()) return r end "
    "local oldBuild = UIBuildUnit "
    "UIBuildUnit = function(id, count) local s = name(id) if count and count > 1 then s = s .. ', ' .. count end "
    "say(s) return oldBuild(id, count) end "
    "local oldSound = Sound "
    "Sound = function(t) if type(t) == 'table' and t.Cue == 'UI_Menu_Error_01' then say('Not available') end "
    "return oldSound(t) end "
    "__sc2a_buildkey = function(key, count) local sel = GetSelectedUnits() "
    "if not sel or not sel[1] then say('Nothing selected') return end "
    "local tab = con.GetCurrentTechTab() "
    "if tab == 5 then con.HandleBuildModeKey(string.byte(key)) return end "
    "local d = import('/lua/ui/game/buildmodedata.lua').buildModeKeys[sel[1]:GetBlueprint().BlueprintId] "
    "local orders, toggles, cats = GetUnitCommandData(sel) local can = {} "
    "if cats then for i, id in EntityCategoryGetUnitList(cats) do can[id] = true end end "
    "local id = nil if d and tab and d[tab] then id = d[tab][key] end "
    "if (not id or not can[id]) and d then id = d[key] end "
    "if not id or not can[id] then say('Not available') return end "
    "UIBuildUnit(id, count) end "
    "local gpc = import('/lua/ui/game/gamemain_pc.lua') "
    "if gpc.OnSelectionChanged then local oldSel = gpc.OnSelectionChanged "
    "gpc.OnSelectionChanged = function(o, n, a, r) oldSel(o, n, a, r) "
    "local counts = {} local order = {} "
    "for i, u in n or {} do local id = u:GetBlueprint().BlueprintId "
    "if not counts[id] then counts[id] = 0 table.insert(order, id) end counts[id] = counts[id] + 1 end "
    "local s = '' for i, id in order do if s ~= '' then s = s .. ', ' end "
    "local nm = name(id) if counts[id] > 1 then nm = counts[id] .. ' ' .. nm if string.sub(nm, -1) ~= 's' then nm = nm .. 's' end end "
    "s = s .. nm end "
    "if s == '' then if o and table.getn(o) > 0 then say('Nothing selected') end else say(s) end end end "
    "LOG('SC2A|hooked') end";
static void MatchTick(const std::vector<Scene>& scenes) {
    static DWORD lastHook;
    if (FindShown(scenes, "hud") && GetTickCount() - lastHook > 3000) {
        lastHook = GetTickCount();
        for (auto& r : LuaCall(kBuildHookLua)) Log("BUILD hooks installed (" + r + ")");
    }
    std::vector<std::string> ev;
    { std::lock_guard<std::mutex> g(eventLock); ev.swap(luaEvents); }
    for (size_t i = 0; i < ev.size(); i++) { Log("EVENT " + ev[i]); Speak(Clean(ev[i]), i == 0); }
}
static bool DepositKey(WPARAM vk);
static bool MatchKey(const std::vector<Scene>& scenes, const Model& m, WPARAM vk) {
    const Scene* hud = FindShown(scenes, "hud");
    if (!hud) return false;
    if (vk == VK_F2) { Speak(Resources(*hud)); return true; }
    if (m.scene) return false;   // a menu that is open (research, the game menu) has the other keys
    // In build mode the letters go to the mod: the game's own hotkeys (R repair, W zoom out, ...) take
    // some letters before build mode sees them, so a building on such a key could not be picked. The mod
    // asks whether build mode is on and, if so, does what build mode would: __sc2a_buildkey (installed with
    // the build hooks) finds the building for the selected builder, tab and key and calls UIBuildUnit, or
    // says "Not available". Shift builds 5 and Ctrl 25, as in the game. Alt combinations stay the game's.
    if (vk >= 'A' && vk <= 'Z' && vk != 'B' && GetKeyState(VK_MENU) >= 0) {   // B still leaves build mode
        auto r = LuaCall("if __sc2a_buildkey and import('/lua/ui/game/buildmode.lua').IsInBuildMode() then LOG('SC2A|B|1') end");
        Log(Fmt("BUILDKEY %c build mode %s", (char)vk, r.empty() ? "off" : "on"));
        if (!r.empty()) {
            int count = GetKeyState(VK_SHIFT) < 0 ? 5 : GetKeyState(VK_CONTROL) < 0 ? 25 : 1;
            LuaCall(Fmt("__sc2a_buildkey('%c', %d)", (char)vk, count));
            return true;
        }
    }
    return DepositKey(vk);
}

// True when the key was used by the mod and must not reach the game.
static bool OnKey(WPARAM vk) {
    bool ctrl = GetKeyState(VK_CONTROL) < 0, shift = GetKeyState(VK_SHIFT) < 0;
    auto scenes = ReadScenes();
    if (vk == VK_F12 && ctrl) { Dump(scenes); Speak("Menus written to the log"); return true; }
    if (loadReady && (vk == VK_RETURN || vk == VK_SPACE)) { Click(*loadReady, std::string()); loadReady = nullptr; return true; }
    if (vk == VK_F11 && ctrl) { RunTestLua(); return true; }
    Model m = Build(scenes);
    if (MatchKey(scenes, m, vk)) return true;
    if (!m.scene || m.scene->p != focusScene) return false;
    DWORD kf = 0; RD(kKeyboardFocus, kf); DWORD kvt = 0; bool typing = kf && RD(kf, kvt) && KindOf(kvt) == K_EDIT;
    int idx = -1; for (size_t i = 0; i < m.items.size(); i++) if (m.items[i]->p == focusCtrl) idx = (int)i;
    int n = (int)m.items.size();
    auto moveTo = [&](int i) { if (n == 0) return; i = (i % n + n) % n; focusCtrl = m.items[i]->p; SpeakFocus(m, false); };
    // In a list, Up, Down, Home, End and Page keys move through its rows (scrolled into view by setting
    // its first shown row, +D8), and Enter clicks the row. Tab leaves the list.
    if (idx >= 0 && m.items[idx]->kind == K_LIST && !typing) {
        const Ctrl& c = *m.items[idx];
        ListInfo li = ReadList(c);
        int rows = (int)li.rows.size(), to = listIndex;
        switch (vk) {
        case VK_DOWN: to++; break; case VK_UP: to--; break;
        case VK_HOME: to = 0; break; case VK_END: to = rows - 1; break;
        case VK_NEXT: to += li.visible; break; case VK_PRIOR: to -= li.visible; break;
        case VK_RETURN: case VK_SPACE: {
            if (rows == 0 || li.rowH <= 0) return true;
            int top = li.top;
            if (listIndex < top || listIndex >= top + li.visible) { top = listIndex; WD(c.p + 0xD8, top); }
            Ctrl row = c;
            row.r.top = c.r.top + (LONG)((listIndex - top) * li.rowH);
            row.r.bottom = row.r.top + (LONG)li.rowH;
            Click(row, Describe(m, c, false));
            Log(Fmt("LIST pick %d '%s'", listIndex, listIndex < rows ? li.rows[listIndex].c_str() : ""));
            return true;
        }
        case VK_ESCAPE:
            // Close a dropdown without changing it: pick the row it opened on.
            if (!opener) return false;
            listIndex = listOrig; return OnKey(VK_RETURN);
        default: to = -999; break;
        }
        if (to != -999) {
            if (rows == 0) { Speak("empty"); return true; }
            to = to < 0 ? 0 : to >= rows ? rows - 1 : to;
            listIndex = to; listCtrl = c.p;
            if (to < li.top) WD(c.p + 0xD8, to);
            else if (to >= li.top + li.visible) WD(c.p + 0xD8, to - li.visible + 1);
            Speak(li.rows[to] + Fmt(", %d of %d", to + 1, rows));
            return true;
        }
    }
    // Research grid: Up and Down go through the items column by column, Left and Right jump to the nearest
    // item in the next column, Page Up and Page Down switch category. Tab is left to the game (it closes the menu).
    if (IsResearchScene(*m.scene)) {
        if (vk == VK_TAB) return false;
        std::vector<const Ctrl*> grid; for (auto i : m.items) if (IsResearchItem(*m.scene, *i)) grid.push_back(i);
        std::vector<LONG> cols = ResearchColumns(grid);
        int gi = -1; for (size_t i = 0; i < grid.size(); i++) if (grid[i]->p == focusCtrl) gi = (int)i;
        // Page Up / Page Down step through the categories; the number keys 1 to 5 above the letters pick one.
        if (vk == VK_PRIOR || vk == VK_NEXT || (vk >= '1' && vk <= '9')) {
            std::vector<const Ctrl*> tabs; int sel = 0;
            for (auto& c : m.scene->ctrls) if (c.kind == K_RADIO && c.mouse && HasArea(c.r)) { BYTE s = 0; RB(c.p + 0x95, s); if (s) sel = (int)tabs.size(); tabs.push_back(&c); }
            if (tabs.empty()) return true;
            int to = vk == VK_NEXT ? (sel + 1) % (int)tabs.size() : vk == VK_PRIOR ? (sel - 1 + (int)tabs.size()) % (int)tabs.size() : (int)(vk - '1');
            if (to >= (int)tabs.size()) return false;    // a number with no category: the game's
            if (to == sel) { Speak(LabelFor(*m.scene, *tabs[to]) + ", already selected"); return true; }
            Speak(LabelFor(*m.scene, *tabs[to]));
            Click(*tabs[to], std::string());
            clickFocus = 0; tabSwitchAt = GetTickCount(); tipWait.ctrl = 0;
            return true;
        }
        const Ctrl* to = nullptr; bool sayColumn = false;
        if (!grid.empty()) switch (vk) {
        case VK_DOWN: to = grid[gi < 0 ? 0 : std::min(gi + 1, (int)grid.size() - 1)]; break;
        case VK_UP: to = grid[gi < 0 ? 0 : std::max(gi - 1, 0)]; break;
        case VK_HOME: to = grid.front(); break;
        case VK_END: to = grid.back(); break;
        case VK_LEFT: case VK_RIGHT: {
            if (gi < 0) { to = grid.front(); break; }
            int col = ColumnOf(cols, *grid[gi]) + (vk == VK_RIGHT ? 1 : -1);
            if (col < 0 || col >= (int)cols.size()) { to = grid[gi]; break; }
            int cy = (grid[gi]->r.top + grid[gi]->r.bottom) / 2, best = INT_MAX;
            for (auto c : grid) if (ColumnOf(cols, *c) == col) { int d = abs((c->r.top + c->r.bottom) / 2 - cy); if (d < best) { best = d; to = c; } }
            sayColumn = true;
            break;
        }
        default: break;
        }
        if (to) {
            int from = gi < 0 ? -1 : ColumnOf(cols, *grid[gi]), now = ColumnOf(cols, *to);
            if (now != from) sayColumn = true;
            focusCtrl = to->p;
            HoverResearch(*to, sayColumn ? Fmt("Column %d, ", now + 1) : std::string(), true);
            return true;
        }
    }
    switch (vk) {
    case VK_DOWN: moveTo(idx < 0 ? 0 : idx + 1); return true;
    case VK_UP: moveTo(idx < 0 ? n - 1 : idx - 1); return true;
    case VK_TAB: if (typing) return false; moveTo(idx < 0 ? 0 : idx + (shift ? -1 : 1)); return true;
    case VK_HOME: if (typing) return false; moveTo(0); return true;
    case VK_END: if (typing) return false; moveTo(n - 1); return true;
    case VK_RETURN: case VK_SPACE:
        if (typing) return false;
        if (idx >= 0) { Click(*m.items[idx], Describe(m, *m.items[idx], false)); slowRespeak = IsResearchItem(*m.scene, *m.items[idx]); }
        return true;
    case VK_LEFT: case VK_RIGHT: {
        if (typing || idx < 0) return false;
        const Ctrl* arrow = RowArrow(*m.scene, *m.items[idx], vk == VK_RIGHT);
        if (!arrow) return false;
        Click(*arrow, Describe(m, *m.items[idx], false));
        return true;
    }
    case VK_ESCAPE: {
        // The PC menus ignore Escape; it presses the screen's Back or Cancel button instead. While a
        // popup of choices is open (the faction icons), Escape presses the button that opened it, which
        // closes it unchanged.
        if (typing) return false;
        if (opener) for (auto i : m.items) if (i->p == opener) { Click(*i, std::string()); return true; }
        for (auto i : m.items) {
            std::string n = i->name;
            if (n == "btn_back" || n == "b_back" || n == "b_cancel" || n == "btn_cancel" || n == "btn_close" || n == "button_close") {
                Speak(LabelFor(*m.scene, *i)); Click(*i, std::string()); return true;
            }
        }
        return false;
    }
    case VK_F2: ReadScreen(m); return true;
    case VK_F3: if (idx >= 0) SpeakFocus(m, true); return true;
    }
    return false;
}

// Keys go to whichever child window of the game frame has the focus, so they are read with a message hook on
// the game's window thread rather than in the frame's window procedure. A key the mod takes is kept from
// the game whole: its down, the character it typed, and its up (each turned into WM_NULL).
static HHOOK msgHook;
static LRESULT CALLBACK GetMsgHook(int code, WPARAM removed, LPARAM lp) {
    MSG* m = (MSG*)lp;
    if (code == HC_ACTION && removed == PM_REMOVE && m) {
        static WPARAM takenKey; static bool takenChar;
        if (m->message == WM_KEYDOWN || m->message == WM_SYSKEYDOWN) {
            if (OnKey(m->wParam)) { takenKey = m->wParam; takenChar = m->wParam == VK_RETURN || m->wParam == VK_SPACE || m->wParam == VK_TAB; m->message = WM_NULL; }
        } else if (m->message == WM_CHAR && takenChar) { takenChar = false; m->message = WM_NULL; }
        else if ((m->message == WM_KEYUP || m->message == WM_SYSKEYUP) && takenKey && m->wParam == takenKey) { takenKey = 0; m->message = WM_NULL; }
    }
    return CallNextHookEx(msgHook, code, removed, lp);
}
static LRESULT CALLBACK HookProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == msgStart) {
        SetTimer(h, kTimerId, 50, nullptr);
        if (!msgHook) msgHook = SetWindowsHookExW(WH_GETMESSAGE, GetMsgHook, nullptr, GetCurrentThreadId());
        Log(Fmt("Timer and key hook started on the game window thread (hook %s)", msgHook ? "ok" : "failed"));
        return 0;
    }
    if (msg == WM_TIMER && wp == kTimerId) { Tick(); return 0; }
    return unicodeWnd ? CallWindowProcW(oldProc, h, msg, wp, lp) : CallWindowProcA(oldProc, h, msg, wp, lp);
}

// ---------- resource deposits (Page Up / Page Down / Home in a match) ----------
// The map's deposits are markers in its _save.lua (SessionGetScenarioInfo().save), for example
// ['Mass 01'] = { type = STRING('Mass'), resource = BOOLEAN(true), position = VECTOR3(379, 216.13, 494) }.
// The UI Lua loads that file with doscript into a table of its own (with STRING, FLOAT, VECTOR3 and the
// other constructors defined there) and LOGs every resource marker plus the camera's focus. The list is
// sorted by distance from where the camera looked when it was made (x east, z south on the map). It is
// made again on the first Page key after 30 seconds without one.
struct Deposit { std::string type; float x = 0, y = 0, z = 0, dist = 0; };
static std::vector<Deposit> deposits;
static float depRefX, depRefZ;
static int depIndex = -1;
static DWORD depUsed;
static const char* kDepositLua =
    "local si = SessionGetScenarioInfo() "
    "local env = { STRING = function(s) return s end, FLOAT = function(x) return x end, BOOLEAN = function(b) return b end, "
    "VECTOR3 = function(x, y, z) return { x, y, z } end, QUATERNION = function(a, b, c, d) return { a, b, c, d } end, "
    "RECTANGLE = function(a, b, c, d) return { a, b, c, d } end, GROUP = function(t) return t end } "
    "if si and si.save and pcall(doscript, si.save, env) and env.Scenario then "
    "for name, m in env.Scenario.MasterChain._MASTERCHAIN_.Markers do "
    "if (m.resource or m.type == 'Mass') and m.position then "
    "LOG('SC2A|D|' .. tostring(m.type) .. '|' .. m.position[1] .. '|' .. m.position[2] .. '|' .. m.position[3]) end end end "
    "local f = GetCamera('WorldCamera'):GetFocusPosition() "
    "LOG('SC2A|F|' .. f[1] .. '|' .. f[2] .. '|' .. f[3])";
static std::vector<std::string> Split(const std::string& s, char sep) {
    std::vector<std::string> out; size_t a = 0;
    for (size_t b; (b = s.find(sep, a)) != std::string::npos; a = b + 1) out.push_back(s.substr(a, b - a));
    out.push_back(s.substr(a)); return out;
}
static bool LoadDeposits() {
    deposits.clear(); bool focus = false;
    for (auto& line : LuaCall(kDepositLua)) {
        auto f = Split(line, '|');
        if (f.size() == 5 && f[0] == "D") { Deposit d; d.type = f[1]; d.x = (float)atof(f[2].c_str()); d.y = (float)atof(f[3].c_str()); d.z = (float)atof(f[4].c_str()); deposits.push_back(d); }
        else if (f.size() == 4 && f[0] == "F") { depRefX = (float)atof(f[1].c_str()); depRefZ = (float)atof(f[3].c_str()); focus = true; }
    }
    for (auto& d : deposits) d.dist = sqrtf((d.x - depRefX) * (d.x - depRefX) + (d.z - depRefZ) * (d.z - depRefZ));
    std::stable_sort(deposits.begin(), deposits.end(), [](const Deposit& a, const Deposit& b) { return a.dist < b.dist; });
    Log(Fmt("DEPOSITS %d from %.0f,%.0f (camera %s)", (int)deposits.size(), depRefX, depRefZ, focus ? "read" : "not read"));
    return !deposits.empty();
}
// Mass extractors standing on deposits. The UI Lua has no area query (GetUnitsInRect is sim-only), but
// the UI session, CWldSession at [018CA63C], keeps every entity it knows in a std::map<int, UserEntity*> at
// +5C (head node at +60, count at +64; node: left +0, parent +4, right +8, key +C, entity +10, isnil +15;
// see GetUnitById at 00A46CE0). Units are the entries whose vtable is UserUnit's (013A094C). Your own units
// have ids from 0; other armies' units are known only through intel and have ids like 0x30100003. The mod
// collects the unit ids and hands them to Lua, which asks GetUnitById for each one's category, position
// and army. An enemy extractor never seen is not known, and the deposit is then called open.
// Owner: GetFocusArmy() is you, IsAlly an ally, anyone else an enemy.
static const DWORD kSession = 0x018CA63C, kUserUnitVtable = 0x013A094C;
struct Extractor { float x, z; std::string owner; };
static std::vector<Extractor> extractors;
static DWORD extractorsAt;
static void WalkUnits(DWORD node, int depth, std::vector<DWORD>& ids) {
    BYTE isnil = 1; DWORD left = 0, right = 0, key = 0, ent = 0, vt = 0;
    if (depth > 64 || !node || !RB(node + 0x15, isnil) || isnil) return;
    if (!RD(node, left) || !RD(node + 8, right) || !RD(node + 0xC, key) || !RD(node + 0x10, ent)) return;
    WalkUnits(left, depth + 1, ids);
    if (ent && RD(ent, vt) && vt == kUserUnitVtable && ids.size() < 5000) ids.push_back(key);
    WalkUnits(right, depth + 1, ids);
}
static std::vector<DWORD> KnownUnitIds() {
    std::vector<DWORD> ids; DWORD session = 0, head = 0, root = 0;
    if (RD(kSession, session) && session && RD(session + 0x60, head) && head && RD(head + 4, root)) WalkUnits(root, 0, ids);
    return ids;
}
static void ScanExtractors() {
    if (GetTickCount() - extractorsAt < 2000 && extractorsAt) return;   // one scan covers a burst of key presses
    extractorsAt = GetTickCount();
    extractors.clear();
    std::vector<DWORD> ids = KnownUnitIds();
    // Fog of war: the session also holds enemy units that are only radar contacts (the Commander has a
    // radar radius of 60 and an engineer 90, but they see only 30 and 32), and those come with their real
    // blueprint. A sighted player sees only a blip there. So an enemy extractor counts as an extractor
    // only while one of your or your allies' units has it inside its vision radius (blueprint
    // Intel.VisionRadius); otherwise it is a radar contact. Pass one collects the viewers, pass two the
    // extractors. Ids go as strings: the game's Lua numbers are single floats and would round them.
    // In batches, so no console command gets very long.
    std::vector<std::string> batches;
    for (size_t at = 0; at < ids.size(); at += 120) {
        std::string list;
        for (size_t i = at; i < ids.size() && i < at + 120; i++) list += Fmt("%s'%u'", list.empty() ? "" : ", ", ids[i]);
        batches.push_back(list);
    }
    LuaCall("__sc2a_view = {}");
    for (auto& list : batches)
        LuaCall("local me = GetFocusArmy() for i, id in { " + list + " } do local u = GetUnitById(id) "
            "if u and not u:IsDead() and (u:GetArmy() == me or IsAlly(u:GetArmy(), me)) then local bp = u:GetBlueprint() "
            "local r = 0 if bp.Intel and bp.Intel.VisionRadius then r = bp.Intel.VisionRadius end "
            "if r > 0 then local p = u:GetPosition() table.insert(__sc2a_view, { p[1], p[3], r }) end end end");
    for (auto& list : batches) {
        // An unseen enemy unit of any kind is reported as a radar contact (a blip, type unknown); a seen
        // one only when it is an extractor.
        std::string code = "local me = GetFocusArmy() for i, id in { " + list + " } do local u = GetUnitById(id) "
            "if u and not u:IsDead() then local p = u:GetPosition() local o = u:GetArmy() local ext = u:IsInCategory('MASSEXTRACTION') "
            "if o == me then if ext then LOG('SC2A|X|' .. p[1] .. '|' .. p[3] .. '|own') end "
            "elseif IsAlly(o, me) then if ext then LOG('SC2A|X|' .. p[1] .. '|' .. p[3] .. '|ally') end "
            "else local seen = false "
            "for j, v in __sc2a_view do local dx = v[1] - p[1] local dz = v[2] - p[3] if dx * dx + dz * dz <= v[3] * v[3] then seen = true end end "
            "if not seen then LOG('SC2A|X|' .. p[1] .. '|' .. p[3] .. '|radar') "
            "elseif ext then LOG('SC2A|X|' .. p[1] .. '|' .. p[3] .. '|enemy') end end end end";
        for (auto& line : LuaCall(code)) {
            auto f = Split(line, '|');
            if (f.size() >= 4 && f[0] == "X") extractors.push_back({ (float)atof(f[1].c_str()), (float)atof(f[2].c_str()), f[3] });
        }
    }
    Log(Fmt("EXTRACTORS %d entries (extractors and radar contacts) among %d known units (%u ms)", (int)extractors.size(), (int)ids.size(), GetTickCount() - extractorsAt));
}
// An extractor you can see wins over a radar contact on the same deposit.
static std::string DepositOwner(const Deposit& d) {
    bool radar = false;
    for (auto& e : extractors) if (fabsf(e.x - d.x) < 3 && fabsf(e.z - d.z) < 3) {
        if (e.owner == "radar") { radar = true; continue; }
        return e.owner == "own" ? "your extractor" : e.owner == "ally" ? "allied extractor" : "enemy extractor";
    }
    return radar ? "radar contact" : "open";
}
// Eight-point compass from the reference to a point: x grows east, z grows south.
static std::string Compass(float dx, float dz) {
    if (fabsf(dx) < 2 && fabsf(dz) < 2) return "right here";
    static const char* names[] = { "north", "north east", "east", "south east", "south", "south west", "west", "north west" };
    double a = atan2((double)dx, (double)-dz) * 180.0 / 3.14159265358979;
    if (a < 0) a += 360;
    return names[(int)((a + 22.5) / 45.0) % 8];
}
static std::string DepositName(const Deposit& d) { return d.type == "Mass" ? "Mass deposit" : d.type + " deposit"; }
static bool DepositKey(WPARAM vk) {
    if (vk == VK_PRIOR || vk == VK_NEXT) {
        if (deposits.empty() || depIndex < 0 || GetTickCount() - depUsed > 30000) {
            depIndex = -1;
            if (!LoadDeposits()) { Speak("No resource deposits found"); return true; }
        }
        depUsed = GetTickCount();
        int n = (int)deposits.size();
        int to = depIndex < 0 ? 0 : depIndex + (vk == VK_NEXT ? 1 : -1);
        std::string edge;
        if (to < 0) { to = 0; edge = "closest, "; }
        if (to >= n) { to = n - 1; edge = "farthest, "; }
        depIndex = to;
        const Deposit& d = deposits[to];
        ScanExtractors();
        Speak(edge + DepositName(d) + Fmt(" %d of %d, %d ", to + 1, n, (int)(d.dist + 0.5f)) + Compass(d.x - depRefX, d.z - depRefZ) + ", " + DepositOwner(d));
        return true;
    }
    if (vk == VK_HOME) {
        if (depIndex < 0 || depIndex >= (int)deposits.size()) return false;   // nothing picked: Home is the game's
        const Deposit& d = deposits[depIndex];
        depUsed = GetTickCount();
        // RestoreSettings with a new Focus moves the camera there at once, keeping its zoom, pitch and heading.
        auto r = LuaCall(Fmt("local c = GetCamera('WorldCamera') local s = c:SaveSettings() s.Focus = { %.2f, %.2f, %.2f } c:RestoreSettings(s) "
                             "local f = c:GetFocusPosition() LOG('SC2A|F|' .. f[1] .. '|' .. f[2] .. '|' .. f[3])", d.x, d.y, d.z));
        // The focus point is drawn at the middle of the view: the mouse goes there.
        RECT cr{}; GetClientRect(gameWnd, &cr); POINT pt{ cr.right / 2, cr.bottom / 2 }; ClientToScreen(gameWnd, &pt); SetCursorPos(pt.x, pt.y);
        quietUntil = GetTickCount() + 400;
        Log("CAMERA " + (r.empty() ? std::string("no reply") : r.back()));
        ScanExtractors();
        Speak("Camera on " + DepositName(d) + Fmt(" %d, ", depIndex + 1) + DepositOwner(d));
        return true;
    }
    return false;
}

static BOOL CALLBACK FindWnd(HWND h, LPARAM lp) {
    DWORD pid = 0; GetWindowThreadProcessId(h, &pid);
    if (pid != GetCurrentProcessId() || !IsWindowVisible(h) || GetWindow(h, GW_OWNER)) return TRUE;
    RECT r; GetClientRect(h, &r);
    if (r.right * r.bottom < 640 * 400) return TRUE;
    *(HWND*)lp = h; return FALSE;
}
static DWORD WINAPI Watcher(void*) {
    for (;;) {
        if (!gameWnd || !IsWindow(gameWnd)) {
            HWND h = nullptr; EnumWindows(FindWnd, (LPARAM)&h);
            if (h) {
                char cls[128] = ""; GetClassNameA(h, cls, sizeof cls);
                unicodeWnd = IsWindowUnicode(h) != 0;
                oldProc = (WNDPROC)(unicodeWnd ? SetWindowLongPtrW(h, GWLP_WNDPROC, (LONG_PTR)HookProc) : SetWindowLongPtrA(h, GWLP_WNDPROC, (LONG_PTR)HookProc));
                gameWnd = h; focusScene = 0; seen.clear();
                Log(Fmt("Hooked game window %08X class '%s' unicode=%d", (DWORD)h, cls, unicodeWnd));
                PostMessageW(h, msgStart, 0, 0);
            }
        }
        Sleep(500);
    }
}

static bool CheckBuild() {
    // The scene loader's path format must sit where this mod expects it, or every address is wrong.
    char buf[32] = ""; RBytes(0x013A562C, buf, 25); buf[25] = 0;
    return !strcmp(buf, "/ui/scenes/%s/pc_%s%s.bdf");
}

static DWORD WINAPI Start(void*) {
    RotateLogs();
    Log("SupCom2 Access " VERSION " started");
    if (!CheckBuild()) { Log("Unknown game build: menus are not read"); return 0; }
    luaReady = InstallLuaBridge();
    Log(luaReady ? "Lua bridge installed" : "Lua bridge not installed: unexpected code at 00501C08 or 00420DC0");
    wchar_t ini[MAX_PATH]; lstrcpyW(ini, (dllDir + L"sc2access.ini").c_str());
    if (!GetPrivateProfileIntW(L"General", L"Enabled", 1, ini)) { Log("Disabled in sc2access.ini"); return 0; }
    speechWake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    CreateThread(nullptr, 0, SpeechWorker, nullptr, 0, nullptr);
    msgStart = RegisterWindowMessageW(L"SC2AccessStart");
    CreateThread(nullptr, 0, Watcher, nullptr, 0, nullptr);
    Speak("Supreme Commander 2 access loaded");
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, void*) {
    if (reason == DLL_PROCESS_ATTACH) {
        self = h; DisableThreadLibraryCalls(h);
        wchar_t p[MAX_PATH]; GetModuleFileNameW(h, p, MAX_PATH);
        dllDir = p; dllDir = dllDir.substr(0, dllDir.find_last_of(L'\\') + 1);
        wchar_t la[MAX_PATH]; GetEnvironmentVariableW(L"LOCALAPPDATA", la, MAX_PATH);
        dataDir = std::wstring(la) + L"\\SupCom2 Access\\"; CreateDirectoryW(dataDir.c_str(), nullptr);
        LPTOP_LEVEL_EXCEPTION_FILTER prev = SetUnhandledExceptionFilter(CrashFilter); if (prev != CrashFilter) previousFilter = prev;
        CreateThread(nullptr, 0, Start, nullptr, 0, nullptr);
    }
    return TRUE;
}
