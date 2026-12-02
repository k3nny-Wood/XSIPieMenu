// Tests of the pie behaviour without Softimage.   pie_test.exe [--shot out.bmp]   exit code 0 = every check passed
#include "pie.h"
#include <cstdio>
#include <cstring>
#include <map>

using namespace pie;

namespace {

int g_fail = 0;
void Check(bool ok, const char* what) { std::printf("%s: %s\n", what, ok ? "OK" : "FAIL"); if (!ok) ++g_fail; }

// A host whose pointer, clock and keys the test sets, recording what the controller does.
struct FakeHost : Host {
    POINT at = {500, 400};
    unsigned long now = 1000;
    std::map<unsigned, bool> held;
    bool view = true;
    Where where;
    RECT work = {0, 0, 1920, 1080};
    std::vector<std::string> ran, said;
    int shown = 0, hidden = 0, hover = -2;
    POINT cursorSet = {-1, -1};
    POINT Cursor() override { return at; }
    bool KeyHeld(unsigned vk) override { return held[vk]; }
    unsigned long Now() override { return now; }
    bool OverView(const POINT&) override { return view; }
    Where Here() override { return where; }
    bool OnState(const std::string& cmd) override { return cmd == "Edge Select Tool"; }
    RECT WorkArea(const POINT&) override { return work; }
    void MoveCursor(int x, int y) override { at.x = x; at.y = y; cursorSet = at; }
    void Present(int, int, const Ring&, int h, double, double) override { ++shown; hover = h; }
    void Hide() override { ++hidden; }
    void Run(const std::string& cmd) override { ran.push_back(cmd); }
    void Say(const std::string& t) override { said.push_back(t); }
};

void WriteBmp(const char* path, const std::vector<unsigned>& px, int size) {
    FILE* f = std::fopen(path, "wb"); if (!f) return;
    BITMAPFILEHEADER fh = {}; BITMAPINFOHEADER ih = {};
    ih.biSize = sizeof ih; ih.biWidth = size; ih.biHeight = -size; ih.biPlanes = 1; ih.biBitCount = 32; ih.biCompression = BI_RGB;
    fh.bfType = 0x4D42; fh.bfOffBits = sizeof fh + sizeof ih; fh.bfSize = fh.bfOffBits + (DWORD)px.size() * 4;
    std::fwrite(&fh, sizeof fh, 1, f); std::fwrite(&ih, sizeof ih, 1, f);
    std::vector<unsigned> flat(px.size());   // over a mid grey, so the translucent wedges can be seen
    for (size_t i = 0; i < px.size(); ++i) {
        const unsigned p = px[i], a = p >> 24; auto ch = [&](unsigned c) { return (c & 255) + (90u * (255 - a)) / 255; };
        flat[i] = (ch(p >> 16) << 16) | (ch(p >> 8) << 8) | ch(p);
    }
    std::fwrite(flat.data(), 4, flat.size(), f); std::fclose(f);
}

}  // namespace

