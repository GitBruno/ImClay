# ImClay

The flex engine for **Dear ImGui**: Clay lays out the tree, ImClay paints it and places any ImGui widget in a cell. Overflow uses **ImGui scrollbars**.

![preview](preview.png)

| Layer | Role |
|-------|------|
| [Clay](https://github.com/nicbarker/clay) (`libs/clay/clay.h`) | Flex, clip, grow/fit/fixed |
| **ImClay** | Fonts, window I/O, `ImDrawList`, widget hosts, ImGui scrollbars |
| Dear ImGui | Theme, input, docking, **every widget**, **scrollbars** |

`BeginFrame` / `EndFrame` must run inside `ImGui::Begin` / `End`. Each widget cell gets the cursor and item width — `Button`, `BeginCombo`, `InputText`, tables, and the rest work without ImClay wrapping them.

## Demo

**Bizzbee** — project manager with. Inbox, Today, Forecast, **Projects**, Outline, Done. **When** is the start date. **Deadline** is the must-by date. **Flag** pulls work into Today and Forecast. **Tags** filter every view. A project is a root task with children. Chrome is RigKit-style: `BeginMainMenuBar`, a dock host, and real **Views / Tasks / Inspector** windows you can drag. Tasks persist in `<exeDir>/data/bizzbee.sqlite`. Session document: [`examples/demo/bizzbee.rig`](examples/demo/bizzbee.rig). ImClay stays a standalone library; it does not link RigKit.

```bash
cmake -S . -B build
cmake --build build --config Release
./build/Bizzbee
./build/Bizzbee --smoke-sqlite
```

| Key | Action |
|-----|--------|
| Ctrl+1–6 | Inbox / Today / Forecast / Projects / Outline / Done |
| Ctrl+N | New sibling |
| Ctrl+Enter | New child |
| Ctrl+L | Flag |
| Alt+← / Alt+→ | Outdent / indent |
| Ctrl+S | Save (also saves when you change tasks) |

GLFW and the SQLite amalgamation are fetched automatically. Pass `-DIMCLAY_BUILD_DEMO=OFF` to skip the app.

## Repo layout

```
include/ImClay/     Public API
src/ImClay.cpp      Clay → ImDrawList + widget hosts + scrollbars
examples/demo/      Bizzbee (SQLite project manager) + bizzbee.rig
libs/clay/          Vendored Clay header
```

## Usage

```cpp
#include "ImClay/ImClay.h"
#include "imgui.h"

ImClay::Context ctx;

ImGui::Begin("Panel");
if (ImClay::BeginFrame(ctx)) {
    CLAY_AUTO_ID({ .layout = {
        .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_GROW() },
        .padding = ImClay::Pad(),
        .childGap = ImClay::GapY(),
        .layoutDirection = CLAY_TOP_TO_BOTTOM
    }, .backgroundColor = ImClay::Col(ImGuiCol_ChildBg), .cornerRadius = ImClay::Rounding() }) {
        ImClay::WidgetRow([&](const ImClay::Host&) {
            if (ImGui::BeginCombo("##filter", preview)) {
                ImGui::EndCombo();
            }
        });

        IMCLAY_SCROLL(CLAY_ID("list"), Clay_Sizing{ CLAY_SIZING_GROW(), CLAY_SIZING_GROW() }) {
            // overflowing children — ImGui thumb + wheel
        }
    }
    ImClay::EndFrame(ctx);
}
ImGui::End();
```

`BeginFrame` lazy-inits, binds `GetFont()`, and sizes Clay to the content region. `EndFrame` renders widgets and ImGui scrollbars, then `Dummy`s so the window keeps the layout size.

### Scroll

`BeginScroll` / `IMCLAY_SCROLL` clip a cell and wire `Clay_GetScrollOffset()`. When content overflows, ImClay draws Dear ImGui scrollbars (thumb drag and mouse wheel). Wheel stays with a hovered ImGui item (combo, slider, …). For horizontal: `IMCLAY_SCROLL(id, sizing, false, true)`.

If you open a clip yourself, set `.clip.childOffset = Clay_GetScrollOffset()` or the bar will not move the content.

### Sizing widgets

| Helper | Cell size |
|--------|-----------|
| `Frame()` | Grow × frame height |
| `WidgetRow` | Grow × last-frame item height |
| `WidgetFit` | Last-frame `GetItemRectSize` (first frame uses a guess) |
| `Fixed(ImVec2)` / `CalcButtonSize` | Explicit |

Pass `host.size` into widgets that take a size. Item width is already pushed for combo / input / slider.

### Theme tokens

`Col(ImGuiCol)`, `Rounding()`, `Pad()` / `PadFrame()`, `Gap()` / `GapY()` map Clay boxes onto the active ImGui style. `SetDebug(true)` opens Clay’s inspector.

## Licence

ImClay: MIT. Clay and Dear ImGui use their own licences.
