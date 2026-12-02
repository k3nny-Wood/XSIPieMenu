// Softimage add-on: pie menus. A key opens a ring of eight choices around the pointer over a 3D view (see README.md).
// The behaviour is in pie.cpp; this file connects it to Softimage: keys and mouse clicks come from thread hooks on Softimage's main thread, the ring is a
// layered window, the choices run as Softimage commands. "XsiPieTest" drives the same code from a script (the add-on's own test in Softimage).
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#include <xsi_application.h>
#include <xsi_argument.h>
#include <xsi_command.h>
#include <xsi_context.h>
#include <xsi_decl.h>
#include <xsi_filter.h>
#include <xsi_pluginregistrar.h>
#include <xsi_selection.h>
#include <xsi_status.h>
#include <xsi_value.h>
#include <xsi_valuemap.h>
#include "editor.h"
#include "pie.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#define PLUGIN_EXPORT extern "C" __declspec(dllexport)

using namespace XSI;

namespace {

std::string Utf8(const CString& s) {
    const std::wstring w(s.GetWideString());
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string r((size_t)std::max(n, 1), '\0'); WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, &r[0], n, nullptr, nullptr); r.resize((size_t)std::max(n - 1, 0));
    return r;
}
CString Wide(const std::string& s) {
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    std::wstring w((size_t)std::max(n, 1), L'\0'); MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, &w[0], n); w.resize((size_t)std::max(n - 1, 0));
    return CString(w.c_str());
}

void Log(const std::string& text, siSeverityType severity = siWarningMsg) { Application().LogMessage(Wide("Pie menus: " + text), severity); }

std::string PiesPath() {
    std::string dir = Utf8(Application().GetInstallationPath(siUserPath)) + "\\XsiPieMenu";
    CreateDirectoryA(dir.c_str(), nullptr);
    return dir + "\\pies.txt";
}

// ---- the test hooks: a script can set the pointer and the keys, and read what happened
bool g_fakeCursor = false; POINT g_cursor = {0, 0};
std::map<unsigned, bool> g_fakeHeld;
std::string g_testLog;
void TestLog(const std::string& line) {
    if (const char* path = std::getenv("PIE_LOG")) { std::ofstream f(path, std::ios::app); f << line << "\n"; }
    Application().LogMessage(Wide("Pie menus test: " + line), siInfoMsg);
}

std::vector<std::string> g_pending;   // choices to run on the next timer tick (not from inside a hook)
HWND g_ring = nullptr;

LRESULT CALLBACK RingProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if (msg == WM_ERASEBKGND) return 1;
    return DefWindowProcA(hwnd, msg, wp, lp);
}

bool TextFocused() {   // typing into a field must not open a pie
    GUITHREADINFO gi = {sizeof gi};
    if (!GetGUIThreadInfo(GetCurrentThreadId(), &gi) || !gi.hwndFocus) return false;
    char cls[64] = {};
    GetClassNameA(gi.hwndFocus, cls, sizeof cls);
    const std::string c(cls);
    for (const char* part : {"Edit", "ComboBox", "Scintilla", "RICHEDIT", "SysTreeView"}) if (c.find(part) != std::string::npos) return true;
    return false;
}

