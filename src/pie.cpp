#include "pie.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <sstream>
using std::min;
using std::max;
#include <gdiplus.h>

namespace pie {

const char* const kSlotNames[8] = {"W", "E", "S", "N", "NW", "NE", "SW", "SE"};

namespace {

const double kCentreDeg[8] = {180, 0, 270, 90, 135, 45, 225, 315};   // W, E, S, N, NW, NE, SW, SE (counter-clockwise from east, screen up = 90)

std::string Trim(const std::string& s) { const size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n"); return a == std::string::npos ? std::string() : s.substr(a, b - a + 1); }

Context Ctx(const char* name, const char* modes, SelWhen sel, std::initializer_list<std::pair<const char*, const char*>> slots) {
    Context c; c.name = name; c.modes = modes; c.sel = sel;
    int i = 0; for (const auto& s : slots) { if (i < 8) { c.slot[i].label = s.first; c.slot[i].cmd = s.second; } ++i; }
    return c;
}

Menu MakeMenu(const char* name, const char* key, std::vector<Context> contexts) { Menu m; m.name = name; m.key = key; m.contexts = std::move(contexts); return m; }

}  // namespace

// The commands are Softimage command names (what Application.Commands lists); a "vbs:" prefix runs VBScript instead.
std::vector<Menu> DefaultMenus() {
    std::vector<Menu> r;
    r.push_back(MakeMenu("Display", "Z", {Ctx("", "OVEP", kAnySel, {{"Wireframe", "Set Wireframe Display Mode"}, {"Shaded", "Set Shaded Display Mode"}, {"Textured", "Set Textured Display Mode"}, {"Constant", "Set Constant Display Mode"},
                                                               {"Hidden Line", "Set Hidden Line Display Mode"}, {"Bounding Box", "Set Bounding Box Display Mode"}, {"Wire on Shaded", "Toggle Wire On Shaded Display"}, {"Depth Cue", "Set Depth Cue Display Mode"}})}));
    r.push_back(MakeMenu("View", "`", {Ctx("", "OVEP", kAnySel, {{"Front", "Front View"}, {"Right", "Right View"}, {"Perspective", "Perspective View"}, {"Top", "Top View"},
                                                              {"Frame All", "Frame All"}, {"Frame Selection", "Frame Selection"}, {"Maximize", "Maximize/Restore Current Viewport"}, {"Isometric", "Isometric View"}})}));
    r.push_back(MakeMenu("Modeling", "D", {
        Ctx("Create", "VEP", kNothingSel, {{"Add Edge", "Add Edge Tool"}, {"Split Edge", "Split Edge"}, {"Add Polygon", "Add Polygon Tool"}, {"Add Vertex", "Add Vertex Tool"},
                                           {"Smooth Edge Loop", "AddSmoothEdgeLoopTool"}, {"Select All", "Select All Using Filter"}, {"Fill Hole", "Fill Hole"}, {"Cap Hole", "Cap Hole"}}),
        Ctx("Polygon", "P", kSomethingSel, {{"Bevel", "Bevel"}, {"Extrude Normal", "Extrude Component Along Normal"}, {"Delete", "Delete Component"}, {"Extrude Axis", "Extrude Comp. Axis"},
                                            {"Subdivide", "Subdivide Polygon"}, {"Bridge", "Bridge Polygon"}, {"Dissolve", "Dissolve Component"}, {"Inset", "Inset Polygons"}}),
        Ctx("Edge", "E", kSomethingSel, {{"Bevel", "Bevel"}, {"Extrude Normal", "Extrude Component Along Normal"}, {"Delete", "Delete Component"}, {"Subdivide", "Subdivide Edge"},
                                         {"Spin Forward", "Spin Edge Forward"}, {"Edge Loop", "Select Edge Loop"}, {"Dissolve", "Dissolve Component"}, {"Collapse", "Collapse"}}),
        Ctx("Vertex", "V", kSomethingSel, {{"Weld", "Weld Points"}, {"Bevel", "Bevel"}, {"Delete", "Delete Component"}, {"Collapse", "Collapse"},
                                           {"Dissolve", "Dissolve Component"}, {"Disconnect", "Disconnect Component"}, {"Grow", "Grow Selection"}, {"Deselect All", "Deselect All"}}),
        Ctx("Object", "O", kSomethingSel, {{"Duplicate", "Duplicate"}, {"Merge", "Mesh Merge"}, {"Delete", "Delete Selected"}, {"Freeze", "Freeze Operator Stack"},
                                     {"Freeze Modeling", "Freeze Modeling"}, {"Freeze Transforms", "Freeze All Transforms"}, {"Hide/Unhide", "Hide/Unhide Selection"}, {"Deselect All", "Deselect All"}})}));
    r.push_back(MakeMenu("Mode", "Tab", {Ctx("", "OVEP", kAnySel, {{"Edge", "Edge Select Tool"}, {"Polygon", "Polygon Select Tool"}, {"Object", "Object Select Tool"}, {"Point", "Point Select Tool"},
                                                              {"Raycast Edge", "Raycast Edge Select Tool"}, {"Raycast Polygon", "Raycast Polygon Select Tool"}, {"Rectangle", "Rectangle Select Tool"}, {"Lasso", "Lasso Select Tool"}})}));
    r.push_back(MakeMenu("Transform", ".", {Ctx("", "OVEP", kAnySel, {{"View", "MCP Setting: Set Transform Ref View"}, {"Local", "MCP Setting: Set Transform Ref Local"}, {"Parent", "MCP Setting: Set Transform Ref Parent"}, {"Global", "MCP Setting: Set Transform Ref Global"},
                                                                {"Proportional", "Proportional Transform Tool"}, {"Invert Selection", "Invert Selection Using Filter"}, {"Select All", "Select All Using Filter"}, {"Deselect All", "Deselect All"}})}));
    return r;
}

// ---------------------------------------------------------------------------------------------------------------------------- the data file
// One line each:   pie <name>  [key=<key>]  /  context <name>  modes=OVEP  sel=any|nothing|something  view=any|persp|ortho  /  slot <W|E|S|N|NW|NE|SW|SE> <label><TAB><command>  /  end

std::string ToText(const std::vector<Menu>& menus) {
    std::ostringstream o;
    o << "# Pie menus (written by the add-on; edit freely, then run XsiPieReload)\n";
    for (const auto& m : menus) {
        o << "pie " << m.name; if (!m.key.empty()) o << "\tkey=" << m.key; o << "\n";
        for (const auto& c : m.contexts) {
            o << "context " << (c.name.empty() ? "-" : c.name) << "\tmodes=" << (c.modes.empty() ? "-" : c.modes) << " sel=" << (c.sel == kNothingSel ? "nothing" : c.sel == kSomethingSel ? "something" : "any")
              << " view=" << (c.view == kPerspView ? "persp" : c.view == kOrthoView ? "ortho" : "any") << "\n";
            for (int i = 0; i < 8; ++i) if (!c.slot[i].label.empty() || !c.slot[i].cmd.empty()) o << "slot " << kSlotNames[i] << " " << c.slot[i].label << "\t" << c.slot[i].cmd << "\n";
        }
        o << "end\n";
    }
    return o.str();
}

bool FromText(const std::string& text, std::vector<Menu>& out) {
    out.clear();
    std::istringstream in(text); std::string line;
    bool open = false;
    while (std::getline(in, line)) {
        const std::string t = Trim(line);
        if (t.empty() || t[0] == '#') continue;
        const size_t sp = t.find_first_of(" \t");
        const std::string word = t.substr(0, sp), rest = sp == std::string::npos ? std::string() : t.substr(sp + 1);
        if (word == "pie") {
            out.push_back(Menu()); open = true;
            const size_t tab = rest.find('\t');
            out.back().name = Trim(rest.substr(0, tab));
            if (tab != std::string::npos) { const std::string kv = Trim(rest.substr(tab + 1)); if (kv.compare(0, 4, "key=") == 0) out.back().key = Trim(kv.substr(4)); }
        } else if (word == "end") open = false;
        else if (word == "context" && open) {
            out.back().contexts.push_back(Context()); Context& c = out.back().contexts.back();
            const size_t tab = rest.find('\t');
            const std::string nm = Trim(rest.substr(0, tab)); c.name = nm == "-" ? std::string() : nm;
            std::istringstream opts(tab == std::string::npos ? std::string() : rest.substr(tab + 1)); std::string kv;
            while (opts >> kv) {
                const size_t eq = kv.find('='); if (eq == std::string::npos) continue;
                const std::string k = kv.substr(0, eq), v = kv.substr(eq + 1);
                if (k == "modes") c.modes = v == "-" ? std::string() : v;
                else if (k == "sel") c.sel = v == "nothing" ? kNothingSel : v == "something" ? kSomethingSel : kAnySel;
                else if (k == "view") c.view = v == "persp" ? kPerspView : v == "ortho" ? kOrthoView : kAnyView;
            }
        } else if (word == "slot" && open && !out.back().contexts.empty()) {
            const size_t sp2 = rest.find(' ');
            const std::string dir = rest.substr(0, sp2), body = sp2 == std::string::npos ? std::string() : rest.substr(sp2 + 1);
            int i = -1; for (int k = 0; k < 8; ++k) if (dir == kSlotNames[k]) i = k;
            if (i < 0) continue;
            const size_t tab = body.find('\t');
            Slot& s = out.back().contexts.back().slot[i];
            s.label = Trim(body.substr(0, tab)); s.cmd = tab == std::string::npos ? std::string() : Trim(body.substr(tab + 1));
        }
    }
    out.erase(std::remove_if(out.begin(), out.end(), [](const Menu& m) { return m.name.empty(); }), out.end());
    return !out.empty();
}

int ContextFor(const Menu& menu, const Where& w) {
    for (int i = 0; i < (int)menu.contexts.size(); ++i) {
        const Context& c = menu.contexts[(size_t)i];
        if (c.modes.find(w.mode) == std::string::npos) continue;
        if (c.sel == kNothingSel && w.anySelected) continue;
        if (c.sel == kSomethingSel && !w.anySelected) continue;
        if (c.view == kPerspView && w.ortho) continue;
        if (c.view == kOrthoView && !w.ortho) continue;
        return i;
    }
    return -1;
}

bool BuildRing(const Menu& menu, const Where& w, Ring& out) {
    out = Ring();
    const int ci = ContextFor(menu, w);
    if (ci < 0) return false;
    const Context& c = menu.contexts[(size_t)ci];
    out.title = menu.contexts.size() > 1 && !c.name.empty() ? c.name : menu.name;
    for (int i = 0; i < 8; ++i) { out.slot[i].label = c.slot[i].label.empty() ? c.slot[i].cmd : c.slot[i].label; out.slot[i].cmd = c.slot[i].cmd; }
    return true;
}

Ring RingOfContext(const Menu& menu, int ci) {
    Ring out;
    if (ci < 0 || ci >= (int)menu.contexts.size()) return out;
    const Context& c = menu.contexts[(size_t)ci];
    out.title = menu.contexts.size() > 1 && !c.name.empty() ? c.name : menu.name;
    for (int i = 0; i < 8; ++i) { out.slot[i].label = c.slot[i].label.empty() ? c.slot[i].cmd : c.slot[i].label; out.slot[i].cmd = c.slot[i].cmd; }
    return out;
}

// ---------------------------------------------------------------------------------------------------------------------------- keys

namespace {
struct NamedKey { const char* name; unsigned vk; };
const NamedKey kNamed[] = {{"Tab", VK_TAB}, {"Space", VK_SPACE}, {"Enter", VK_RETURN}, {"Esc", VK_ESCAPE}, {"Backspace", VK_BACK}, {"`", VK_OEM_3}, {".", VK_OEM_PERIOD}, {",", VK_OEM_COMMA}, {"/", VK_OEM_2},
                           {";", VK_OEM_1}, {"'", VK_OEM_7}, {"[", VK_OEM_4}, {"]", VK_OEM_6}, {"\\", VK_OEM_5}, {"-", VK_OEM_MINUS}, {"=", VK_OEM_PLUS}, {"Insert", VK_INSERT}, {"Delete", VK_DELETE},
                           {"Home", VK_HOME}, {"End", VK_END}, {"PageUp", VK_PRIOR}, {"PageDown", VK_NEXT}};
std::string Lower(std::string s) { for (auto& ch : s) ch = (char)std::tolower((unsigned char)ch); return s; }
}  // namespace

bool ParseKey(const std::string& text, unsigned& vk, int& mods) {
    vk = 0; mods = 0;
    std::string rest = Trim(text);
    for (;;) {
        const size_t plus = rest.find('+');
        if (plus == std::string::npos || plus == 0 || plus + 1 >= rest.size()) break;   // a lone "+" is the key itself
        const std::string m = Lower(Trim(rest.substr(0, plus)));
        if (m == "ctrl" || m == "control") mods |= kModCtrl; else if (m == "shift") mods |= kModShift; else if (m == "alt") mods |= kModAlt; else break;
        rest = Trim(rest.substr(plus + 1));
    }
    if (rest.empty()) return false;
    for (const auto& n : kNamed) if (Lower(rest) == Lower(n.name)) { vk = n.vk; return true; }
    if (rest.size() == 1 && std::isalnum((unsigned char)rest[0])) { vk = (unsigned)std::toupper((unsigned char)rest[0]); return true; }
    if ((rest[0] == 'F' || rest[0] == 'f') && rest.size() <= 3) { const int n = std::atoi(rest.c_str() + 1); if (n >= 1 && n <= 24) { vk = VK_F1 + (unsigned)n - 1; return true; } }
    return false;
}

std::string KeyLabel(unsigned vk, int mods) {
    std::string s;
    if (mods & kModCtrl) s += "Ctrl+"; if (mods & kModShift) s += "Shift+"; if (mods & kModAlt) s += "Alt+";
    for (const auto& n : kNamed) if (n.vk == vk) return s + n.name;
    if (vk >= VK_F1 && vk <= VK_F24) return s + "F" + std::to_string(vk - VK_F1 + 1);
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) return s + (char)vk;
    char buf[16]; std::snprintf(buf, sizeof buf, "key %u", vk); return s + buf;
}

const Menu* MenuForKey(const std::vector<Menu>& menus, unsigned vk, int mods) {
    for (const auto& m : menus) { unsigned k; int md; if (!m.key.empty() && ParseKey(m.key, k, md) && k == vk && md == mods) return &m; }
    return nullptr;
}

const Menu* KeyOwner(const std::vector<Menu>& menus, unsigned vk, int mods, const std::string& except) {
    for (const auto& m : menus) { unsigned k; int md; if (m.name != except && !m.key.empty() && ParseKey(m.key, k, md) && k == vk && md == mods) return &m; }
    return nullptr;
}

int SlotAt(double dx, double dy) {
    if (std::sqrt(dx * dx + dy * dy) < kInner * 0.7) return -1;
    double a = std::atan2(-dy, dx) * 180.0 / 3.14159265358979; if (a < 0) a += 360.0;
    int best = 0; double bd = 1e9;
    for (int i = 0; i < 8; ++i) { double d = std::fabs(a - kCentreDeg[i]); if (d > 180) d = 360 - d; if (d < bd) { bd = d; best = i; } }
    return best;
}

// ---------------------------------------------------------------------------------------------------------------------------- drawing

namespace {

ULONG_PTR g_token = 0; bool g_started = false;
bool Start() {
    if (!g_started) { Gdiplus::GdiplusStartupInput in; g_started = Gdiplus::GdiplusStartup(&g_token, &in, nullptr) == Gdiplus::Ok; }
    return g_started;
}

// The ring around (c, c): the wedges, their labels, the hub with the title; a line from the hub toward the pointer offset (pdx, pdy).
void DrawRing(Gdiplus::Graphics& g, float c, const Ring& ring, int hover, double pdx, double pdy) {
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias); g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAlias);
    Gdiplus::FontFamily ff(L"Segoe UI");
    Gdiplus::Font font(&ff, 13.0f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel), fontB(&ff, 13.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel), fontT(&ff, 11.0f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    Gdiplus::StringFormat sf; sf.SetAlignment(Gdiplus::StringAlignmentCenter); sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    for (int i = 0; i < 8; ++i) {
        const Item& it = ring.slot[i];
        const float a0 = (float)(-(kCentreDeg[i] + 22.0)), sweep = 44.0f;   // GDI+ angles run clockwise from east, screen y down
        Gdiplus::GraphicsPath path;
        path.AddArc(c - kRadius, c - kRadius, (float)kRadius * 2, (float)kRadius * 2, a0, sweep);
        path.AddArc(c - kInner, c - kInner, (float)kInner * 2, (float)kInner * 2, a0 + sweep, -sweep);
        path.CloseFigure();
        const bool hot = hover == i, empty = it.cmd.empty();
        Gdiplus::SolidBrush fill(hot ? Gdiplus::Color(120, 90, 150, 220) : (it.on ? Gdiplus::Color(60, 120, 124, 134) : Gdiplus::Color(empty ? 12 : 26, 110, 110, 116)));
        g.FillPath(&fill, &path);
        Gdiplus::Pen edge(hot ? Gdiplus::Color(230, 150, 200, 255) : Gdiplus::Color(empty ? 30 : 60, 150, 150, 158), hot ? 2.0f : 1.0f);
        g.DrawPath(&edge, &path);
    }
    for (int i = 0; i < 8; ++i) {   // the labels go on after every wedge, so a long one is not cut off by the next wedge
        const Item& it = ring.slot[i];
        if (it.label.empty()) continue;
        const double r = (kRadius + kInner) / 2.0 + 6, rad = kCentreDeg[i] * 3.14159265358979 / 180.0;
        const Gdiplus::PointF at((float)(c + std::cos(rad) * r), (float)(c - std::sin(rad) * r));
        const int n = MultiByteToWideChar(CP_UTF8, 0, it.label.c_str(), -1, nullptr, 0);
        std::wstring w((size_t)std::max(n, 1), L'\0'); MultiByteToWideChar(CP_UTF8, 0, it.label.c_str(), -1, &w[0], n); w.resize((size_t)std::max(n - 1, 0));
        Gdiplus::SolidBrush shade(Gdiplus::Color(200, 0, 0, 0));   // a soft shadow keeps the text readable over a see-through wedge
        g.DrawString(w.c_str(), -1, it.on ? &fontB : &font, Gdiplus::RectF(at.X - 63, at.Y - 10, 128, 22), &sf, &shade);
        Gdiplus::SolidBrush txt(it.cmd.empty() ? Gdiplus::Color(255, 150, 150, 156) : Gdiplus::Color(255, 244, 244, 248));
        g.DrawString(w.c_str(), -1, it.on ? &fontB : &font, Gdiplus::RectF(at.X - 64, at.Y - 11, 128, 22), &sf, &txt);
        if (it.on) { Gdiplus::SolidBrush dot(Gdiplus::Color(255, 255, 214, 90)); g.FillEllipse(&dot, at.X - 3, at.Y + 11, 6.0f, 6.0f); }
    }
    Gdiplus::SolidBrush hub(Gdiplus::Color(40, 40, 40, 44)); g.FillEllipse(&hub, c - kInner + 3, c - kInner + 3, (kInner - 3) * 2.0f, (kInner - 3) * 2.0f);
    Gdiplus::Pen hubEdge(Gdiplus::Color(60, 150, 150, 158), 1.0f); g.DrawEllipse(&hubEdge, c - kInner + 3, c - kInner + 3, (kInner - 3) * 2.0f, (kInner - 3) * 2.0f);
    {
        const int n = MultiByteToWideChar(CP_UTF8, 0, ring.title.c_str(), -1, nullptr, 0);
        std::wstring w((size_t)std::max(n, 1), L'\0'); MultiByteToWideChar(CP_UTF8, 0, ring.title.c_str(), -1, &w[0], n); w.resize((size_t)std::max(n - 1, 0));
        Gdiplus::SolidBrush t(Gdiplus::Color(255, 200, 200, 210)); g.DrawString(w.c_str(), -1, &fontT, Gdiplus::RectF(c - kInner, c - 9, (float)kInner * 2, 18), &sf, &t);
    }
    const double dl = std::sqrt(pdx * pdx + pdy * pdy);
    if (dl > 8) {
        const double k = std::min(dl, (double)kRadius) / dl;
        Gdiplus::Pen ptr(Gdiplus::Color(200, 255, 255, 255), 2.0f); ptr.SetEndCap(Gdiplus::LineCapRound); ptr.SetStartCap(Gdiplus::LineCapRound);
        g.DrawLine(&ptr, c + (float)(pdx / dl * (kInner - 8)), c + (float)(pdy / dl * (kInner - 8)), c + (float)(pdx * k * 0.35 + pdx / dl * (kInner - 8) * 0.65), c + (float)(pdy * k * 0.35 + pdy / dl * (kInner - 8) * 0.65));
    }
}

}  // namespace

