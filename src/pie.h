// Pie menus for Softimage: the menu data, the ring drawing and the open / choose behaviour. Win32 and GDI+ only (no Softimage SDK), so
// the whole behaviour can be tested outside Softimage (pie_test.exe). plugin.cpp connects it to Softimage through a Host.
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <string>
#include <vector>

namespace pie {

extern const char* const kSlotNames[8];   // W, E, S, N, NW, NE, SW, SE (Blender's order)

struct Slot { std::string label, cmd; };

enum SelWhen { kAnySel, kNothingSel, kSomethingSel };
enum ViewWhen { kAnyView, kPerspView, kOrthoView };

// One set of eight choices and the conditions under which it is the one shown. `modes` lists the selection filters it applies to:
// O object, V vertex, E edge, P polygon.
struct Context {
    std::string name, modes = "OVEP";
    SelWhen sel = kAnySel;
    ViewWhen view = kAnyView;
    Slot slot[8];
};

enum { kModShift = 1, kModCtrl = 2, kModAlt = 4 };

struct Menu {
    std::string name;
    std::string key;                 // "D", "Tab", "`", "F5", "Ctrl+Shift+D": what opens it (empty: no key)
    std::vector<Context> contexts;   // the first whose conditions hold is the one that opens
};

// What the pie needs to know about the scene to pick a context.
struct Where {
    char mode = 'O';                 // O, V, E or P
    bool anySelected = false;
    bool ortho = false;
};

// One choice of the ring as drawn.
struct Item { std::string label, cmd; bool on = false; };
struct Ring { std::string title; Item slot[8]; };

std::vector<Menu> DefaultMenus();
std::string ToText(const std::vector<Menu>& menus);
bool FromText(const std::string& text, std::vector<Menu>& out);
int ContextFor(const Menu& menu, const Where& where);   // index of the first context that fits, -1 when none
bool BuildRing(const Menu& menu, const Where& where, Ring& out);   // false: no context fits
Ring RingOfContext(const Menu& menu, int context);   // the ring of one given context (the editor's picture)

bool ParseKey(const std::string& text, unsigned& vk, int& mods);
std::string KeyLabel(unsigned vk, int mods);
const Menu* MenuForKey(const std::vector<Menu>& menus, unsigned vk, int mods);
const Menu* KeyOwner(const std::vector<Menu>& menus, unsigned vk, int mods, const std::string& except);   // another pie with that key, or null

int SlotAt(double dx, double dy);   // the slot a pointer offset from the centre points at (screen y down); -1 in the middle

const int kRadius = 128, kInner = 36, kPad = 24;
int RingSize();   // the width and height of the ring's picture
// Draws the ring into a top-down 32 bit premultiplied-alpha picture of RingSize() squared; (pdx, pdy) is the pointer's offset from the centre.
bool RenderRing(const Ring& ring, int hover, double pdx, double pdy, std::vector<unsigned>& pixels);
void StopGraphics();   // releases GDI+ (when the add-on unloads)

// What the controller asks of its surroundings. The plug-in answers with real windows and Softimage; the test with a script.
class Host {
public:
    virtual ~Host() {}
    virtual POINT Cursor() = 0;
    virtual bool KeyHeld(unsigned vk) = 0;
    virtual unsigned long Now() = 0;                          // milliseconds
    virtual bool OverView(const POINT& at) = 0;               // true when the pointer is over a 3D view
    virtual Where Here() = 0;                                 // the selection filter, the selection and the view
    virtual bool OnState(const std::string& cmd) { (void)cmd; return false; }   // whether a command's state is switched on (drawn marked)
    virtual RECT WorkArea(const POINT& at) = 0;               // the screen area the ring has to stay inside
    virtual void MoveCursor(int x, int y) = 0;
    virtual void Present(int cx, int cy, const Ring& ring, int hover, double pdx, double pdy) = 0;   // show or update the ring
    virtual void Hide() = 0;
    virtual void Run(const std::string& cmd) = 0;             // do a choice
    virtual void Say(const std::string& text) = 0;            // a line for the status / log
};

// A key opens the ring around the pointer. Move toward a choice and release the key (or click) to take it; a quick tap leaves the pie
// open so a choice can be clicked. The direction decides, not the distance. Esc, a right click or the key again closes it.
class Controller {
public:
    explicit Controller(Host& host) : host_(host) {}
    std::vector<Menu>& Menus() { return menus_; }
    bool Active() const { return active_; }
    int Hover() const { return hover_; }
    bool Sticky() const { return sticky_; }
    // Each returns true when the event was the pie's and must not reach Softimage.
    bool KeyDown(unsigned vk, int mods, bool repeat);
    bool KeyUp(unsigned vk);
    bool Click(bool left);
    void Tick();   // about every 15 ms: the hover follows the pointer
    void Open(const Menu& menu, unsigned vk);
    void Close();
private:
    void Choose(int slot);
    void Draw();
    Host& host_;
    std::vector<Menu> menus_;
    bool active_ = false, sticky_ = false;
    std::string name_;
    Ring ring_;
    int cx_ = 0, cy_ = 0, hover_ = -1;
    unsigned vk_ = 0;
    unsigned long openedAt_ = 0;
    POINT last_ = {-1, -1};
};

}  // namespace pie
