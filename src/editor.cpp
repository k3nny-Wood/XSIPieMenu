#include "editor.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>

// ---------------------------------------------------------------------------------------------------------------------------
// Pie Menu Editor (ported from ISX's). On the left the pies and the key that opens each; in the middle the pie's contexts, each with the
// conditions it is for (selection filter, nothing / something selected, a perspective / orthographic view; the first one that fits is the one
// that opens); on the right the ring as it will look: click a slot to give it a label and a command, drag one slot onto another to swap them.
// The pies are saved as you go.
// ---------------------------------------------------------------------------------------------------------------------------

namespace pie {
namespace {

enum {
    ID_PIES = 101, ID_PIENAME, ID_NEW, ID_DUP, ID_RENAME, ID_DELETE, ID_KEYS, ID_CAPTURE, ID_SETKEY, ID_CLEARKEYS,
    ID_CTXS, ID_CTXADD, ID_CTXDUP, ID_CTXDEL, ID_CTXUP, ID_CTXDOWN, ID_CTXNAME, ID_MODE0, ID_MODE1, ID_MODE2, ID_MODE3, ID_SEL, ID_VIEW, ID_NOW,
    ID_PREVIEW, ID_SLOTTITLE, ID_LABEL, ID_SLOTCMD, ID_CLEARSLOT, ID_STATUS, ID_RESETALL, ID_CLOSE, ID_STATIC = 300
};

EditorHost* g_host = nullptr;
HWND g_wnd = nullptr, g_pies = nullptr, g_pieName = nullptr, g_keys = nullptr, g_cap = nullptr, g_ctxs = nullptr, g_ctxName = nullptr, g_mode[4] = {}, g_sel = nullptr, g_view = nullptr,
     g_now = nullptr, g_preview = nullptr, g_slotTitle = nullptr, g_label = nullptr, g_cmd = nullptr, g_status = nullptr;
HBRUSH g_bg = nullptr, g_editBg = nullptr;
bool g_reg = false, g_loading = false;
WNDPROC g_capOld = nullptr;
unsigned g_capVk = 0; int g_capMods = 0;
int g_selPie = 0, g_selCtx = 0, g_selSlot = 3, g_dragFrom = -1;
const COLORREF kBg = RGB(44, 44, 48), kEditBg = RGB(30, 30, 33), kText = RGB(228, 228, 232);
const char kModeLetters[4] = {'O', 'V', 'E', 'P'};
const char* const kModeNames[4] = {"Object", "Vertex", "Edge", "Polygon"};

void SetStatus(const std::string& s) { if (g_status) SetWindowTextA(g_status, s.c_str()); }
std::string Text(HWND h) { char b[512]; GetWindowTextA(h, b, sizeof b); return b; }

std::vector<Menu>& Menus() { return g_host->Menus(); }
Menu* CurPie() { auto& m = Menus(); return g_selPie >= 0 && g_selPie < (int)m.size() ? &m[(size_t)g_selPie] : nullptr; }
Context* CurCtx() { Menu* p = CurPie(); return p && g_selCtx >= 0 && g_selCtx < (int)p->contexts.size() ? &p->contexts[(size_t)g_selCtx] : nullptr; }

std::string Clean(std::string s) {   // a name or label as the pies file can keep it: one line, no tabs
    for (char& c : s) if (c == '\t' || c == '\r' || c == '\n') c = ' ';
    const size_t a = s.find_first_not_of(' '), b = s.find_last_not_of(' ');
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}

std::string ContextSummary(const Context& c, int index) {
    std::string s = c.name.empty() ? "Context " + std::to_string(index + 1) : c.name;
    std::string modes;
    if (c.modes.size() >= 4) modes = "any mode";
    else if (c.modes.empty()) modes = "no mode (never shown)";
    else for (int i = 0; i < 4; ++i) if (c.modes.find(kModeLetters[i]) != std::string::npos) { if (!modes.empty()) modes += "/"; modes += kModeNames[i]; }
    s += "  -  " + modes;
    if (c.sel == kNothingSel) s += ", nothing selected"; else if (c.sel == kSomethingSel) s += ", something selected";
    if (c.view == kPerspView) s += ", perspective"; else if (c.view == kOrthoView) s += ", orthographic";
    return s;
}

void Changed() {
    g_host->Save();
    if (g_preview) InvalidateRect(g_preview, nullptr, FALSE);
}

// ------------------------------------------------------------------------------------------------ keys

void ShowKeys() {
    const Menu* p = CurPie();
    unsigned vk; int mods;
    std::string s = p && !p->key.empty() && ParseKey(p->key, vk, mods) ? KeyLabel(vk, mods) : p && !p->key.empty() ? p->key + " (not a key)" : "(no key)";
    SetWindowTextA(g_keys, ("Opens with: " + s).c_str());
}

LRESULT CALLBACK CapProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_GETDLGCODE: return DLGC_WANTALLKEYS | DLGC_WANTCHARS;
        case WM_KEYDOWN: case WM_SYSKEYDOWN: {
            const unsigned vk = (unsigned)wp;
            const int mods = ((GetKeyState(VK_SHIFT) & 0x8000) ? kModShift : 0) | ((GetKeyState(VK_CONTROL) & 0x8000) ? kModCtrl : 0) | ((GetKeyState(VK_MENU) & 0x8000) ? kModAlt : 0);
            if (vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU || vk == VK_LWIN || vk == VK_RWIN || vk == VK_CAPITAL) {   // only a modifier so far
                const std::string s = std::string((mods & kModCtrl) ? "Ctrl+" : "") + ((mods & kModShift) ? "Shift+" : "") + ((mods & kModAlt) ? "Alt+" : "");
                SetWindowTextA(h, s.c_str()); return 0;
            }
            g_capVk = vk; g_capMods = mods;
            SetWindowTextA(h, KeyLabel(vk, mods).c_str());
            return 0;
        }
        case WM_CHAR: case WM_SYSCHAR: case WM_KEYUP: case WM_SYSKEYUP: return 0;
        case WM_SETFOCUS: SetWindowTextA(h, g_capVk ? KeyLabel(g_capVk, g_capMods).c_str() : "press a key..."); break;
    }
    return CallWindowProc(g_capOld, h, msg, wp, lp);
}