int main(int argc, char** argv) {
    // ---- the data
    {
        const auto defaults = DefaultMenus();
        std::vector<Menu> back;
        const bool parsed = FromText(ToText(defaults), back);
        Check(parsed && ToText(back) == ToText(defaults), "the menus survive writing and reading");
        bool all8 = true; for (const auto& m : defaults) for (const auto& c : m.contexts) for (int i = 0; i < 8; ++i) if (c.slot[i].cmd.empty()) all8 = false;
        Check(all8 && defaults.size() == 5, "every default choice has a command");
        std::vector<Menu> junk;
        Check(!FromText("nothing useful\n# comment\n", junk), "a file without pies gives none");
        std::vector<Menu> odd;
        FromText("pie Mine\tkey=Ctrl+Shift+K\ncontext Only\tmodes=E sel=something view=ortho\nslot NE Go\tvbs:Application.LogMessage \"x\"\nend\n", odd);
        Check(odd.size() == 1 && odd[0].key == "Ctrl+Shift+K" && odd[0].contexts[0].slot[5].label == "Go" && odd[0].contexts[0].slot[5].cmd == "vbs:Application.LogMessage \"x\""
              && odd[0].contexts[0].modes == "E" && odd[0].contexts[0].sel == kSomethingSel && odd[0].contexts[0].view == kOrthoView, "a hand written pie is read");
    }
    // ---- keys
    {
        unsigned vk; int mods;
        Check(ParseKey("D", vk, mods) && vk == 'D' && mods == 0, "key D");
        Check(ParseKey("ctrl+shift+Tab", vk, mods) && vk == VK_TAB && mods == (kModCtrl | kModShift), "key Ctrl+Shift+Tab");
        Check(ParseKey("`", vk, mods) && vk == VK_OEM_3, "key `");
        Check(ParseKey("F5", vk, mods) && vk == VK_F5, "key F5");
        Check(!ParseKey("Banana", vk, mods), "a bad key is refused");
        Check(KeyLabel(VK_TAB, kModAlt) == "Alt+Tab" && KeyLabel('Z', 0) == "Z", "key labels");
        const auto menus = DefaultMenus();
        const Menu* m = MenuForKey(menus, 'D', 0);
        Check(m && m->name == "Modeling" && !MenuForKey(menus, 'D', kModShift), "a key finds its pie, the modifiers must match");
    }
    // ---- the ring
    {
        const double d = 100;
        Check(SlotAt(-d, 0) == 0 && SlotAt(d, 0) == 1 && SlotAt(0, d) == 2 && SlotAt(0, -d) == 3, "the four main directions");
        Check(SlotAt(-d, -d) == 4 && SlotAt(d, -d) == 5 && SlotAt(-d, d) == 6 && SlotAt(d, d) == 7, "the four diagonals");
        Check(SlotAt(3, 3) == -1 && SlotAt(0, -1000) == 3, "the middle is nothing, distance does not matter");
    }
    // ---- the context
    {
        const auto menus = DefaultMenus();
        const Menu& modeling = *MenuForKey(menus, 'D', 0);
        Where w; w.mode = 'P'; w.anySelected = true;
        Ring r; Check(BuildRing(modeling, w, r) && r.title == "Polygon" && r.slot[0].label == "Bevel", "polygon mode with a selection");
        w.mode = 'E'; Check(BuildRing(modeling, w, r) && r.title == "Edge", "edge mode");
        w.mode = 'V'; w.anySelected = false; Check(BuildRing(modeling, w, r) && r.title == "Create", "nothing selected in a component mode: the create ring");
        w.mode = 'O'; w.anySelected = false; Check(!BuildRing(modeling, w, r), "no context fits: nothing opens");
        w.anySelected = true; Check(BuildRing(modeling, w, r) && r.title == "Object", "object mode");
        w.ortho = true; Check(BuildRing(*MenuForKey(menus, 'Z', 0), w, r) && r.title == "Display", "a single context pie shows its own name");
    }
    // ---- the behaviour
    {
        FakeHost h; Controller c(h); c.Menus() = DefaultMenus();
        const unsigned Z = 'Z';
        h.where.mode = 'O'; h.where.anySelected = true;
        // hold, flick to the east (Shaded), release
        Check(c.KeyDown(Z, 0, false) && c.Active() && h.shown == 1, "the key opens the pie");
        Check(c.KeyDown(Z, 0, true), "key repeat does nothing but is swallowed");
        h.held[Z] = true; h.at.x += 90; h.now += 400; c.Tick();
        Check(c.Hover() == 1 && h.hover == 1, "moving east hovers the east slot");
        h.held[Z] = false; Check(c.KeyUp(Z) && !c.Active() && h.ran.size() == 1 && h.ran[0] == "Set Shaded Display Mode" && h.hidden == 1, "release takes the hovered choice");
        // a tap
        h.ran.clear(); h.at = {500, 400}; h.now += 1000;
        c.KeyDown(Z, 0, false); h.now += 100; Check(c.KeyUp(Z) && c.Active() && c.Sticky() && h.ran.empty(), "a quick tap leaves the pie open");
        h.at.y -= 80; c.Tick(); Check(c.Hover() == 3, "moving north hovers the north slot");
        Check(c.Click(true) && !c.Active() && h.ran.size() == 1 && h.ran[0] == "Set Constant Display Mode", "a click in a tapped pie takes the hovered choice");
        h.ran.clear();
        h.at = {500, 400}; h.now += 1000; c.KeyDown(Z, 0, false); h.now += 100; c.KeyUp(Z); h.at.y += 80; c.Tick();
        Check(c.Hover() == 2 && c.Click(true) && h.ran.size() == 1 && h.ran[0] == "Set Textured Display Mode", "moving south takes the south choice");
        h.ran.clear();
        // release in the middle cancels
        h.at = {500, 400}; h.now += 1000; c.KeyDown(Z, 0, false); h.held[Z] = true; h.now += 400; c.Tick(); h.held[Z] = false; c.KeyUp(Z);
        Check(!c.Active() && h.ran.empty(), "releasing in the middle cancels");
        // Esc and right click
        h.now += 1000; c.KeyDown(Z, 0, false); Check(c.KeyDown(VK_ESCAPE, 0, false) && !c.Active(), "Esc closes the pie");
        h.now += 1000; c.KeyDown(Z, 0, false); Check(c.Click(false) && !c.Active() && h.ran.empty(), "a right click closes the pie");
        // other keys are swallowed while open; a key that is not a pie's is not
        h.now += 1000; c.KeyDown(Z, 0, false); Check(c.KeyDown('Q', 0, false), "other keys are swallowed while a pie is open"); c.Close();
        Check(!c.KeyDown('Q', 0, false), "a key that is not a pie's goes to Softimage");
        Check(!c.KeyDown(Z, kModAlt, false), "the modifiers must be the pie's");
        h.view = false; Check(!c.KeyDown(Z, 0, false) && !c.Active(), "the pointer must be over a 3D view");
        h.view = true;
        // a lost key-up
        h.at = {500, 400}; h.now += 1000; c.KeyDown(Z, 0, false); h.held[Z] = true; h.now += 400; h.at.x -= 90; c.Tick(); h.held[Z] = false; c.Tick();
        Check(!c.Active() && h.ran.size() == 1 && h.ran[0] == "Set Wireframe Display Mode", "a lost key-up is noticed");
        // the ring stays on the screen
        h.ran.clear(); h.at = {10, 10}; h.now += 1000; c.KeyDown(Z, 0, false);
        Check(h.cursorSet.x == kRadius + 4 && h.cursorSet.y == kRadius + 4, "near an edge the pointer moves to the middle of the ring"); c.Close();
        // a pie with no matching context does not open
        h.at = {500, 400}; h.where.mode = 'O'; h.where.anySelected = false; h.now += 1000;
        Check(!c.KeyDown('D', 0, false) && !c.Active(), "no fitting context: nothing opens, the key is left to Softimage");
    }
    // ---- the picture
    {
        Ring ring; Where w; w.mode = 'P'; w.anySelected = true;
        BuildRing(DefaultMenus()[2], w, ring);
        ring.slot[0].on = true;
        std::vector<unsigned> px;
        Check(RenderRing(ring, 5, 60, -50, px) && (int)px.size() == RingSize() * RingSize(), "the ring is drawn");
        const int S = RingSize(); const unsigned corner = px[0], ringPixel = px[(size_t)(S / 2 - (kRadius + kInner) / 2) * S + (size_t)(S / 2 + 1)];
        Check((corner >> 24) == 0 && (ringPixel >> 24) > 0, "outside the ring is clear, a wedge is painted");
        for (int i = 1; i < argc - 0; ++i) if (!std::strcmp(argv[i], "--shot") && i + 1 < argc) { WriteBmp(argv[i + 1], px, S); std::printf("wrote %s\n", argv[i + 1]); }
    }
    StopGraphics();
    std::printf(g_fail ? "FAILED: %d\n" : "all passed\n", g_fail);
    return g_fail ? 1 : 0;
}