int RingSize() { return (kRadius + kPad) * 2; }

bool RenderRing(const Ring& ring, int hover, double pdx, double pdy, std::vector<unsigned>& pixels) {
    if (!Start()) return false;
    const int S = RingSize();
    pixels.assign((size_t)S * (size_t)S, 0u);
    Gdiplus::Bitmap bmp(S, S, S * 4, PixelFormat32bppPARGB, (BYTE*)pixels.data());
    Gdiplus::Graphics g(&bmp);
    g.Clear(Gdiplus::Color(0, 0, 0, 0));
    DrawRing(g, (float)S / 2, ring, hover, pdx, pdy);
    return true;
}

void StopGraphics() { if (g_started) { Gdiplus::GdiplusShutdown(g_token); g_started = false; } }

// ---------------------------------------------------------------------------------------------------------------------------- the controller

void Controller::Draw() {
    POINT pt = host_.Cursor();
    host_.Present(cx_, cy_, ring_, hover_, pt.x - cx_, pt.y - cy_);
    last_ = pt;
}

void Controller::Open(const Menu& menu, unsigned vk) {
    Ring ring;
    if (!BuildRing(menu, host_.Here(), ring)) { host_.Say(menu.name + " pie: none of its contexts fits the current selection"); return; }
    for (auto& s : ring.slot) s.on = !s.cmd.empty() && host_.OnState(s.cmd);
    const POINT pt = host_.Cursor();
    const RECT wa = host_.WorkArea(pt);
    const int m = kRadius + 4;   // the ring stays on the screen
    cx_ = std::max((int)wa.left + m, std::min((int)wa.right - m, (int)pt.x)); cy_ = std::max((int)wa.top + m, std::min((int)wa.bottom - m, (int)pt.y));
    if (cx_ != pt.x || cy_ != pt.y) host_.MoveCursor(cx_, cy_);   // (as Blender does: the pointer goes to the middle of the pie)
    ring_ = ring; name_ = menu.name; vk_ = vk; openedAt_ = host_.Now(); sticky_ = false; hover_ = -1; active_ = true;
    Draw();
    host_.Say(menu.name + " pie: move toward a choice and release the key (or tap the key and click)");
}