void SetKeyFromBox(bool clear) {
    Menu* p = CurPie();
    if (!p) return;
    std::string key;
    if (!clear) {
        if (!g_capVk) { SetStatus("Click the key box and press the key (with Ctrl / Shift / Alt if you want them) first."); return; }
        key = KeyLabel(g_capVk, g_capMods);
    }
    if (!clear) {
        if (const Menu* other = KeyOwner(Menus(), g_capVk, g_capMods, p->name)) {
            const std::string msg = key + " is already the key of the \"" + other->name + "\" pie.\n\nYes: take it away from that pie and give it to the " + p->name + " pie.\nNo: leave things as they are.";
            if (MessageBoxA(g_wnd, msg.c_str(), "Key already in use", MB_YESNO | MB_ICONQUESTION) != IDYES) return;
        }
    }
    const std::string why = EditorSetKey(*g_host, p->name, key, true);
    if (!why.empty()) { SetStatus(why); return; }
    ShowKeys();
    SetStatus(clear ? p->name + " pie has no key now." : p->name + " pie: " + key + " (hold it over a 3D view, point at a choice, let go)");
}

// ------------------------------------------------------------------------------------------------ showing the pie being edited

void FillSlot() {   // the slot editor shows the selected slot
    g_loading = true;
    const Context* c = CurCtx();
    static const Slot none;
    const Slot& s = c && g_selSlot >= 0 ? c->slot[g_selSlot] : none;
    SetWindowTextA(g_slotTitle, (std::string("Slot ") + (g_selSlot >= 0 ? kSlotNames[g_selSlot] : "-") + "  (click a slot; drag onto another to swap)").c_str());
    SetWindowTextA(g_label, s.label.c_str());
    SetWindowTextA(g_cmd, s.cmd.c_str());
    g_loading = false;
    if (g_preview) InvalidateRect(g_preview, nullptr, FALSE);
}

