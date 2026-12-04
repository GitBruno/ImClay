#include "../include/ImClay/ImClay.h"
#define CLAY_IMPLEMENTATION
#include "../libs/clay/clay.h"
#include "imgui.h"
#include "imgui_internal.h"

#include <algorithm>
#include <cfloat>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <memory>
#include <vector>

namespace {

constexpr uint32_t kWidgetMagic = 0x49434C59; // 'ICLY'

struct WidgetSlot {
	uint32_t magic = kWidgetMagic;
	ImClay::WidgetFn fn;
	int fitIndex = -1;
};

struct Store {
	std::vector<std::unique_ptr<WidgetSlot>> slots;
	std::vector<ImVec2> fitPrev;
	std::vector<ImVec2> fitNext;
	int fitIndex = 0;

	bool inFrame = false;
	ImVec2 origin{};
	ImVec2 avail{};
};

thread_local ImClay::Context* gLayout = nullptr;
thread_local ImClay::Context* gActive = nullptr;
thread_local int gItemDepth = 0;

ImU32 toImColor(Clay_Color c) {
	return IM_COL32((int)c.r, (int)c.g, (int)c.b, (int)c.a);
}

ImU32 mixOverlay(ImU32 src, Clay_Color overlay) {
	if (overlay.a <= 0.f) {
		return src;
	}
	const float t = overlay.a / 255.f;
	const int sr = (src >> IM_COL32_R_SHIFT) & 0xFF;
	const int sg = (src >> IM_COL32_G_SHIFT) & 0xFF;
	const int sb = (src >> IM_COL32_B_SHIFT) & 0xFF;
	const int sa = (src >> IM_COL32_A_SHIFT) & 0xFF;
	const int r = (int)(sr + (overlay.r - sr) * t);
	const int g = (int)(sg + (overlay.g - sg) * t);
	const int b = (int)(sb + (overlay.b - sb) * t);
	return IM_COL32(r, g, b, sa);
}

const ImClay::FontSlot* fontAt(const ImClay::Context::MeasureFonts& measure, int fontId) {
	if (measure.count <= 0) {
		return nullptr;
	}
	const int id = fontId >= 0 && fontId < measure.count ? fontId : 0;
	const ImClay::FontSlot* slot = &measure.slots[id];
	return slot->font ? slot : (measure.slots[0].font ? &measure.slots[0] : nullptr);
}

Clay_Dimensions measureText(Clay_StringSlice text, Clay_TextElementConfig* config, void* userData) {
	Clay_Dimensions size = {0, 0};
	auto* ctx = static_cast<ImClay::Context*>(userData);
	if (!config || !ctx) {
		return size;
	}
	const ImClay::FontSlot* slot = fontAt(ctx->measure, config->fontId);
	if (!slot || !slot->font) {
		return size;
	}
	const float fontSize = config->fontSize > 0 ? (float)config->fontSize : slot->size;
	ImVec2 sz(0.f, fontSize);
	if (text.length > 0 && text.chars) {
		sz = slot->font->CalcTextSizeA(fontSize, FLT_MAX, 0.f, text.chars, text.chars + text.length);
	}
	if (config->letterSpacing > 0 && text.length > 1) {
		sz.x += (float)config->letterSpacing * (float)(text.length - 1);
	}
	size.width = sz.x;
	size.height = config->lineHeight > 0 ? (float)config->lineHeight : (sz.y > 0.f ? sz.y : fontSize);
	return size;
}

void bindMeasureText(ImClay::Context& ctx) {
	Clay_SetMeasureTextFunction(measureText, &ctx);
}

Store* storeOf(ImClay::Context& ctx) {
	if (!ctx.store) {
		ctx.store = new Store();
	}
	return static_cast<Store*>(ctx.store);
}

void clearLayoutSlots(ImClay::Context& ctx) {
	Store* store = storeOf(ctx);
	store->slots.clear();
	store->fitPrev = std::move(store->fitNext);
	store->fitNext.clear();
	store->fitIndex = 0;
}

void destroyStore(ImClay::Context& ctx) {
	delete static_cast<Store*>(ctx.store);
	ctx.store = nullptr;
}

bool inImGuiWindow() {
	ImGuiContext* g = ImGui::GetCurrentContext();
	if (!g) {
		return false;
	}
	ImGuiWindow* window = ImGui::GetCurrentWindowRead();
	return window && !window->SkipItems;
}

WidgetSlot* asWidgetSlot(void* ptr) {
	if (!ptr) {
		return nullptr;
	}
	auto* slot = static_cast<WidgetSlot*>(ptr);
	return slot->magic == kWidgetMagic ? slot : nullptr;
}

void* bindSlot(ImClay::WidgetFn fn, int fitIndex) {
	if (!gLayout || !fn) {
		return nullptr;
	}
	auto slot = std::make_unique<WidgetSlot>();
	slot->fn = std::move(fn);
	slot->fitIndex = fitIndex;
	void* ptr = slot.get();
	storeOf(*gLayout)->slots.push_back(std::move(slot));
	return ptr;
}

void openWidget(Clay_ElementDeclaration decl, ImClay::WidgetFn fn, int fitIndex = -1) {
	decl.custom.customData = bindSlot(std::move(fn), fitIndex);
	Clay__OpenElement();
	Clay__ConfigureOpenElement(decl);
	Clay__CloseElement();
}

void openWidget(Clay_ElementId id, Clay_ElementDeclaration decl, ImClay::WidgetFn fn, int fitIndex = -1) {
	decl.custom.customData = bindSlot(std::move(fn), fitIndex);
	Clay__OpenElementWithId(id);
	Clay__ConfigureOpenElement(decl);
	Clay__CloseElement();
}

ImVec2 fitGuess() {
	return ImVec2(ImGui::GetFrameHeight() * 5.f, ImGui::GetFrameHeight());
}

ImVec2 lastFitSize(Store& store, int index, ImVec2 fallback) {
	if (index >= 0 && index < (int)store.fitPrev.size() && store.fitPrev[index].x > 0.f && store.fitPrev[index].y > 0.f) {
		return store.fitPrev[index];
	}
	return fallback;
}

int allocFit(Store& store) {
	return store.fitIndex++;
}

void recordFit(Store& store, int index) {
	if (index < 0) {
		return;
	}
	const ImVec2 sz = ImGui::GetItemRectSize();
	if (sz.x <= 0.f || sz.y <= 0.f) {
		return;
	}
	if ((int)store.fitNext.size() <= index) {
		store.fitNext.resize((size_t)index + 1);
	}
	store.fitNext[index] = sz;
}

void refreshDefaultFont(ImClay::Context& ctx) {
	if (ctx.measure.count <= 0) {
		ImClay::FontSlot font{ImGui::GetFont(), ImGui::GetFontSize()};
		ImClay::SetMeasureFonts(ctx, &font, 1);
		return;
	}
	for (int i = 0; i < ctx.measure.count; ++i) {
		if (!ctx.measure.slots[i].font) {
			ctx.measure.slots[i].font = ImGui::GetFont();
		}
	}
	bindMeasureText(ctx);
}

void pathRoundRect(ImDrawList* dl, ImVec2 p0, ImVec2 p1, Clay_CornerRadius r) {
	const float w = p1.x - p0.x;
	const float h = p1.y - p0.y;
	float tl = ImClamp(r.topLeft, 0.f, ImMin(w, h) * 0.5f);
	float tr = ImClamp(r.topRight, 0.f, ImMin(w, h) * 0.5f);
	float br = ImClamp(r.bottomRight, 0.f, ImMin(w, h) * 0.5f);
	float bl = ImClamp(r.bottomLeft, 0.f, ImMin(w, h) * 0.5f);

	auto arc = [&](ImVec2 center, float rad, int a, int b) {
		if (rad < 0.5f) {
			dl->PathLineTo(center);
		} else {
			dl->PathArcToFast(center, rad, a, b);
		}
	};

	dl->PathClear();
	arc(ImVec2(p0.x + tl, p0.y + tl), tl, 6, 9);
	arc(ImVec2(p1.x - tr, p0.y + tr), tr, 9, 12);
	arc(ImVec2(p1.x - br, p1.y - br), br, 0, 3);
	arc(ImVec2(p0.x + bl, p1.y - bl), bl, 3, 6);
}

void addRectFilled(ImDrawList* dl, ImVec2 p0, ImVec2 p1, ImU32 col, Clay_CornerRadius r) {
	if (p1.x <= p0.x || p1.y <= p0.y) {
		return;
	}
	const bool uniform = r.topLeft == r.topRight && r.topRight == r.bottomLeft && r.bottomLeft == r.bottomRight;
	if (uniform) {
		dl->AddRectFilled(p0, p1, col, r.topLeft);
		return;
	}
	pathRoundRect(dl, p0, p1, r);
	dl->PathFillConvex(col);
}

void addBorder(ImDrawList* dl, ImVec2 p0, ImVec2 p1, const Clay_BorderRenderData& border, ImU32 col) {
	const auto& w = border.width;
	const bool uniform = w.left == w.right && w.right == w.top && w.top == w.bottom && w.left > 0;
	const float rad = std::max({border.cornerRadius.topLeft, border.cornerRadius.topRight,
								border.cornerRadius.bottomLeft, border.cornerRadius.bottomRight});
	if (uniform && rad > 0.f) {
		dl->AddRect(p0, p1, col, rad, 0, (float)w.left);
		return;
	}
	if (w.top > 0) {
		dl->AddRectFilled(p0, ImVec2(p1.x, p0.y + w.top), col);
	}
	if (w.bottom > 0) {
		dl->AddRectFilled(ImVec2(p0.x, p1.y - w.bottom), p1, col);
	}
	if (w.left > 0) {
		dl->AddRectFilled(p0, ImVec2(p0.x + w.left, p1.y), col);
	}
	if (w.right > 0) {
		dl->AddRectFilled(ImVec2(p1.x - w.right, p0.y), p1, col);
	}
}

void addText(ImDrawList* dl, ImFont* font, float fontSize, ImVec2 pos, ImU32 col, const char* s, int len, float letterSpacing) {
	if (len <= 0) {
		return;
	}
	if (letterSpacing <= 0.f) {
		dl->AddText(font, fontSize, pos, col, s, s + len);
		return;
	}
	float x = pos.x;
	const char* end = s + len;
	for (const char* p = s; p < end;) {
		unsigned int c = 0;
		int nbytes = ImTextCharFromUtf8(&c, p, end);
		if (nbytes <= 0) {
			break;
		}
		dl->AddText(font, fontSize, ImVec2(x, pos.y), col, p, p + nbytes);
		x += font->CalcTextSizeA(fontSize, FLT_MAX, 0.f, p, p + nbytes).x + letterSpacing;
		p += nbytes;
	}
}

struct ScrollClip {
	uint32_t id = 0;
	ImVec2 p0{};
	ImVec2 p1{};
	bool horizontal = false;
	bool vertical = false;
};

void applyImGuiScrollbars(const std::vector<ScrollClip>& clips) {
	if (clips.empty() || !inImGuiWindow()) {
		return;
	}

	const ImGuiIO& io = ImGui::GetIO();
	const float bar = ImGui::GetStyle().ScrollbarSize;
	const float line = ImGui::GetTextLineHeightWithSpacing();

	int wheelTarget = -1;
	for (int i = (int)clips.size() - 1; i >= 0; --i) {
		if (ImGui::IsMouseHoveringRect(clips[i].p0, clips[i].p1, true)) {
			wheelTarget = i;
			break;
		}
	}

	const ImGuiID hovered = GImGui ? GImGui->HoveredId : 0;

	for (int i = 0; i < (int)clips.size(); ++i) {
		const ScrollClip& clip = clips[i];
		Clay_ElementId eid{};
		eid.id = clip.id;
		Clay_ScrollContainerData data = Clay_GetScrollContainerData(eid);
		if (!data.found || !data.scrollPosition) {
			continue;
		}

		const float viewW = clip.p1.x - clip.p0.x;
		const float viewH = clip.p1.y - clip.p0.y;
		const float contentW = data.contentDimensions.width;
		const float contentH = data.contentDimensions.height;
		const bool showV = clip.vertical && contentH > viewH + 0.5f;
		const bool showH = clip.horizontal && contentW > viewW + 0.5f;
		if (!showV && !showH) {
			continue;
		}

		ImS64 scrollX = (ImS64)(-data.scrollPosition->x);
		ImS64 scrollY = (ImS64)(-data.scrollPosition->y);

		ImGui::PushID((int)clip.id);
		const ImGuiID idV = ImGui::GetID("##vscroll");
		const ImGuiID idH = ImGui::GetID("##hscroll");
		if (showV) {
			const ImRect bb(ImVec2(clip.p1.x - bar, clip.p0.y), ImVec2(clip.p1.x, clip.p1.y - (showH ? bar : 0.f)));
			ImGui::ScrollbarEx(bb, idV, ImGuiAxis_Y, &scrollY, (ImS64)viewH, (ImS64)contentH);
		}
		if (showH) {
			const ImRect bb(ImVec2(clip.p0.x, clip.p1.y - bar), ImVec2(clip.p1.x - (showV ? bar : 0.f), clip.p1.y));
			ImGui::ScrollbarEx(bb, idH, ImGuiAxis_X, &scrollX, (ImS64)viewW, (ImS64)contentW);
		}
		ImGui::PopID();

		const bool widgetBlocksWheel = hovered != 0 && hovered != idV && hovered != idH;
		if (i == wheelTarget && !widgetBlocksWheel) {
			if (showV) {
				scrollY -= (ImS64)(io.MouseWheel * line);
			}
			if (showH) {
				scrollX -= (ImS64)(io.MouseWheelH * line);
			}
		}

		const ImS64 maxX = (ImS64)ImMax(0.f, contentW - viewW);
		const ImS64 maxY = (ImS64)ImMax(0.f, contentH - viewH);
		scrollX = ImClamp(scrollX, (ImS64)0, maxX);
		scrollY = ImClamp(scrollY, (ImS64)0, maxY);
		data.scrollPosition->x = -(float)scrollX;
		data.scrollPosition->y = -(float)scrollY;
	}
}

void beginScrollDecl(Clay_ElementDeclaration decl) {
	if (!decl.clip.horizontal && !decl.clip.vertical) {
		decl.clip.vertical = true;
	}
	// Vertical clip is a stack. Clay defaults to LEFT_TO_RIGHT, which packs
	// every child on one row and is what made Bizzbee's list overlap.
	if (decl.clip.vertical && !decl.clip.horizontal &&
		decl.layout.layoutDirection == CLAY_LEFT_TO_RIGHT) {
		decl.layout.layoutDirection = CLAY_TOP_TO_BOTTOM;
	}
	decl.clip.childOffset = Clay_GetScrollOffset();
	Clay__ConfigureOpenElement(decl);
}

ImVec2 contentExtent(const Clay_RenderCommandArray& cmds) {
	ImVec2 extent(0.f, 0.f);
	for (int32_t i = 0; i < cmds.length; ++i) {
		Clay_RenderCommand* c = Clay_RenderCommandArray_Get((Clay_RenderCommandArray*)&cmds, i);
		if (!c) {
			continue;
		}
		extent.x = ImMax(extent.x, c->boundingBox.x + c->boundingBox.width);
		extent.y = ImMax(extent.y, c->boundingBox.y + c->boundingBox.height);
	}
	return extent;
}

}

