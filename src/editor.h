// The Pie Menu Editor: a window to make and change the pies and their keys (no Softimage SDK: plugin.cpp supplies what it needs through EditorHost).
#pragma once
#include "pie.h"

namespace pie {

class EditorHost {
public:
    virtual ~EditorHost() {}
    virtual std::vector<Menu>& Menus() = 0;                 // the live pies (the editor changes them in place)
    virtual void Save() = 0;                                // write them to the pies file
    virtual Where Here() = 0;                               // the selection filter and selection now ("opens now with ...")
    virtual std::vector<std::string> CommandNames() = 0;    // Softimage's command names, for the command box
};

void ToggleEditor(EditorHost& host);   // open the window, or close it when it is open
bool EditorOwns(HWND window);          // true for the editor's window and its controls
bool EditorKey(MSG* msg);              // a key message for the editor: handled here (true: the message is taken)
void EditorClose();                    // when the add-on goes away

// What the buttons do, also used by the test: give a pie a key ("" = none). `force` takes the key away from another pie that has it.
// Returns "" when done, otherwise why not.
std::string EditorSetKey(EditorHost& host, const std::string& pie, const std::string& key, bool force);
std::string EditorStatus();            // the line at the bottom of the window (for the test)
bool EditorSnapshot(const char* bmpPath);   // the window as a picture (for the test)

}  // namespace pie