struct XsiHost : pie::Host {
    POINT Cursor() override { if (g_fakeCursor) return g_cursor; POINT p = {0, 0}; GetCursorPos(&p); return p; }
    bool KeyHeld(unsigned vk) override { if (g_fakeCursor) return g_fakeHeld[vk]; return (GetAsyncKeyState((int)vk) & 0x8000) != 0; }
    unsigned long Now() override { return GetTickCount(); }
    bool OverView(const POINT& at) override {
        if (g_fakeCursor) return true;
        if (TextFocused()) return false;
        const HWND w = WindowFromPoint(at);
        if (!w) return false;
        DWORD pid = 0; GetWindowThreadProcessId(w, &pid);
        if (pid != GetCurrentProcessId()) return false;
        wchar_t title[32] = {}; GetWindowTextW(w, title, 32);
        return std::wstring(title) == L"Viewer";   // (the 3D views' windows are titled "Viewer")
    }
    pie::Where Here() override {
        pie::Where w;
        const Selection selection = Application().GetSelection();
        w.anySelected = selection.GetCount() > 0;
        std::string filter = Utf8(selection.GetFilter().GetName());
        for (auto& ch : filter) ch = (char)std::tolower((unsigned char)ch);
        w.mode = filter.find("vertex") != std::string::npos || filter.find("point") != std::string::npos ? 'V' : filter.find("edge") != std::string::npos ? 'E' : filter.find("polygon") != std::string::npos ? 'P' : 'O';
        return w;
    }
    bool OnState(const std::string& cmd) override {   // the selection tool of the current filter is marked
        const pie::Where w = Here();
        return (cmd == "Object Select Tool" && w.mode == 'O') || (cmd == "Point Select Tool" && w.mode == 'V') || (cmd == "Edge Select Tool" && w.mode == 'E') || (cmd == "Polygon Select Tool" && w.mode == 'P');
    }
    RECT WorkArea(const POINT& at) override {
        MONITORINFO mi = {sizeof mi};
        GetMonitorInfo(MonitorFromPoint(at, MONITOR_DEFAULTTONEAREST), &mi);
        return mi.rcWork;
    }
    void MoveCursor(int x, int y) override { if (g_fakeCursor) { g_cursor.x = x; g_cursor.y = y; } else SetCursorPos(x, y); }
    void Present(int cx, int cy, const pie::Ring& ring, int hover, double pdx, double pdy) override {
        std::vector<unsigned> px;
        if (!pie::RenderRing(ring, hover, pdx, pdy, px)) return;
        const int S = pie::RingSize();
        if (!g_ring) {
            WNDCLASSA wc = {}; wc.lpszClassName = "XsiPieRing"; wc.lpfnWndProc = RingProc; wc.hInstance = GetModuleHandleA(nullptr); wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
            RegisterClassA(&wc);
            g_ring = CreateWindowExA(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT, "XsiPieRing", "", WS_POPUP, 0, 0, S, S, nullptr, nullptr, GetModuleHandleA(nullptr), nullptr);   // (clicks pass through; the mouse hook takes them)
            if (!g_ring) return;
        }
        HDC scr = GetDC(nullptr); HDC mem = CreateCompatibleDC(scr);
        BITMAPINFO bi = {}; bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); bi.bmiHeader.biWidth = S; bi.bmiHeader.biHeight = -S; bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr; HBITMAP dib = CreateDIBSection(scr, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (dib && bits) {
            std::memcpy(bits, px.data(), px.size() * 4);
            HGDIOBJ old = SelectObject(mem, dib);
            POINT pos = {cx - S / 2, cy - S / 2}; SIZE sz = {S, S}; POINT src = {0, 0};
            BLENDFUNCTION bf = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
            if (!IsWindowVisible(g_ring)) SetWindowPos(g_ring, HWND_TOPMOST, pos.x, pos.y, S, S, SWP_NOACTIVATE | SWP_SHOWWINDOW);
            UpdateLayeredWindow(g_ring, scr, &pos, &sz, mem, &src, 0, &bf, ULW_ALPHA);
            SelectObject(mem, old);
        }
        if (dib) DeleteObject(dib);
        DeleteDC(mem); ReleaseDC(nullptr, scr);
    }
    void Hide() override { if (g_ring) ShowWindow(g_ring, SW_HIDE); }
    void Run(const std::string& cmd) override { g_pending.push_back(cmd); }
    void Say(const std::string&) override {}
} g_host;

pie::Controller g_ctl(g_host);
HHOOK g_hook = nullptr;
UINT_PTR g_timer = 0;
bool g_eatUp[2] = {false, false};   // a click taken by the pie: its release is taken too

int Mods() { return ((GetKeyState(VK_SHIFT) & 0x8000) ? pie::kModShift : 0) | ((GetKeyState(VK_CONTROL) & 0x8000) ? pie::kModCtrl : 0) | ((GetKeyState(VK_MENU) & 0x8000) ? pie::kModAlt : 0); }

// ---- the editor
const wchar_t* const kNamesScript = LR"vbs(
Function PieNames()
    Dim pieList, pieIndex, pieCommands
    pieList = ""
    Set pieCommands = Application.Commands
    For pieIndex = 0 To pieCommands.Count - 1
        pieList = pieList & pieCommands(pieIndex).Name & vbLf
    Next
    PieNames = pieList
End Function
)vbs";