void FillContext() {   // the context's conditions
    g_loading = true;
    const Context* c = CurCtx();
    SetWindowTextA(g_ctxName, c ? c->name.c_str() : "");
    for (int i = 0; i < 4; ++i) SendMessage(g_mode[i], BM_SETCHECK, c && c->modes.find(kModeLetters[i]) != std::string::npos ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessage(g_sel, CB_SETCURSEL, c ? c->sel : 0, 0);
    SendMessage(g_view, CB_SETCURSEL, c ? c->view : 0, 0);
    g_loading = false;
    FillSlot();
}

void FillContexts() {
    g_loading = true;
    SendMessage(g_ctxs, LB_RESETCONTENT, 0, 0);
    const Menu* p = CurPie();
    if (p) for (int i = 0; i < (int)p->contexts.size(); ++i) SendMessageA(g_ctxs, LB_ADDSTRING, 0, (LPARAM)ContextSummary(p->contexts[(size_t)i], i).c_str());
    if (p) g_selCtx = std::max(0, std::min(g_selCtx, (int)p->contexts.size() - 1));
    SendMessage(g_ctxs, LB_SETCURSEL, g_selCtx, 0);
    g_loading = false;
    FillContext();
}

void UpdateContextRow() {   // the selected context's line after an edit of its conditions
    const Context* c = CurCtx();
    if (!CurPie() || !c) return;
    g_loading = true;
    SendMessage(g_ctxs, LB_DELETESTRING, g_selCtx, 0);
    SendMessageA(g_ctxs, LB_INSERTSTRING, g_selCtx, (LPARAM)ContextSummary(*c, g_selCtx).c_str());
    SendMessage(g_ctxs, LB_SETCURSEL, g_selCtx, 0);
    g_loading = false;
}

void FillPies(int select) {
    g_loading = true;
    SendMessage(g_pies, LB_RESETCONTENT, 0, 0);
    for (const auto& m : Menus()) SendMessageA(g_pies, LB_ADDSTRING, 0, (LPARAM)(m.name + (m.key.empty() ? "" : "    [" + m.key + "]")).c_str());
    g_selPie = std::max(0, std::min(select, (int)Menus().size() - 1));
    SendMessage(g_pies, LB_SETCURSEL, g_selPie, 0);
    const Menu* p = CurPie();
    SetWindowTextA(g_pieName, p ? p->name.c_str() : "");
    g_loading = false;
    g_selCtx = 0;
    ShowKeys();
    FillContexts();
}

void UpdateNow() {   // which context would open right now
    const Menu* p = CurPie();
    if (!p || !g_now) return;
    const int ci = ContextFor(*p, g_host->Here());
    std::string s = "Opens now with: ";
    s += ci < 0 ? "nothing (no context fits the current filter and selection)" : (p->contexts[(size_t)ci].name.empty() ? "context " + std::to_string(ci + 1) : p->contexts[(size_t)ci].name);
    if (Text(g_now) != s) SetWindowTextA(g_now, s.c_str());
}

// ------------------------------------------------------------------------------------------------ pies and contexts

bool NameTaken(const std::string& n, int skip) { for (int i = 0; i < (int)Menus().size(); ++i) if (i != skip && _stricmp(Menus()[(size_t)i].name.c_str(), n.c_str()) == 0) return true; return false; }
std::string FreeName(const std::string& base) { std::string n = base; for (int k = 2; NameTaken(n, -1); ++k) n = base + " " + std::to_string(k); return n; }

void NewPie(bool duplicate) {
    Menu m;
    if (duplicate && CurPie()) { m = *CurPie(); m.name = FreeName(m.name + " copy"); m.key.clear(); }   // (a copy has no key: two pies cannot share one)
    else { m.name = FreeName("New Pie"); Context c; c.name = "Default"; m.contexts.push_back(c); }
    Menus().push_back(m);
    Changed();
    FillPies((int)Menus().size() - 1);
    SetStatus("\"" + m.name + "\" made: rename it, give it a key, then fill its slots.");
}

void RenamePie() {
    Menu* p = CurPie();
    if (!p) return;
    const std::string n = Clean(Text(g_pieName));
    if (n.empty()) { SetStatus("Type the new name in the box first."); return; }
    if (n == p->name) return;
    if (NameTaken(n, g_selPie)) { SetStatus("There is already a pie called \"" + n + "\"."); return; }
    const std::string old = p->name; p->name = n;
    Changed();
    FillPies(g_selPie);
    SetStatus("\"" + old + "\" is now \"" + n + "\".");
}

void DeletePie() {
    Menu* p = CurPie();
    if (!p) return;
    if (MessageBoxA(g_wnd, ("Delete the " + p->name + " pie?").c_str(), "Delete Pie", MB_YESNO | MB_ICONQUESTION) != IDYES) return;
    const std::string n = p->name;
    Menus().erase(Menus().begin() + g_selPie);
    Changed();
    FillPies(g_selPie);
    SetStatus("\"" + n + "\" deleted.");
}

void AddContext(bool duplicate) {
    Menu* p = CurPie();
    if (!p) return;
    Context c;
    if (duplicate && CurCtx()) { c = *CurCtx(); c.name += " copy"; }
    else c.name = "Context " + std::to_string(p->contexts.size() + 1);
    const int at = p->contexts.empty() ? 0 : g_selCtx;   // in front of the selected one: a new, narrower context is usually meant to win over it
    p->contexts.insert(p->contexts.begin() + at, c);
    g_selCtx = at;
    Changed(); FillContexts();
    SetStatus("Context added. The first context (from the top) that fits is the one that opens: order them with Up / Down.");
}

void DeleteContext() {
    Menu* p = CurPie();
    if (!p || !CurCtx()) return;
    if (p->contexts.size() <= 1) { SetStatus("A pie keeps at least one context."); return; }
    p->contexts.erase(p->contexts.begin() + g_selCtx);
    Changed(); FillContexts();
}

void MoveContext(int d) {
    Menu* p = CurPie();
    if (!p || !CurCtx()) return;
    const int j = g_selCtx + d;
    if (j < 0 || j >= (int)p->contexts.size()) return;
    std::swap(p->contexts[(size_t)g_selCtx], p->contexts[(size_t)j]);
    g_selCtx = j;
    Changed(); FillContexts();
}

// ------------------------------------------------------------------------------------------------ the slot editor

void SetSlotCommand(const std::string& cmd) {
    Context* c = CurCtx();
    if (!c || g_selSlot < 0) return;
    Slot& s = c->slot[g_selSlot];
    const bool autoLabel = s.label.empty() || s.label == s.cmd;   // the label was not typed by hand: it follows the command
    s.cmd = Clean(cmd);
    if (autoLabel) { s.label = s.cmd.compare(0, 4, "vbs:") == 0 || s.cmd.compare(0, 3, "py:") == 0 ? std::string() : s.cmd; g_loading = true; SetWindowTextA(g_label, s.label.c_str()); g_loading = false; }
    Changed();
}

void BuildCommands() {
    std::vector<std::string> cmds = g_host->CommandNames();
    for (const auto& m : DefaultMenus()) for (const auto& c : m.contexts) for (const auto& s : c.slot) if (!s.cmd.empty()) cmds.push_back(s.cmd);
    std::sort(cmds.begin(), cmds.end(), [](const std::string& a, const std::string& b) { return _stricmp(a.c_str(), b.c_str()) < 0; });
    cmds.erase(std::unique(cmds.begin(), cmds.end()), cmds.end());
    SendMessage(g_cmd, CB_RESETCONTENT, 0, 0);
    SendMessage(g_cmd, CB_INITSTORAGE, cmds.size(), cmds.size() * 32);
    for (const auto& c : cmds) SendMessageA(g_cmd, CB_ADDSTRING, 0, (LPARAM)c.c_str());
}

// ------------------------------------------------------------------------------------------------ the ring

int SlotAtPoint(int x, int y) {   // (-1 in the middle and outside the ring)
    const int S = RingSize();
    const double dx = x - S / 2.0, dy = y - S / 2.0;
    return dx * dx + dy * dy > (kRadius + 4.0) * (kRadius + 4.0) ? -1 : SlotAt(dx, dy);
}

void PaintPreview(HDC dc) {
    const Menu* p = CurPie();
    const int S = RingSize();
    std::vector<unsigned> px;
    if (p && CurCtx() && RenderRing(RingOfContext(*p, g_selCtx), g_selSlot, 0, 0, px)) {
        const unsigned br = GetRValue(kBg), bgc = GetGValue(kBg), bb = GetBValue(kBg);   // over the window's colour, so the see-through wedges show
        for (auto& v : px) { const unsigned a = v >> 24, inv = 255 - a; v = ((((v >> 16) & 255) + br * inv / 255) << 16) | ((((v >> 8) & 255) + bgc * inv / 255) << 8) | ((v & 255) + bb * inv / 255); }
        BITMAPINFO bi = {}; bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); bi.bmiHeader.biWidth = S; bi.bmiHeader.biHeight = -S; bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
        SetDIBitsToDevice(dc, 0, 0, S, S, 0, 0, 0, S, px.data(), &bi, DIB_RGB_COLORS);
    } else { RECT r = {0, 0, S, S}; FillRect(dc, &r, g_bg); }
}

