# XsiPieMenu

Pie menus for Softimage 2015 SP2, in the style of Blender (and of ISX). Hold a key over a 3D view, move the mouse toward one of eight choices and release the key. Nothing else is installed or changed in Softimage.

- **Hold and flick.** Hold the key, move toward a choice (the direction decides, not the distance), release. Releasing in the middle cancels.
- **Tap and click.** A quick tap leaves the ring open; click a choice. Esc, a right click, or the key again closes it.
- **Context aware.** Each pie has one or more contexts; the first whose conditions hold is the one that opens: selection filter (Object / Vertex / Edge / Polygon), whether anything is selected, perspective or orthographic view. The default Modeling pie offers different operations for polygons, edges, vertices, objects, and creation tools when nothing is selected. If no context fits, the key goes to Softimage as usual.
- **Only over a 3D view**, and never while typing in a text field.
- The tool of the current selection filter is marked on the Mode pie.

## Default pies

| Key | Pie | Contents |
|---|---|---|
| `D` | Modeling | context aware (see above) |
| `Z` | Display | wireframe, shaded, textured, constant, hidden line, bounding box, wire on shaded, depth cue |
| `` ` `` | View | front, right, perspective, top, frame all, frame selection, maximize, isometric |
| `Tab` | Mode | edge, polygon, object, point, raycast and rectangle / lasso selection tools |
| `.` | Transform | reference frame (view, local, parent, global), proportional, invert / select / deselect all |

All 61 default commands exist in Softimage 2015 SP2 (`XsiPieCheck` verifies this).

## The Pie Menu Editor

Run `XsiPieEditor` (it can be given a hotkey or a toolbar button like any command) to open the editor; changes are saved as you go and take effect at once.

- **Pies (left):** make, copy, rename and delete pies; give each pie its key: click the key box, press the key (with Ctrl / Shift / Alt if you want them), click **Set Key**. A key another pie already has is offered to you (take it away from that pie, or leave things as they are). **No Key** removes it.
- **Contexts (middle):** a pie can have several; the first (from the top) whose conditions fit opens. Each has the selection filters it is for, nothing / something selected, and perspective / orthographic.
- **Ring (right):** click a slot to give it a label and a command (pick from Softimage's command list or type a command name, or `vbs:` / `py:` and script code); drag one slot onto another to swap them. **Empty Slot** clears one.
- **Reset All Pies** puts the built-in set back.

The editor window takes its own keystrokes, so typing in it never triggers Softimage hotkeys.

## Editing the pies as text

The first start writes `<user folder>\XsiPieMenu\pies.txt`. Edit it (`XsiPieEdit` opens it), then run `XsiPieReload`. One line each:

```
pie <name>	key=<key>                      Ctrl+, Shift+, Alt+ allowed; Tab, Space, `, ., F1..F24 ...
context <name>	modes=OVEP sel=any|nothing|something view=any|persp|ortho
slot <W|E|S|N|NW|NE|SW|SE> <label>	<command>
end
```

A command is the name of a Softimage command (what `Application.Commands` lists, as in the menus), or `vbs:<code>` / `py:<code>` to run script code.

## Commands

| Command | |
|---|---|
| `XsiPieReload` | read `pies.txt` again |
| `XsiPieEditor` | open or close the Pie Menu Editor |
| `XsiPieEdit` | open `pies.txt` in Notepad |
| `XsiPieCheck` | list the pie choices whose command Softimage does not know |
| `XsiPieStart` | start the pie menus (they start with Softimage) |
| `XsiPieTest` | drive the pies from a script (used by the tests) |

## How it works

`src/pie.cpp` holds the menu data, the GDI+ ring drawing and the open / choose behaviour, with no Softimage dependency; `src/pie_test.cpp` tests it (`build\pie_test.exe`). `src/editor.cpp` is the editor window. `src/plugin.cpp` connects it all to Softimage: one `WH_GETMESSAGE` hook on Softimage's main thread takes the keys and clicks the pie uses (turning them into `WM_NULL`), a timer follows the pointer, the ring is a click-through layered window, and a choice runs on the next timer tick (never from inside the hook).

Softimage loads the add-on once to read what it registers, calls `XSILoadPlugin`, unloads it again (without `XSIUnloadPlugin`) and then loads it for use. So `XSILoadPlugin` only registers; the hook and timer start from the startup event (or the first command) and are removed when the library unloads.

Known limits: the orthographic-view condition is not read yet (a `view=ortho` / `persp` context never filters), and a pie's key is its own setting, not an entry in Softimage's keyboard mapping (a pie key over a 3D view wins over Softimage's own binding of it).

## Build

`build.bat` builds `build\pie_test.exe` (and runs nothing), then the add-on into `workgroup\Addons\XsiPieMenu\Application\Plugins` (set `PLUGDIR` to build somewhere else, for example while Softimage runs; never replace a loaded DLL). The Softimage SDK is not part of this repository: `XSISDK_ROOT` defaults to `C:\Program Files\Autodesk\Softimage 2015 SP2\XSISDK`. Visual Studio 2022 (C++17).