struct XsiEditorHost : pie::EditorHost {
    std::vector<pie::Menu>& Menus() override { return g_ctl.Menus(); }
    void Save() override { std::ofstream o(PiesPath(), std::ios::binary); o << pie::ToText(g_ctl.Menus()); }
    pie::Where Here() override { return g_host.Here(); }
    std::vector<std::string> CommandNames() override {
        std::vector<std::string> names;
        CValueArray none; CValue result;
        Application().ExecuteScriptProcedure(kNamesScript, L"VBScript", L"PieNames", none, result);
        std::istringstream in(Utf8(result.GetAsText())); std::string line;
        while (std::getline(in, line)) if (!line.empty()) names.push_back(line);
        return names;
    }
} g_editorHost;

// One hook on the messages Softimage's main thread is about to handle (WH_GETMESSAGE): the keys and clicks the pie takes are turned into WM_NULL, so
// Softimage never sees them. (Posted and real keys both pass here, which is also how the test sends keys.)
LRESULT CALLBACK MsgProc(int code, WPARAM wp, LPARAM lp) {
    if (code == HC_ACTION && wp == PM_REMOVE) {
        MSG* m = (MSG*)lp;
        bool taken = false;
        switch (m->message) {
            case WM_KEYDOWN: case WM_KEYUP: case WM_SYSKEYDOWN: case WM_SYSKEYUP: case WM_CHAR: case WM_SYSCHAR: case WM_DEADCHAR:
                if (pie::EditorKey(m)) { m->message = WM_NULL; return CallNextHookEx(g_hook, code, wp, lp); }   // typed into the editor window: Softimage's hotkeys must not see it
                break;
        }
        switch (m->message) {
            case WM_KEYDOWN: case WM_SYSKEYDOWN: {
                const unsigned vk = (unsigned)m->wParam;
                if (g_fakeCursor) g_fakeHeld[vk] = true;
                taken = g_ctl.KeyDown(vk, Mods(), (m->lParam & (1 << 30)) != 0);
                break;
            }
            case WM_KEYUP: case WM_SYSKEYUP: {
                const unsigned vk = (unsigned)m->wParam;
                if (g_fakeCursor) g_fakeHeld[vk] = false;
                taken = g_ctl.KeyUp(vk);
                break;
            }
            case WM_LBUTTONDOWN: case WM_NCLBUTTONDOWN: if (g_ctl.Active()) { g_ctl.Click(true); g_eatUp[0] = taken = true; } break;
            case WM_RBUTTONDOWN: case WM_NCRBUTTONDOWN: case WM_MBUTTONDOWN: if (g_ctl.Active()) { g_ctl.Click(false); g_eatUp[1] = taken = true; } break;
            case WM_LBUTTONUP: case WM_NCLBUTTONUP: if (g_eatUp[0]) { g_eatUp[0] = false; taken = true; } break;
            case WM_RBUTTONUP: case WM_NCRBUTTONUP: if (g_eatUp[1]) { g_eatUp[1] = false; taken = true; } break;
        }
        if (g_fakeCursor && std::getenv("PIE_LOG") && (m->message == WM_KEYDOWN || m->message == WM_KEYUP)) TestLog(std::string("hook saw key ") + std::to_string(m->wParam) + (m->message == WM_KEYUP ? " up" : " down") + (taken ? " -> taken" : " -> left"));
        if (taken) m->message = WM_NULL;
    }
    return CallNextHookEx(g_hook, code, wp, lp);
}

// ---- running a choice: a Softimage command by its name (what the menus list), a command by its scripting name, or "vbs:" script code
const wchar_t* const kRunScript = LR"vbs(
Function PieRun(pieName)
    PieRun = ""
    Dim pieCommand
    Set pieCommand = Nothing
    On Error Resume Next
    Set pieCommand = Application.Commands(pieName)
    Err.Clear
    On Error GoTo 0
    If pieCommand Is Nothing Then
        PieRun = "no command is named " & pieName
    Else
        pieCommand.Execute
    End If
End Function
)vbs";

bool RunNow(const std::string& cmd) {
    Application app;
    if (cmd.compare(0, 4, "vbs:") == 0 || cmd.compare(0, 3, "py:") == 0) {
        const bool py = cmd[0] == 'p';
        const CScriptErrorDescriptor st = app.ExecuteScriptCode(Wide(cmd.substr(py ? 3 : 4)), py ? L"Python" : L"VBScript");
        if (st != CStatus::OK) { Log(cmd + ": " + Utf8(st.GetDescription())); return false; }
        return true;
    }
    CValueArray args(1); args[0] = Wide(cmd);
    CValue result;
    const CScriptErrorDescriptor st = app.ExecuteScriptProcedure(kRunScript, L"VBScript", L"PieRun", args, result);
    if (st != CStatus::OK) { Log("\"" + cmd + "\" failed: " + Utf8(st.GetDescription())); return false; }
    const std::string said = Utf8(result.GetAsText());
    if (!said.empty()) {
        CValueArray none; CValue ret;   // not a command's name: maybe a scripting name
        if (app.ExecuteCommand(Wide(cmd), none, ret) != CStatus::OK) { Log(said); return false; }
    }
    return true;
}