LRESULT CALLBACK PreviewProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_PAINT: { PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); PaintPreview(dc); EndPaint(h, &ps); return 0; }
        case WM_ERASEBKGND: return 1;
        case WM_LBUTTONDOWN: { const int s = SlotAtPoint((short)LOWORD(lp), (short)HIWORD(lp)); if (s >= 0) { g_dragFrom = s; SetCapture(h); g_selSlot = s; FillSlot(); } return 0; }
        case WM_LBUTTONUP: {
            if (GetCapture() == h) ReleaseCapture();
            const int s = SlotAtPoint((short)LOWORD(lp), (short)HIWORD(lp));
            Context* c = CurCtx();
            if (c && g_dragFrom >= 0 && s >= 0 && s != g_dragFrom) {
                std::swap(c->slot[g_dragFrom], c->slot[s]);
                SetStatus(std::string("Slots ") + kSlotNames[g_dragFrom] + " and " + kSlotNames[s] + " swapped.");
                g_selSlot = s; Changed(); FillSlot();
            }
            g_dragFrom = -1;
            return 0;
        }
        case WM_LBUTTONDBLCLK: SetFocus(g_cmd); return 0;
        case WM_SETCURSOR: SetCursor(LoadCursor(nullptr, g_dragFrom >= 0 ? IDC_SIZEALL : IDC_HAND)); return TRUE;
    }
    return DefWindowProcA(h, msg, wp, lp);
}

// ------------------------------------------------------------------------------------------------ the window

WNDPROC g_staticOld = nullptr;
LRESULT CALLBACK LabelProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {   // labels paint themselves: Softimage's process does not let the parent colour them
    switch (msg) {
        case WM_ERASEBKGND: { RECT r; GetClientRect(h, &r); FillRect((HDC)wp, &r, g_bg); return 1; }
        case WM_PAINT: {
            PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps);
            RECT r; GetClientRect(h, &r); FillRect(dc, &r, g_bg);
            char t[512]; GetWindowTextA(h, t, sizeof t);
            SetBkMode(dc, TRANSPARENT); SetTextColor(dc, kText);
            HGDIOBJ old = SelectObject(dc, GetStockObject(DEFAULT_GUI_FONT));
            DrawTextA(dc, t, -1, &r, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
            SelectObject(dc, old);
            EndPaint(h, &ps);
            return 0;
        }
        case WM_SETTEXT: { const LRESULT res = CallWindowProc(g_staticOld, h, msg, wp, lp); InvalidateRect(h, nullptr, TRUE); return res; }
    }
    return CallWindowProc(g_staticOld, h, msg, wp, lp);
}

