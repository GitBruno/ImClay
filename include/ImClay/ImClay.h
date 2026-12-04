#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>

#include "imgui.h"
#include "clay.h"

namespace ImClay {

struct FontSlot {
	ImFont* font = nullptr;
	float size = 16.f;
};

struct Context {
	void* arenaMemory = nullptr;
	size_t arenaBytes = 0;
	bool initialized = false;

	struct MeasureFonts {
		static constexpr int kMaxFonts = 16;
		FontSlot slots[kMaxFonts]{};
		int count = 0;
	} measure;

	void* store = nullptr;
};

// A Clay-sized host. Call any ImGui widget inside Widget() / after BeginItem().
struct Host {
	ImVec2 pos{};
	ImVec2 size{};
	ImDrawList* drawList = nullptr;
	uint32_t id = 0;

	ImVec2 Max() const { return ImVec2(pos.x + size.x, pos.y + size.y); }
	ImVec2 Centered(ImVec2 itemSize) const {
		return ImVec2(pos.x + (size.x - itemSize.x) * 0.5f, pos.y + (size.y - itemSize.y) * 0.5f);
	}
};

using WidgetFn = std::function<void(const Host&)>;

bool Init(Context& ctx, int width, int height, size_t maxElements = 8192);
void Shutdown(Context& ctx);
void SetLayoutDimensions(Context& ctx, int width, int height);
void SetPointerState(Context& ctx, float x, float y, bool pointerDown);
void UpdateScrollContainers(Context& ctx, bool enableDragScroll, float wheelX, float wheelY, float deltaTime);
void BeginLayout(Context& ctx);
Clay_RenderCommandArray EndLayout(Context& ctx, float deltaTime);
void Render(const Clay_RenderCommandArray& commands, ImDrawList* drawList, const FontSlot* fonts, int fontCount, ImVec2 offset = ImVec2(0, 0));
void Render(Context& ctx, const Clay_RenderCommandArray& commands, ImDrawList* drawList, ImVec2 offset = ImVec2(0, 0));
void SetMeasureFonts(Context& ctx, const FontSlot* fonts, int fontCount);
void HandleClayError(Clay_ErrorData errorData);
void SetDebug(bool enabled);

// Call inside ImGui::Begin/End. Wires size, mouse, fonts; pairs with EndFrame().
bool BeginFrame(Context& ctx);
void EndFrame(Context& ctx);
void SyncInput(Context& ctx, ImVec2 origin, ImVec2 avail, bool dragScroll = true);

// Clip + Clay_GetScrollOffset(). Vertical clips stack TOP_TO_BOTTOM.
// Overflow uses Dear ImGui scrollbars (thumb + wheel).
void BeginScroll(Clay_Sizing sizing, bool vertical = true, bool horizontal = false);
void BeginScroll(Clay_ElementId id, Clay_Sizing sizing, bool vertical = true, bool horizontal = false);
void BeginScroll(Clay_ElementDeclaration decl);
void EndScroll();

struct ScrollScope {
	ScrollScope(Clay_Sizing sizing, bool vertical = true, bool horizontal = false);
	ScrollScope(Clay_ElementId id, Clay_Sizing sizing, bool vertical = true, bool horizontal = false);
	~ScrollScope();
	ScrollScope(const ScrollScope&) = delete;
	ScrollScope& operator=(const ScrollScope&) = delete;
	explicit operator bool() {
		const bool run = once;
		once = false;
		return run;
	}

private:
	bool once = true;
};

#define IMCLAY_SCROLL_JOIN2(a, b) a##b
#define IMCLAY_SCROLL_JOIN(a, b) IMCLAY_SCROLL_JOIN2(a, b)
#define IMCLAY_SCROLL(...) \
	for (ImClay::ScrollScope IMCLAY_SCROLL_JOIN(_imclay_scroll_, __LINE__){__VA_ARGS__}; IMCLAY_SCROLL_JOIN(_imclay_scroll_, __LINE__);)

// During BeginLayout..EndLayout: reserve a flex cell and run `fn` from Render().
// Cursor and item width are already set to the cell. Use host.size to fill it
// (Button, BeginChild, …). Combo / InputText / Slider use the pushed item width.
void* Bind(WidgetFn fn);
void Widget(ImVec2 fixedSize, WidgetFn fn);
void Widget(Clay_Sizing sizing, WidgetFn fn);
void Widget(Clay_ElementId id, Clay_Sizing sizing, WidgetFn fn);
void Widget(Clay_ElementDeclaration decl, WidgetFn fn);

// Size from last frame's ImGui item (first frame uses a frame-height guess).
void WidgetFit(WidgetFn fn);
void WidgetFit(Clay_ElementId id, WidgetFn fn);
// Grow on X; height from last frame's item (combo / input / slider row).
void WidgetRow(WidgetFn fn);
void WidgetRow(Clay_ElementId id, WidgetFn fn);

// Two-phase placement if you look up a box yourself (Clay_GetElementData, …).
Host MakeHost(Clay_BoundingBox box, ImVec2 offset, ImDrawList* drawList = nullptr, uint32_t id = 0);
void BeginItem(const Host& host);
void EndItem();

inline float Dpi() {
	const float d = ImGui::GetStyle().FontScaleDpi;
	return d < 0.5f ? 1.f : d;
}

inline float Px(float design) { return design * Dpi(); }

inline ImVec2 Px(ImVec2 design) { return ImVec2(design.x * Dpi(), design.y * Dpi()); }

inline uint16_t FontPx(float design) {
	const int n = (int)(design * Dpi() + 0.5f);
	return (uint16_t)(n < 1 ? 1 : (n > 255 ? 255 : n));
}

inline float FrameHeight() { return ImGui::GetFrameHeight(); }

inline ImVec2 CalcButtonSize(const char* label) {
	const ImVec2 text = ImGui::CalcTextSize(label);
	const ImGuiStyle& style = ImGui::GetStyle();
	return ImVec2(text.x + style.FramePadding.x * 2.f, text.y + style.FramePadding.y * 2.f);
}

inline Clay_Sizing Fixed(ImVec2 size) {
	return Clay_Sizing{CLAY_SIZING_FIXED(size.x), CLAY_SIZING_FIXED(size.y)};
}

inline Clay_Sizing Frame() {
	return Clay_Sizing{CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(ImGui::GetFrameHeight())};
}

inline Clay_Color Col(ImGuiCol idx, float alphaMul = 1.f) {
	const ImVec4 c = ImGui::GetStyleColorVec4(idx);
	return Clay_Color{c.x * 255.f, c.y * 255.f, c.z * 255.f, c.w * alphaMul * 255.f};
}

inline Clay_CornerRadius Rounding(float scale = 1.f) {
	return CLAY_CORNER_RADIUS(ImGui::GetStyle().FrameRounding * scale);
}

inline Clay_Padding Pad(float scale = 1.f) {
	const ImVec2 p = ImGui::GetStyle().WindowPadding;
	const auto u = [](float v) { return static_cast<uint16_t>(v > 0.f ? v : 0.f); };
	return Clay_Padding{u(p.x * scale), u(p.x * scale), u(p.y * scale), u(p.y * scale)};
}

inline Clay_Padding PadFrame() {
	const ImVec2 p = ImGui::GetStyle().FramePadding;
	const auto u = [](float v) { return static_cast<uint16_t>(v > 0.f ? v : 0.f); };
	return Clay_Padding{u(p.x), u(p.x), u(p.y), u(p.y)};
}

inline uint16_t Gap() {
	const float x = ImGui::GetStyle().ItemSpacing.x;
	return static_cast<uint16_t>(x > 0.f ? x : 0.f);
}

inline uint16_t GapY() {
	const float y = ImGui::GetStyle().ItemSpacing.y;
	return static_cast<uint16_t>(y > 0.f ? y : 0.f);
}

} // namespace ImClay