void CALLBACK Tick(HWND, UINT, UINT_PTR, DWORD) {
    g_ctl.Tick();
    while (!g_pending.empty()) { const std::string c = g_pending.front(); g_pending.erase(g_pending.begin()); const bool ok = RunNow(c); if (std::getenv("PIE_LOG")) TestLog("ran " + c + (ok ? " -> ok" : " -> failed")); }
}

void LoadMenus() {
    std::vector<pie::Menu> menus;
    const std::string path = PiesPath();
    std::ifstream f(path, std::ios::binary);
    if (f) { std::stringstream ss; ss << f.rdbuf(); pie::FromText(ss.str(), menus); }
    if (menus.empty()) {
        menus = pie::DefaultMenus();
        std::ofstream o(path, std::ios::binary); o << pie::ToText(menus);   // the file the user edits
    }
    g_ctl.Menus() = menus;
}



// Softimage loads the add-on once to read what it registers, calls XSILoadPlugin, and then UNLOADS it again (without XSIUnloadPlugin) before loading it for use.
// So XSILoadPlugin only registers; hooks and the timer must not be made there (they would be left pointing into the unloaded copy). The working copy starts
// itself from the startup event, or from the first of its commands.
bool g_started = false;
void EnsureStarted() {
    if (g_started) return;
    g_started = true;
    LoadMenus();
    HMODULE self = nullptr; GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)&MsgProc, &self);
    const DWORD thread = GetCurrentThreadId();
    g_hook = SetWindowsHookExA(WH_GETMESSAGE, MsgProc, self, thread);
    g_timer = SetTimer(nullptr, 0, 15, Tick);
    if (!g_hook) Log("the message hook could not be installed");
    if (std::getenv("PIE_LOG")) TestLog("started on thread " + std::to_string(thread));
}

void StopAll() {   // also when the library is unloaded: nothing may call back into it afterwards
    if (g_timer) KillTimer(nullptr, g_timer);
    if (g_hook) UnhookWindowsHookEx(g_hook);
    g_timer = 0; g_hook = nullptr; g_started = false;
}

}  // namespace

PLUGIN_EXPORT CStatus XSILoadPlugin(PluginRegistrar& reg) {
    reg.PutAuthor(L"k3nny-Wood");
    reg.PutName(L"Pie Menus");
    reg.PutVersion(1, 0);
    reg.RegisterEvent(L"XsiPieStartup", siOnStartup);
    reg.RegisterCommand(L"XsiPieStart", L"XsiPieStart");
    reg.RegisterCommand(L"XsiPieReload", L"XsiPieReload");
    reg.RegisterCommand(L"XsiPieEdit", L"XsiPieEdit");
    reg.RegisterCommand(L"XsiPieEditor", L"XsiPieEditor");
    reg.RegisterCommand(L"XsiPieCheck", L"XsiPieCheck");
    reg.RegisterCommand(L"XsiPieTest", L"XsiPieTest");
    return CStatus::OK;
}

PLUGIN_EXPORT CStatus XsiPieStartup_OnEvent(CRef&) { EnsureStarted(); return CStatus::OK; }

PLUGIN_EXPORT CStatus XsiPieStart_Init(CRef& ref) {
    Command c = Context(ref).GetSource();
    c.PutDescription(L"Start the pie menus (they start with Softimage; this is for a session that loaded the add-on later)");
    c.SetFlag(siCannotBeUsedInBatch, true);
    return CStatus::OK;
}
PLUGIN_EXPORT CStatus XsiPieStart_Execute(CRef&) { EnsureStarted(); return CStatus::OK; }

PLUGIN_EXPORT CStatus XSIUnloadPlugin(const PluginRegistrar&) {
    g_ctl.Close();
    StopAll();
    pie::EditorClose();
    if (g_ring) { DestroyWindow(g_ring); g_ring = nullptr; }
    pie::StopGraphics();
    return CStatus::OK;
}