HWND Child(const char* cls, const char* text, DWORD style, int id, DWORD ex = 0) {
    HWND h = CreateWindowExA(ex, cls, text, WS_CHILD | WS_VISIBLE | style, 0, 0, 10, 10, g_wnd, (HMENU)(INT_PTR)id, GetModuleHandleA(nullptr), nullptr);
    SendMessage(h, WM_SETFONT, (WPARAM)GetStockObject(DEFAULT_GUI_FONT), TRUE);
    if (!std::strcmp(cls, "STATIC")) { const WNDPROC old = (WNDPROC)SetWindowLongPtr(h, GWLP_WNDPROC, (LONG_PTR)LabelProc); if (!g_staticOld) g_staticOld = old; }
    return h;
}
HWND Label(const char* text, int n) { return Child("STATIC", text, SS_LEFT, ID_STATIC + n); }
void Place(int id, int x, int y, int w, int h) { MoveWindow(GetDlgItem(g_wnd, id), x, y, w, h, TRUE); }

void Layout(int w, int h) {
    const int m = 10, bh = 24, S = RingSize();
    const int x1 = m, w1 = 210;
    Place(ID_STATIC + 0, x1, m, w1, 16);
    const int keysY = h - m - bh - 30 - 120;
    Place(ID_PIES, x1, m + 18, w1, keysY - (m + 18) - 64);
    Place(ID_PIENAME, x1, keysY - 58, w1, 22);
    Place(ID_NEW, x1, keysY - 30, 48, bh); Place(ID_DUP, x1 + 52, keysY - 30, 50, bh); Place(ID_RENAME, x1 + 106, keysY - 30, 52, bh); Place(ID_DELETE, x1 + 162, keysY - 30, 48, bh);
    Place(ID_STATIC + 1, x1, keysY + 6, w1, 16);
    Place(ID_KEYS, x1, keysY + 24, w1, 18);
    Place(ID_CAPTURE, x1, keysY + 46, w1, 24);
    Place(ID_SETKEY, x1, keysY + 76, 100, bh); Place(ID_CLEARKEYS, x1 + 110, keysY + 76, 100, bh);
    const int x2 = x1 + w1 + 14, w2 = std::max(260, w - x2 - S - 2 * m - 14);
    Place(ID_STATIC + 2, x2, m, w2, 16);
    Place(ID_CTXS, x2, m + 18, w2, 150);
    int y = m + 172;
    const int bw = (w2 - 16) / 5;
    Place(ID_CTXADD, x2, y, bw, bh); Place(ID_CTXDUP, x2 + (bw + 4), y, bw, bh); Place(ID_CTXDEL, x2 + 2 * (bw + 4), y, bw, bh); Place(ID_CTXUP, x2 + 3 * (bw + 4), y, bw, bh); Place(ID_CTXDOWN, x2 + 4 * (bw + 4), y, bw, bh);
    y += 36;
    Place(ID_STATIC + 3, x2, y + 3, 90, 16); Place(ID_CTXNAME, x2 + 94, y, w2 - 94, 22); y += 30;
    Place(ID_STATIC + 4, x2, y + 2, 90, 16);
    for (int i = 0; i < 4; ++i) { Place(ID_MODE0 + i, x2 + 94 + i * 72, y, 16, 18); Place(ID_STATIC + 10 + i, x2 + 94 + i * 72 + 18, y + 2, 52, 16); }
    y += 28;
    Place(ID_STATIC + 5, x2, y + 3, 90, 16); Place(ID_SEL, x2 + 94, y, 180, 200); y += 30;
    Place(ID_STATIC + 6, x2, y + 3, 90, 16); Place(ID_VIEW, x2 + 94, y, 180, 200); y += 34;
    Place(ID_NOW, x2, y, w2, 32);
    const int x3 = x2 + w2 + 14, w3 = std::max(S, w - x3 - m);
    Place(ID_PREVIEW, x3 + (w3 - S) / 2, m, S, S);
    y = m + S + 8;
    Place(ID_SLOTTITLE, x3, y, w3, 16); y += 22;
    Place(ID_STATIC + 7, x3, y + 3, 60, 16); Place(ID_LABEL, x3 + 64, y, w3 - 64, 22); y += 30;
    Place(ID_STATIC + 8, x3, y + 3, 60, 16); Place(ID_SLOTCMD, x3 + 64, y, w3 - 64, 300); y += 30;
    Place(ID_CLEARSLOT, x3 + 64, y, 90, bh);
    Place(ID_STATUS, m, h - m - bh - 26, w - 2 * m, 18);
    Place(ID_RESETALL, m, h - m - bh, 150, bh);
    Place(ID_CLOSE, w - m - 90, h - m - bh, 90, bh);
}