void Controller::Close() {
    if (!active_) return;
    active_ = false; hover_ = -1;
    host_.Hide();
}

void Controller::Choose(int slot) {
    const std::string cmd = (slot >= 0 && slot < 8) ? ring_.slot[slot].cmd : std::string();
    Close();
    if (!cmd.empty()) host_.Run(cmd);
}

bool Controller::KeyDown(unsigned vk, int mods, bool repeat) {
    if (active_) {
        if (vk == VK_ESCAPE) { Close(); host_.Say("Pie menu closed"); return true; }
        if (vk == vk_) { if (!repeat && sticky_) Close(); return true; }   // the key again closes a tapped-open pie
        return true;                                                       // nothing else reaches Softimage while a pie is open
    }
    const Menu* m = MenuForKey(menus_, vk, mods);
    if (!m) return false;
    const POINT pt = host_.Cursor();
    if (!host_.OverView(pt)) return false;   // only over the 3D views
    if (repeat) return true;
    Open(*m, vk);
    return active_;
}

bool Controller::KeyUp(unsigned vk) {
    if (!active_ || vk != vk_) return false;
    if (host_.Now() - openedAt_ < 250 && hover_ < 0) { sticky_ = true; host_.Say(name_ + " pie: click a choice (Esc or right click closes)"); return true; }   // a tap: stays open
    Choose(hover_);   // a hold: the choice under the pointer (none in the middle = cancel)
    return true;
}

bool Controller::Click(bool left) {
    if (!active_) return false;
    if (left) Choose(hover_); else { Close(); host_.Say("Pie menu closed"); }
    return true;
}

void Controller::Tick() {
    if (!active_) return;
    const POINT pt = host_.Cursor();
    if (!sticky_ && !host_.KeyHeld(vk_)) { KeyUp(vk_); return; }   // the key-up got lost: treat it as released
    const int h = SlotAt(pt.x - cx_, pt.y - cy_);
    if (h != hover_) { hover_ = h; Draw(); }
    else if (pt.x != last_.x || pt.y != last_.y) Draw();   // the pointer line follows the mouse
}

}  // namespace pie