PLUGIN_EXPORT CStatus XsiPieReload_Init(CRef& ref) {
    Command c = Context(ref).GetSource();
    c.PutDescription(L"Read the pie menus again from the file written by the add-on");
    c.SetFlag(siCannotBeUsedInBatch, true);
    return CStatus::OK;
}
PLUGIN_EXPORT CStatus XsiPieReload_Execute(CRef&) { EnsureStarted(); LoadMenus(); Log("menus read from " + PiesPath(), siInfoMsg); return CStatus::OK; }

PLUGIN_EXPORT CStatus XsiPieEdit_Init(CRef& ref) {
    Command c = Context(ref).GetSource();
    c.PutDescription(L"Open the pie menus file in the text editor (then run XsiPieReload)");
    c.SetFlag(siCannotBeUsedInBatch, true);
    return CStatus::OK;
}
PLUGIN_EXPORT CStatus XsiPieEdit_Execute(CRef&) { ShellExecuteA(nullptr, "open", "notepad.exe", ("\"" + PiesPath() + "\"").c_str(), nullptr, SW_SHOW); return CStatus::OK; }

PLUGIN_EXPORT CStatus XsiPieEditor_Init(CRef& ref) {
    Command c = Context(ref).GetSource();
    c.PutDescription(L"Open or close the Pie Menu Editor (change the pies and the keys that open them)");
    c.PutTooltip(L"Pie Menu Editor");
    c.SetFlag(siSupportsKeyAssignment, true);
    c.SetFlag(siCannotBeUsedInBatch, true);
    return CStatus::OK;
}
PLUGIN_EXPORT CStatus XsiPieEditor_Execute(CRef&) { EnsureStarted(); pie::ToggleEditor(g_editorHost); return CStatus::OK; }

// XsiPieCheck: tells which of the commands used by the pies Softimage does not know.
PLUGIN_EXPORT CStatus XsiPieCheck_Init(CRef& ref) {
    Command c = Context(ref).GetSource();
    c.PutDescription(L"List the pie choices whose command Softimage does not know");
    c.SetFlag(siCannotBeUsedInBatch, true);
    return CStatus::OK;
}
PLUGIN_EXPORT CStatus XsiPieCheck_Execute(CRef&) {
    EnsureStarted();
    const wchar_t* const script = LR"vbs(
Function PieKnown(pieName)
    PieKnown = False
    On Error Resume Next
    Dim pieCommand
    Set pieCommand = Application.Commands(pieName)
    If Err.Number = 0 Then PieKnown = Not (pieCommand Is Nothing)
End Function
)vbs";
    std::set<std::string> seen; int bad = 0, total = 0;
    for (const auto& m : g_ctl.Menus()) for (const auto& c : m.contexts) for (int i = 0; i < 8; ++i) {
        const std::string& cmd = c.slot[i].cmd;
        if (cmd.empty() || cmd.compare(0, 4, "vbs:") == 0 || cmd.compare(0, 3, "py:") == 0 || !seen.insert(cmd).second) continue;
        ++total;
        CValueArray args(1); args[0] = Wide(cmd); CValue known;
        Application().ExecuteScriptProcedure(script, L"VBScript", L"PieKnown", args, known);
        if (!(bool)known) { ++bad; TestLog("unknown command: " + cmd + "   (" + m.name + " / " + c.name + " / " + pie::kSlotNames[i] + ")"); }
    }
    TestLog("checked " + std::to_string(total) + " commands, " + std::to_string(bad) + " unknown");
    return CStatus::OK;
}