LRESULT CALLBACK Proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE: {
            g_wnd = hwnd;
            Label("Pie menus", 0);
            g_pies = Child("LISTBOX", "", LBS_NOTIFY | WS_VSCROLL | WS_TABSTOP, ID_PIES, WS_EX_CLIENTEDGE);
            g_pieName = Child("EDIT", "", ES_AUTOHSCROLL | WS_TABSTOP, ID_PIENAME, WS_EX_CLIENTEDGE);
            Child("BUTTON", "New", BS_PUSHBUTTON | WS_TABSTOP, ID_NEW); Child("BUTTON", "Copy", BS_PUSHBUTTON | WS_TABSTOP, ID_DUP);
            Child("BUTTON", "Rename", BS_PUSHBUTTON | WS_TABSTOP, ID_RENAME); Child("BUTTON", "Delete", BS_PUSHBUTTON | WS_TABSTOP, ID_DELETE);
            Label("Key (click the box, press the key):", 1);
            g_keys = Child("STATIC", "", SS_LEFT, ID_KEYS);
            g_cap = Child("EDIT", "", ES_AUTOHSCROLL | ES_READONLY | WS_TABSTOP, ID_CAPTURE, WS_EX_CLIENTEDGE);
            g_capOld = (WNDPROC)SetWindowLongPtr(g_cap, GWLP_WNDPROC, (LONG_PTR)CapProc);
            Child("BUTTON", "Set Key", BS_PUSHBUTTON | WS_TABSTOP, ID_SETKEY); Child("BUTTON", "No Key", BS_PUSHBUTTON | WS_TABSTOP, ID_CLEARKEYS);
            Label("Contexts (the first one that fits opens):", 2);
            g_ctxs = Child("LISTBOX", "", LBS_NOTIFY | WS_VSCROLL | WS_TABSTOP, ID_CTXS, WS_EX_CLIENTEDGE);
            Child("BUTTON", "Add", BS_PUSHBUTTON | WS_TABSTOP, ID_CTXADD); Child("BUTTON", "Copy", BS_PUSHBUTTON | WS_TABSTOP, ID_CTXDUP); Child("BUTTON", "Remove", BS_PUSHBUTTON | WS_TABSTOP, ID_CTXDEL);
            Child("BUTTON", "Up", BS_PUSHBUTTON | WS_TABSTOP, ID_CTXUP); Child("BUTTON", "Down", BS_PUSHBUTTON | WS_TABSTOP, ID_CTXDOWN);
            Label("Name:", 3); g_ctxName = Child("EDIT", "", ES_AUTOHSCROLL | WS_TABSTOP, ID_CTXNAME, WS_EX_CLIENTEDGE);
            Label("In filter:", 4);
            for (int i = 0; i < 4; ++i) { g_mode[i] = Child("BUTTON", "", BS_AUTOCHECKBOX | WS_TABSTOP, ID_MODE0 + i); Label(kModeNames[i], 10 + i); }
            Label("Selection:", 5);
            g_sel = Child("COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_SEL);
            for (const char* s : {"Any", "Nothing selected", "Something selected"}) SendMessageA(g_sel, CB_ADDSTRING, 0, (LPARAM)s);
            Label("View:", 6);
            g_view = Child("COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_VIEW);
            for (const char* s : {"Any", "Perspective", "Orthographic (Top / Front / Right)"}) SendMessageA(g_view, CB_ADDSTRING, 0, (LPARAM)s);
            g_now = Child("STATIC", "", SS_LEFT, ID_NOW);
            g_preview = Child("XsiPiePreview", "", 0, ID_PREVIEW);
            g_slotTitle = Child("STATIC", "", SS_LEFT, ID_SLOTTITLE);
            Label("Label:", 7); g_label = Child("EDIT", "", ES_AUTOHSCROLL | WS_TABSTOP, ID_LABEL, WS_EX_CLIENTEDGE);
            Label("Command:", 8); g_cmd = Child("COMBOBOX", "", CBS_DROPDOWN | CBS_AUTOHSCROLL | WS_VSCROLL | WS_TABSTOP, ID_SLOTCMD);
            Child("BUTTON", "Empty Slot", BS_PUSHBUTTON | WS_TABSTOP, ID_CLEARSLOT);
            g_status = Child("STATIC", "", SS_LEFT, ID_STATUS);
            Child("BUTTON", "Reset All Pies...", BS_PUSHBUTTON | WS_TABSTOP, ID_RESETALL);
            Child("BUTTON", "Close", BS_PUSHBUTTON | WS_TABSTOP, ID_CLOSE);
            RECT r; GetClientRect(hwnd, &r); Layout(r.right, r.bottom);
            SetTimer(hwnd, 1, 400, nullptr);
            return 0;
        }
        case WM_SIZE: if (g_pies) Layout(LOWORD(lp), HIWORD(lp)); return 0;
        case WM_GETMINMAXINFO: { MINMAXINFO* mm = (MINMAXINFO*)lp; mm->ptMinTrackSize.x = 930; mm->ptMinTrackSize.y = 540; return 0; }
        case WM_TIMER: if (IsWindowVisible(hwnd)) UpdateNow(); return 0;
        case WM_CTLCOLORSTATIC: case WM_CTLCOLOREDIT: case WM_CTLCOLORLISTBOX: {
            HDC dc = (HDC)wp; SetTextColor(dc, kText);
            const bool edit = msg == WM_CTLCOLOREDIT || msg == WM_CTLCOLORLISTBOX || (HWND)lp == g_cap;
            SetBkColor(dc, edit ? kEditBg : kBg);
            return (LRESULT)(edit ? g_editBg : g_bg);
        }
        case WM_ERASEBKGND: { RECT r; GetClientRect(hwnd, &r); FillRect((HDC)wp, &r, g_bg); return 1; }
        case WM_COMMAND: {
            const int id = LOWORD(wp), code = HIWORD(wp);
            if (g_loading) return 0;
            Context* c = CurCtx();
            switch (id) {
                case ID_PIES: if (code == LBN_SELCHANGE) { const int s = (int)SendMessage(g_pies, LB_GETCURSEL, 0, 0); if (s >= 0 && s != g_selPie) FillPies(s); } return 0;
                case ID_CTXS: if (code == LBN_SELCHANGE) { const int s = (int)SendMessage(g_ctxs, LB_GETCURSEL, 0, 0); if (s >= 0) { g_selCtx = s; FillContext(); } } return 0;
                case ID_CTXNAME: if (code == EN_CHANGE && c) { c->name = Clean(Text(g_ctxName)); Changed(); UpdateContextRow(); } return 0;
                case ID_SEL: if (code == CBN_SELCHANGE && c) { c->sel = (SelWhen)SendMessage(g_sel, CB_GETCURSEL, 0, 0); Changed(); UpdateContextRow(); } return 0;
                case ID_VIEW: if (code == CBN_SELCHANGE && c) { c->view = (ViewWhen)SendMessage(g_view, CB_GETCURSEL, 0, 0); Changed(); UpdateContextRow(); } return 0;
                case ID_LABEL: if (code == EN_CHANGE && c && g_selSlot >= 0) { c->slot[g_selSlot].label = Clean(Text(g_label)); Changed(); } return 0;
                case ID_SLOTCMD:
                    if (code == CBN_SELCHANGE) { const int s = (int)SendMessage(g_cmd, CB_GETCURSEL, 0, 0); if (s >= 0) { char b[512]; SendMessageA(g_cmd, CB_GETLBTEXT, s, (LPARAM)b); SetSlotCommand(b); } }
                    else if (code == CBN_EDITCHANGE) SetSlotCommand(Text(g_cmd));   // (any command Softimage knows can be typed, or "vbs:" and script code)
                    return 0;
            }
            if (id >= ID_MODE0 && id <= ID_MODE3 && code == BN_CLICKED && c) {
                c->modes.clear(); for (int i = 0; i < 4; ++i) if (SendMessage(g_mode[i], BM_GETCHECK, 0, 0) == BST_CHECKED) c->modes += kModeLetters[i];
                Changed(); UpdateContextRow();
                if (c->modes.empty()) SetStatus("With no filter ticked this context never opens.");
                return 0;
            }
            if (code != BN_CLICKED) return 0;
            switch (id) {
                case ID_NEW: NewPie(false); break;
                case ID_DUP: NewPie(true); break;
                case ID_RENAME: RenamePie(); break;
                case ID_DELETE: DeletePie(); break;
                case ID_SETKEY: SetKeyFromBox(false); break;
                case ID_CLEARKEYS: SetKeyFromBox(true); break;
                case ID_CTXADD: AddContext(false); break;
                case ID_CTXDUP: AddContext(true); break;
                case ID_CTXDEL: DeleteContext(); break;
                case ID_CTXUP: MoveContext(-1); break;
                case ID_CTXDOWN: MoveContext(1); break;
                case ID_CLEARSLOT: if (c && g_selSlot >= 0) { c->slot[g_selSlot] = Slot(); Changed(); FillSlot(); } break;
                case ID_RESETALL:
                    if (MessageBoxA(hwnd, "Put the pie menus back to the built-in set?\n\nPies you made are deleted.", "Reset All Pies", MB_YESNO | MB_ICONQUESTION) == IDYES) {
                        Menus() = DefaultMenus(); Changed(); FillPies(0); SetStatus("The pie menus are the built-in set again.");
                    }
                    break;
                case ID_CLOSE: ShowWindow(hwnd, SW_HIDE); break;
            }
            return 0;
        }
        case WM_CLOSE: ShowWindow(hwnd, SW_HIDE); return 0;
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

}  // namespace

std::string EditorSetKey(EditorHost& host, const std::string& pie, const std::string& key, bool force) {
    auto& menus = host.Menus();
    Menu* p = nullptr;
    for (auto& m : menus) if (m.name == pie) p = &m;
    if (!p) return "there is no pie called \"" + pie + "\"";
    if (!key.empty()) {
        unsigned vk; int mods;
        if (!ParseKey(key, vk, mods)) return "\"" + key + "\" is not a key";
        if (vk == VK_ESCAPE) return "Esc closes the pie menus: choose another key";
        if (const Menu* other = KeyOwner(menus, vk, mods, pie)) {
            if (!force) return KeyLabel(vk, mods) + " is already the key of the \"" + other->name + "\" pie";
            for (auto& m : menus) if (&m == other) m.key.clear();
        }
        p->key = KeyLabel(vk, mods);
    } else p->key.clear();
    host.Save();
    if (g_wnd && g_host == &host) FillPies(g_selPie);
    return "";
}

std::string EditorStatus() { return g_status ? Text(g_status) : std::string(); }

void ToggleEditor(EditorHost& host) {
    g_host = &host;
    if (!g_reg) {
        g_bg = CreateSolidBrush(kBg); g_editBg = CreateSolidBrush(kEditBg);
        WNDCLASSA wc = {}; wc.lpszClassName = "XsiPieEditor"; wc.lpfnWndProc = Proc; wc.hInstance = GetModuleHandleA(nullptr); wc.hCursor = LoadCursor(nullptr, IDC_ARROW); wc.hbrBackground = g_bg;
        WNDCLASSA pc = {}; pc.lpszClassName = "XsiPiePreview"; pc.lpfnWndProc = PreviewProc; pc.hInstance = GetModuleHandleA(nullptr); pc.hCursor = LoadCursor(nullptr, IDC_HAND); pc.style = CS_DBLCLKS;
        g_reg = RegisterClassA(&wc) != 0 && RegisterClassA(&pc) != 0;
    }
    if (!g_wnd) g_wnd = CreateWindowExA(WS_EX_TOOLWINDOW, "XsiPieEditor", "Pie Menu Editor", (WS_OVERLAPPEDWINDOW & ~WS_MAXIMIZEBOX) | WS_CLIPCHILDREN, 140, 100, 980, 600, nullptr, nullptr, GetModuleHandleA(nullptr), nullptr);
    if (!g_wnd) return;
    if (IsWindowVisible(g_wnd)) { ShowWindow(g_wnd, SW_HIDE); return; }
    BuildCommands();
    g_capVk = 0; g_capMods = 0; SetWindowTextA(g_cap, "");
    FillPies(g_selPie);
    SetStatus("Changes are saved as you go. Hold a pie's key over a 3D view to try it.");
    ShowWindow(g_wnd, SW_SHOW); SetForegroundWindow(g_wnd);
}

bool EditorOwns(HWND w) { return g_wnd && w && (w == g_wnd || IsChild(g_wnd, w)); }

// Softimage's own key handling must not see the keys typed in the editor (its hotkeys would fire while typing): the editor deals with them itself.
bool EditorKey(MSG* m) {
    if (!g_wnd || !IsWindowVisible(g_wnd) || !EditorOwns(m->hwnd)) return false;
    if (!IsDialogMessageA(g_wnd, m)) { TranslateMessage(m); DispatchMessageA(m); }
    return true;
}

void EditorClose() { if (g_wnd) { DestroyWindow(g_wnd); g_wnd = nullptr; } }

bool EditorSnapshot(const char* path) {
    if (!g_wnd || !IsWindowVisible(g_wnd)) return false;
    RECT r; GetWindowRect(g_wnd, &r);
    const int w = r.right - r.left, h = r.bottom - r.top;
    HDC wdc = GetWindowDC(g_wnd); HDC dc = CreateCompatibleDC(wdc); HBITMAP bm = CreateCompatibleBitmap(wdc, w, h); HGDIOBJ old = SelectObject(dc, bm);
    PrintWindow(g_wnd, dc, 2);
    std::vector<unsigned> px((size_t)w * (size_t)h);
    BITMAPINFO bi = {}; bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = -h; bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    GetDIBits(dc, bm, 0, (UINT)h, px.data(), &bi, DIB_RGB_COLORS);
    SelectObject(dc, old); DeleteObject(bm); DeleteDC(dc); ReleaseDC(g_wnd, wdc);
    BITMAPFILEHEADER fh = {}; fh.bfType = 0x4D42; fh.bfOffBits = sizeof fh + sizeof bi.bmiHeader; fh.bfSize = fh.bfOffBits + (DWORD)px.size() * 4;
    std::ofstream f(path, std::ios::binary); f.write((const char*)&fh, sizeof fh); f.write((const char*)&bi.bmiHeader, sizeof bi.bmiHeader); f.write((const char*)px.data(), (std::streamsize)px.size() * 4);
    return (bool)f;
}

}  // namespace pie