namespace ImClay {

void HandleClayError(Clay_ErrorData e) {
	if (e.errorText.chars) {
		fprintf(stderr, "ImClay: %.*s\n", e.errorText.length, e.errorText.chars);
	}
}

void SetDebug(bool enabled) {
	Clay_SetDebugModeEnabled(enabled);
}

void SetMeasureFonts(Context& ctx, const FontSlot* fonts, int n) {
	ctx.measure.count = n > Context::MeasureFonts::kMaxFonts ? Context::MeasureFonts::kMaxFonts : n;
	for (int i = 0; i < ctx.measure.count; ++i) {
		ctx.measure.slots[i] = fonts[i];
	}
	bindMeasureText(ctx);
}

bool Init(Context& ctx, int w, int h, size_t maxEl) {
	if (ctx.initialized) {
		Shutdown(ctx);
	}
	ctx.arenaBytes = Clay_MinMemorySize();
	ctx.arenaMemory = malloc(ctx.arenaBytes);
	if (!ctx.arenaMemory) {
		return false;
	}
	storeOf(ctx);
	Clay_Arena arena = Clay_CreateArenaWithCapacityAndMemory(ctx.arenaBytes, ctx.arenaMemory);
	Clay_Initialize(arena, (Clay_Dimensions){(float)w, (float)h}, (Clay_ErrorHandler){HandleClayError});
	Clay_SetMaxElementCount((int32_t)maxEl);
	ctx.initialized = true;
	bindMeasureText(ctx);
	SetLayoutDimensions(ctx, w, h);
	return true;
}

void Shutdown(Context& ctx) {
	if (gLayout == &ctx) {
		gLayout = nullptr;
	}
	if (gActive == &ctx) {
		gActive = nullptr;
	}
	if (ctx.arenaMemory) {
		free(ctx.arenaMemory);
	}
	ctx.arenaMemory = nullptr;
	ctx.arenaBytes = 0;
	ctx.initialized = false;
	ctx.measure.count = 0;
	destroyStore(ctx);
}

void SetLayoutDimensions(Context&, int w, int h) {
	Clay_SetLayoutDimensions((Clay_Dimensions){(float)w, (float)h});
}

void SetPointerState(Context&, float x, float y, bool down) {
	Clay_SetPointerState((Clay_Vector2){x, y}, down);
}

void UpdateScrollContainers(Context&, bool drag, float wx, float wy, float dt) {
	Clay_UpdateScrollContainers(drag, (Clay_Vector2){wx, wy}, dt);
}

void SyncInput(Context& ctx, ImVec2 origin, ImVec2, bool) {
	const ImGuiIO& io = ImGui::GetIO();
	SetPointerState(ctx, io.MousePos.x - origin.x, io.MousePos.y - origin.y, ImGui::IsMouseDown(ImGuiMouseButton_Left));
	// Wheel and thumb live on ImGui scrollbars (Render). Clay only clamps leftover state.
	UpdateScrollContainers(ctx, false, 0.f, 0.f, io.DeltaTime);
}

void BeginLayout(Context& ctx) {
	gActive = &ctx;
	gLayout = &ctx;
	clearLayoutSlots(ctx);
	Clay_BeginLayout();
}

Clay_RenderCommandArray EndLayout(Context&, float dt) {
	Clay_RenderCommandArray cmds = Clay_EndLayout(dt);
	gLayout = nullptr;
	return cmds;
}

bool BeginFrame(Context& ctx) {
	if (!inImGuiWindow()) {
		return false;
	}
	Store* store = storeOf(ctx);
	if (store->inFrame) {
		EndFrame(ctx);
	}

	store->origin = ImGui::GetCursorScreenPos();
	store->avail = ImGui::GetContentRegionAvail();
	const int w = (int)ImMax(store->avail.x, 1.f);
	const int h = (int)ImMax(store->avail.y, 1.f);

	if (!ctx.initialized && !Init(ctx, w, h)) {
		return false;
	}
	SetLayoutDimensions(ctx, w, h);
	refreshDefaultFont(ctx);
	SyncInput(ctx, store->origin, store->avail, true);
	store->inFrame = true;
	BeginLayout(ctx);
	return true;
}

void EndFrame(Context& ctx) {
	Store* store = storeOf(ctx);
	if (!store->inFrame) {
		return;
	}
	store->inFrame = false;

	const float dt = ImGui::GetIO().DeltaTime;
	Clay_RenderCommandArray cmds = EndLayout(ctx, dt);
	ImDrawList* dl = ImGui::GetWindowDrawList();
	Render(ctx, cmds, dl, store->origin);

	if (inImGuiWindow()) {
		ImVec2 dummy = store->avail;
		const ImVec2 extent = contentExtent(cmds);
		dummy.x = ImMax(dummy.x, extent.x);
		dummy.y = ImMax(dummy.y, extent.y);
		ImGui::Dummy(dummy);
	}
}

void* Bind(WidgetFn fn) {
	return bindSlot(std::move(fn), -1);
}

void Widget(ImVec2 fixedSize, WidgetFn fn) {
	Widget(Fixed(fixedSize), std::move(fn));
}

void Widget(Clay_Sizing sizing, WidgetFn fn) {
	Clay_ElementDeclaration decl{};
	decl.layout.sizing = sizing;
	openWidget(decl, std::move(fn));
}

void Widget(Clay_ElementId id, Clay_Sizing sizing, WidgetFn fn) {
	Clay_ElementDeclaration decl{};
	decl.layout.sizing = sizing;
	openWidget(id, decl, std::move(fn));
}

void Widget(Clay_ElementDeclaration decl, WidgetFn fn) {
	openWidget(decl, std::move(fn));
}

void WidgetFit(WidgetFn fn) {
	if (!gLayout) {
		return;
	}
	Store& store = *storeOf(*gLayout);
	const int index = allocFit(store);
	Clay_ElementDeclaration decl{};
	decl.layout.sizing = Fixed(lastFitSize(store, index, fitGuess()));
	openWidget(decl, std::move(fn), index);
}

void WidgetFit(Clay_ElementId id, WidgetFn fn) {
	if (!gLayout) {
		return;
	}
	Store& store = *storeOf(*gLayout);
	const int index = allocFit(store);
	Clay_ElementDeclaration decl{};
	decl.layout.sizing = Fixed(lastFitSize(store, index, fitGuess()));
	openWidget(id, decl, std::move(fn), index);
}

void WidgetRow(WidgetFn fn) {
	if (!gLayout) {
		return;
	}
	Store& store = *storeOf(*gLayout);
	const int index = allocFit(store);
	const ImVec2 last = lastFitSize(store, index, ImVec2(0.f, FrameHeight()));
	Clay_ElementDeclaration decl{};
	decl.layout.sizing = Clay_Sizing{CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(last.y > 0.f ? last.y : FrameHeight())};
	openWidget(decl, std::move(fn), index);
}

void WidgetRow(Clay_ElementId id, WidgetFn fn) {
	if (!gLayout) {
		return;
	}
	Store& store = *storeOf(*gLayout);
	const int index = allocFit(store);
	const ImVec2 last = lastFitSize(store, index, ImVec2(0.f, FrameHeight()));
	Clay_ElementDeclaration decl{};
	decl.layout.sizing = Clay_Sizing{CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(last.y > 0.f ? last.y : FrameHeight())};
	openWidget(id, decl, std::move(fn), index);
}

Host MakeHost(Clay_BoundingBox box, ImVec2 offset, ImDrawList* drawList, uint32_t id) {
	Host host;
	host.pos = ImVec2(box.x + offset.x, box.y + offset.y);
	host.size = ImVec2(box.width, box.height);
	host.drawList = drawList;
	host.id = id;
	return host;
}

void BeginItem(const Host& host) {
	ImGui::PushID(static_cast<int>(host.id));
	ImGui::SetCursorScreenPos(host.pos);
	ImGui::PushItemWidth(host.size.x);
	++gItemDepth;
}

void EndItem() {
	if (gItemDepth <= 0) {
		return;
	}
	ImGui::PopItemWidth();
	ImGui::PopID();
	--gItemDepth;
}

void BeginScroll(Clay_Sizing sizing, bool vertical, bool horizontal) {
	Clay_ElementDeclaration decl{};
	decl.layout.sizing = sizing;
	decl.clip.vertical = vertical;
	decl.clip.horizontal = horizontal;
	Clay__OpenElement();
	beginScrollDecl(decl);
}

void BeginScroll(Clay_ElementId id, Clay_Sizing sizing, bool vertical, bool horizontal) {
	Clay_ElementDeclaration decl{};
	decl.layout.sizing = sizing;
	decl.clip.vertical = vertical;
	decl.clip.horizontal = horizontal;
	Clay__OpenElementWithId(id);
	beginScrollDecl(decl);
}

void BeginScroll(Clay_ElementDeclaration decl) {
	Clay__OpenElement();
	beginScrollDecl(decl);
}

void EndScroll() {
	Clay__CloseElement();
}

ScrollScope::ScrollScope(Clay_Sizing sizing, bool vertical, bool horizontal) {
	BeginScroll(sizing, vertical, horizontal);
}

ScrollScope::ScrollScope(Clay_ElementId id, Clay_Sizing sizing, bool vertical, bool horizontal) {
	BeginScroll(id, sizing, vertical, horizontal);
}

ScrollScope::~ScrollScope() {
	EndScroll();
}

void Render(Context& ctx, const Clay_RenderCommandArray& commands, ImDrawList* drawList, ImVec2 offset) {
	Render(commands, drawList, ctx.measure.slots, ctx.measure.count, offset);
}

void Render(const Clay_RenderCommandArray& cmds, ImDrawList* dl, const FontSlot* fonts, int n, ImVec2 offset) {
	if (!dl) {
		return;
	}

	Context::MeasureFonts drawFonts;
	if (fonts && n > 0) {
		drawFonts.count = n > Context::MeasureFonts::kMaxFonts ? Context::MeasureFonts::kMaxFonts : n;
		for (int i = 0; i < drawFonts.count; ++i) {
			drawFonts.slots[i] = fonts[i];
		}
	}

	const bool placeItems = inImGuiWindow();
	ImVec2 savedCursor{};
	if (placeItems) {
		savedCursor = ImGui::GetCursorScreenPos();
	}

	Store* store = gActive ? storeOf(*gActive) : nullptr;
	Clay_Color overlay{};
	bool haveOverlay = false;

	static std::vector<char> buf;
	std::vector<ScrollClip> scrollClips;
	int clips = 0;
	int imguiClips = 0;
	for (int32_t i = 0; i < cmds.length; ++i) {
		Clay_RenderCommand* c = Clay_RenderCommandArray_Get((Clay_RenderCommandArray*)&cmds, i);
		if (!c) {
			continue;
		}
		ImVec2 p0(c->boundingBox.x + offset.x, c->boundingBox.y + offset.y);
		ImVec2 p1(p0.x + c->boundingBox.width, p0.y + c->boundingBox.height);

		auto color = [&](Clay_Color src) {
			ImU32 col = toImColor(src);
			return haveOverlay ? mixOverlay(col, overlay) : col;
		};

		switch (c->commandType) {
		case CLAY_RENDER_COMMAND_TYPE_RECTANGLE: {
			const auto& r = c->renderData.rectangle;
			addRectFilled(dl, p0, p1, color(r.backgroundColor), r.cornerRadius);
			break;
		}
		case CLAY_RENDER_COMMAND_TYPE_BORDER: {
			const auto& b = c->renderData.border;
			addBorder(dl, p0, p1, b, color(b.color));
			break;
		}
		case CLAY_RENDER_COMMAND_TYPE_TEXT: {
			const auto& t = c->renderData.text;
			if (t.stringContents.length <= 0) {
				break;
			}
			const FontSlot* slot = fontAt(drawFonts, t.fontId);
			if (!slot || !slot->font) {
				break;
			}
			buf.resize((size_t)t.stringContents.length + 1);
			memcpy(buf.data(), t.stringContents.chars, (size_t)t.stringContents.length);
			buf[(size_t)t.stringContents.length] = 0;
			const float fontSize = t.fontSize > 0 ? (float)t.fontSize : slot->size;
			addText(dl, slot->font, fontSize, p0, color(t.textColor), buf.data(), t.stringContents.length, (float)t.letterSpacing);
			break;
		}
		case CLAY_RENDER_COMMAND_TYPE_IMAGE: {
			const auto& im = c->renderData.image;
			if (!im.imageData) {
				break;
			}
			ImU32 tint = color(im.backgroundColor);
			if (im.backgroundColor.a == 0 && im.backgroundColor.r == 0) {
				tint = haveOverlay ? mixOverlay(IM_COL32_WHITE, overlay) : IM_COL32_WHITE;
			}
			const float rad = std::max({im.cornerRadius.topLeft, im.cornerRadius.topRight,
										im.cornerRadius.bottomLeft, im.cornerRadius.bottomRight});
			dl->AddImageRounded((ImTextureID)im.imageData, p0, p1, ImVec2(0, 0), ImVec2(1, 1), tint, rad);
			break;
		}
		case CLAY_RENDER_COMMAND_TYPE_CUSTOM: {
			const auto& custom = c->renderData.custom;
			if (custom.backgroundColor.a > 0) {
				addRectFilled(dl, p0, p1, color(custom.backgroundColor), custom.cornerRadius);
			}
			WidgetSlot* slot = asWidgetSlot(custom.customData);
			if (placeItems && slot && slot->fn) {
				Host host;
				host.pos = p0;
				host.size = ImVec2(c->boundingBox.width, c->boundingBox.height);
				host.drawList = dl;
				host.id = c->id;
				BeginItem(host);
				slot->fn(host);
				if (store) {
					recordFit(*store, slot->fitIndex);
				}
				EndItem();
			}
			break;
		}
		case CLAY_RENDER_COMMAND_TYPE_SCISSOR_START:
			dl->PushClipRect(p0, p1, true);
			++clips;
			if (placeItems) {
				ImGui::PushClipRect(p0, p1, true);
				++imguiClips;
			}
			scrollClips.push_back(ScrollClip{
				c->id,
				p0,
				p1,
				c->renderData.clip.horizontal,
				c->renderData.clip.vertical,
			});
			break;
		case CLAY_RENDER_COMMAND_TYPE_SCISSOR_END:
			if (clips > 0) {
				dl->PopClipRect();
				--clips;
			}
			if (imguiClips > 0) {
				ImGui::PopClipRect();
				--imguiClips;
			}
			break;
		case CLAY_RENDER_COMMAND_TYPE_OVERLAY_COLOR_START:
			overlay = c->renderData.overlayColor.color;
			haveOverlay = overlay.a > 0.f;
			break;
		case CLAY_RENDER_COMMAND_TYPE_OVERLAY_COLOR_END:
			overlay = {};
			haveOverlay = false;
			break;
		default:
			break;
		}
	}

	while (imguiClips > 0) {
		ImGui::PopClipRect();
		--imguiClips;
	}

	if (placeItems) {
		applyImGuiScrollbars(scrollClips);
		ImGui::SetCursorScreenPos(savedCursor);
	}
}

} // namespace ImClay