// XsiPieTest <op> <argument>: ops: cursor "x,y" (or "off"), down <key>, up <key>, tick, click l|r, state, shot <file>, run (the pending choices), menus <name> (open without a key)
PLUGIN_EXPORT CStatus XsiPieTest_Init(CRef& ref) {
    Command c = Context(ref).GetSource();
    c.PutDescription(L"Drive the pie menus from a script (the add-on's test)");
    c.SetFlag(siCannotBeUsedInBatch, true);
    ArgumentArray args = c.GetArguments();
    args.Add(L"Op", CValue(L""));
    args.Add(L"Value", CValue(L""));
    return CStatus::OK;
}
PLUGIN_EXPORT CStatus XsiPieTest_Execute(CRef& ref) {
    EnsureStarted();
    Context ctx(ref);
    CValueArray a = ctx.GetAttribute(L"Arguments");
    const std::string op = Utf8(a[0].GetAsText()), value = Utf8(a[1].GetAsText());
    if (op == "cursor") {
        if (value == "off") { g_fakeCursor = false; g_fakeHeld.clear(); return CStatus::OK; }
        int x = 0, y = 0; std::sscanf(value.c_str(), "%d,%d", &x, &y);
        g_fakeCursor = true; g_cursor.x = x; g_cursor.y = y;
    } else if (op == "down" || op == "up") {
        unsigned vk; int mods;
        if (!pie::ParseKey(value, vk, mods)) { TestLog("bad key " + value); return CStatus::OK; }
        if (op == "down") { const bool repeat = g_fakeHeld[vk]; g_fakeHeld[vk] = true; TestLog("down " + value + " -> " + (g_ctl.KeyDown(vk, mods, repeat) ? "taken" : "left to Softimage")); }
        else { g_fakeHeld[vk] = false; TestLog("up " + value + " -> " + (g_ctl.KeyUp(vk) ? "taken" : "left to Softimage")); }
    } else if (op == "tick") g_ctl.Tick();
    else if (op == "click") TestLog(std::string("click ") + value + " -> " + (g_ctl.Click(value == "l") ? "taken" : "left"));
    else if (op == "run") { while (!g_pending.empty()) { const std::string c = g_pending.front(); g_pending.erase(g_pending.begin()); TestLog("run " + c + " -> " + (RunNow(c) ? "ok" : "failed")); } }
    else if (op == "state") { const pie::Where w = g_host.Here(); TestLog(std::string("state: active=") + (g_ctl.Active() ? "yes" : "no") + " hover=" + std::to_string(g_ctl.Hover()) + " mode=" + w.mode + " selected=" + (w.anySelected ? "yes" : "no") + " pending=" + std::to_string(g_pending.size())); }
    else if (op == "editor") {
        if (value == "toggle") { pie::ToggleEditor(g_editorHost); TestLog("editor toggled"); }
        else if (value.compare(0, 4, "key ") == 0) {   // key <pie>=<key>   (empty key: none)
            const size_t eq = value.find('=');
            const std::string why = pie::EditorSetKey(g_editorHost, value.substr(4, eq - 4), eq == std::string::npos ? std::string() : value.substr(eq + 1), false);
            TestLog("editor key " + value.substr(4) + " -> " + (why.empty() ? "ok" : why));
        } else if (value.compare(0, 5, "force") == 0) {
            const size_t eq = value.find('=');
            const std::string why = pie::EditorSetKey(g_editorHost, value.substr(6, eq - 6), value.substr(eq + 1), true);
            TestLog("editor force " + value.substr(6) + " -> " + (why.empty() ? "ok" : why));
        } else if (value.compare(0, 5, "shot ") == 0) TestLog(std::string("editor shot -> ") + (pie::EditorSnapshot(value.substr(5).c_str()) ? "ok" : "no window"));
        else if (value == "status") TestLog("editor status: " + pie::EditorStatus());
        else if (value == "keys") { std::string k; for (const auto& m : g_ctl.Menus()) k += m.name + "=" + m.key + " "; TestLog("keys: " + k); }
    }
    else if (op == "shot") {
        pie::Ring ring; const pie::Where w = g_host.Here(); bool built = false;
        for (const auto& m : g_ctl.Menus()) if (!built && m.name == "Modeling") built = pie::BuildRing(m, w, ring);
        std::vector<unsigned> px;
        if (built && pie::RenderRing(ring, 1, 40, 0, px)) {
            const int S = pie::RingSize();
            BITMAPFILEHEADER fh = {}; BITMAPINFOHEADER ih = {}; ih.biSize = sizeof ih; ih.biWidth = S; ih.biHeight = -S; ih.biPlanes = 1; ih.biBitCount = 32; ih.biCompression = BI_RGB;
            fh.bfType = 0x4D42; fh.bfOffBits = sizeof fh + sizeof ih; fh.bfSize = fh.bfOffBits + (DWORD)px.size() * 4;
            std::ofstream f(value, std::ios::binary); f.write((const char*)&fh, sizeof fh); f.write((const char*)&ih, sizeof ih); f.write((const char*)px.data(), (std::streamsize)px.size() * 4);
            TestLog("shot " + value + " (" + ring.title + ")");
        } else TestLog("shot: no ring (" + std::string(1, w.mode) + ")");
    }
    return CStatus::OK;
}


BOOL WINAPI DllMain(HINSTANCE, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_DETACH) StopAll();
    return TRUE;
}
