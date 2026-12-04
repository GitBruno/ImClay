#include "imgui.h"
#include "imgui_internal.h"
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"
#include "Outline.h"

#define GL_SILENCE_DEPRECATION
#include <GLFW/glfw3.h>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

struct HostState {
	bizzbee::Outline outline{};
	bizzbee::View view = bizzbee::View::Forecast;
	int theme = 0;
	char search[128] = "";
	bool showDone = false;
	bool focusTitle = false;
	int filterTag = 0;
	char newTag[64] = "";
	float dpi = 1.f;
	std::string dbPath;
	std::string iniPath;
	bool showViews = true;
	bool showTasks = true;
	bool showInspector = true;
	bool showAbout = false;
	bool seededDock = false;
	GLFWwindow* window = nullptr;
};

const char* kViews[] = {"Inbox", "Today", "Forecast", "Projects", "Outline", "Done"};
constexpr int kViewCount = 6;

void glfwError(int code, const char* desc) {
	fprintf(stderr, "GLFW %d: %s\n", code, desc);
}

void enableDpiAwareness() {
#if defined(_WIN32)
	HMODULE user32 = GetModuleHandleW(L"user32.dll");
	if (!user32) {
		return;
	}
	using SetDpiCtx = BOOL(WINAPI*)(HANDLE);
	auto setCtx = reinterpret_cast<SetDpiCtx>(GetProcAddress(user32, "SetProcessDpiAwarenessContext"));
	if (setCtx) {
		setCtx((HANDLE)(-4));
	}
#endif
}

float contentScale(GLFWwindow* window) {
	float s = ImGui_ImplGlfw_GetContentScaleForWindow(window);
	return s < 0.5f ? 1.f : s;
}

void applyTheme(int theme, float dpi) {
	ImGuiStyle& st = ImGui::GetStyle();
	if (theme == 0) {
		ImGui::StyleColorsDark();
		st.Colors[ImGuiCol_WindowBg] = ImVec4(0.11f, 0.11f, 0.12f, 1.f);
		st.Colors[ImGuiCol_ChildBg] = ImVec4(0.13f, 0.13f, 0.14f, 1.f);
		st.Colors[ImGuiCol_PopupBg] = ImVec4(0.14f, 0.14f, 0.16f, 0.98f);
		st.Colors[ImGuiCol_MenuBarBg] = ImVec4(0.09f, 0.09f, 0.10f, 1.f);
		st.Colors[ImGuiCol_Border] = ImVec4(0.22f, 0.22f, 0.24f, 1.f);
		st.Colors[ImGuiCol_FrameBg] = ImVec4(0.16f, 0.17f, 0.19f, 1.f);
		st.Colors[ImGuiCol_FrameBgHovered] = ImVec4(0.20f, 0.22f, 0.26f, 1.f);
		st.Colors[ImGuiCol_FrameBgActive] = ImVec4(0.22f, 0.26f, 0.32f, 1.f);
		st.Colors[ImGuiCol_TitleBg] = ImVec4(0.10f, 0.10f, 0.11f, 1.f);
		st.Colors[ImGuiCol_TitleBgActive] = ImVec4(0.12f, 0.14f, 0.17f, 1.f);
		st.Colors[ImGuiCol_Header] = ImVec4(0.22f, 0.34f, 0.46f, 0.72f);
		st.Colors[ImGuiCol_HeaderHovered] = ImVec4(0.26f, 0.40f, 0.54f, 0.86f);
		st.Colors[ImGuiCol_HeaderActive] = ImVec4(0.28f, 0.44f, 0.58f, 1.f);
		st.Colors[ImGuiCol_Button] = ImVec4(0.20f, 0.32f, 0.46f, 0.80f);
		st.Colors[ImGuiCol_ButtonHovered] = ImVec4(0.26f, 0.40f, 0.56f, 1.f);
		st.Colors[ImGuiCol_ButtonActive] = ImVec4(0.18f, 0.28f, 0.40f, 1.f);
		st.Colors[ImGuiCol_CheckMark] = ImVec4(0.50f, 0.78f, 0.58f, 1.f);
		st.Colors[ImGuiCol_SliderGrab] = ImVec4(0.40f, 0.62f, 0.82f, 1.f);
		st.Colors[ImGuiCol_Tab] = ImVec4(0.14f, 0.16f, 0.18f, 1.f);
		st.Colors[ImGuiCol_TabHovered] = ImVec4(0.26f, 0.40f, 0.54f, 0.86f);
		st.Colors[ImGuiCol_TabSelected] = ImVec4(0.20f, 0.30f, 0.40f, 1.f);
		st.Colors[ImGuiCol_Separator] = ImVec4(0.24f, 0.24f, 0.26f, 1.f);
		st.Colors[ImGuiCol_Text] = ImVec4(0.92f, 0.92f, 0.93f, 1.f);
		st.Colors[ImGuiCol_TextDisabled] = ImVec4(0.55f, 0.56f, 0.58f, 1.f);
	} else {
		ImGui::StyleColorsLight();
		st.Colors[ImGuiCol_WindowBg] = ImVec4(0.96f, 0.96f, 0.95f, 1.f);
		st.Colors[ImGuiCol_ChildBg] = ImVec4(1.f, 1.f, 1.f, 1.f);
		st.Colors[ImGuiCol_Header] = ImVec4(0.72f, 0.84f, 0.94f, 0.80f);
		st.Colors[ImGuiCol_Button] = ImVec4(0.78f, 0.86f, 0.94f, 1.f);
		st.Colors[ImGuiCol_CheckMark] = ImVec4(0.18f, 0.48f, 0.32f, 1.f);
	}
	st.WindowRounding = 0.f;
	st.ChildRounding = 5.f;
	st.FrameRounding = 4.f;
	st.GrabRounding = 4.f;
	st.PopupRounding = 5.f;
	st.ScrollbarRounding = 6.f;
	st.TabRounding = 4.f;
	st.ScrollbarSize = 14.f;
	st.WindowPadding = ImVec2(10.f, 8.f);
	st.FramePadding = ImVec2(7.f, 4.f);
	st.ItemSpacing = ImVec2(8.f, 5.f);
	st.ItemInnerSpacing = ImVec2(6.f, 4.f);
	st.IndentSpacing = 16.f;
	st.WindowBorderSize = 1.f;
	st.ChildBorderSize = 0.f;
	// Fonts: io.ConfigDpiScaleFonts writes FontScaleDpi. Padding: ScaleAllSizes once.
	if (dpi > 1.01f) {
		st.ScaleAllSizes(dpi);
	}
}

void loadUiFont() {
	ImGuiIO& io = ImGui::GetIO();
	const char* candidates[] = {
#if defined(_WIN32)
		"C:\\Windows\\Fonts\\segoeui.ttf",
		"C:\\Windows\\Fonts\\calibri.ttf",
#else
		"/System/Library/Fonts/SFNS.ttf",
		"/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
#endif
	};
	ImFont* font = nullptr;
	for (const char* path : candidates) {
		if (fs::exists(path)) {
			font = io.Fonts->AddFontFromFileTTF(path, 16.f);
			if (font) {
				break;
			}
		}
	}
	if (!font) {
		io.Fonts->AddFontDefault();
	}
}

void sectionLabel(const char* label) {
	ImGui::Spacing();
	ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
	ImGui::TextUnformatted(label);
	ImGui::PopStyleColor();
}

ImU32 metaColor(const bizzbee::Task& t) {
	if (bizzbee::isOverdue(t.due)) {
		return IM_COL32(232, 112, 96, 255);
	}
	if (t.flagged) {
		return IM_COL32(232, 176, 72, 255);
	}
	if (bizzbee::onOrBefore(t.due, bizzbee::endOfToday()) || bizzbee::onOrBefore(t.defer, bizzbee::endOfToday())) {
		return IM_COL32(120, 186, 140, 255);
	}
	return ImGui::GetColorU32(ImGuiCol_TextDisabled);
}

fs::path exeDir() {
#if defined(_WIN32)
	char buf[MAX_PATH]{};
	GetModuleFileNameA(nullptr, buf, MAX_PATH);
	return fs::path(buf).parent_path();
#else
	return fs::current_path();
#endif
}

int inputTextResize(ImGuiInputTextCallbackData* data) {
	if (data->EventFlag == ImGuiInputTextFlags_CallbackResize) {
		auto* str = static_cast<std::string*>(data->UserData);
		str->resize((size_t)data->BufTextLen);
		data->Buf = str->data();
	}
	return 0;
}

bool inputTextString(const char* label, std::string& str, ImGuiInputTextFlags flags = 0) {
	if (str.capacity() <= str.size()) {
		str.reserve(str.size() + 64);
	}
	return ImGui::InputText(label, str.data(), str.capacity() + 1,
							flags | ImGuiInputTextFlags_CallbackResize, inputTextResize, &str);
}

bool inputTextMultilineString(const char* label, std::string& str, ImVec2 size) {
	if (str.capacity() <= str.size()) {
		str.reserve(str.size() + 256);
	}
	return ImGui::InputTextMultiline(label, str.data(), str.capacity() + 1, size,
									 ImGuiInputTextFlags_CallbackResize, inputTextResize, &str);
}

void dateCombo(const char* id, std::int64_t value, const char* noneLabel,
			   const std::function<void(std::int64_t)>& set) {
	ImGui::SetNextItemWidth(-FLT_MIN);
	if (ImGui::BeginCombo(id, bizzbee::dateLabel(value, noneLabel))) {
		char noneId[64];
		std::snprintf(noneId, sizeof noneId, "%s###none", noneLabel);
		if (ImGui::Selectable(noneId, value == 0)) {
			set(0);
		}
		if (ImGui::Selectable("Today###d0", false)) {
			set(bizzbee::dueToday());
		}
		if (ImGui::Selectable("Tomorrow###d1", false)) {
			set(bizzbee::dueTomorrow());
		}
		if (ImGui::Selectable("This weekend###d2", false)) {
			set(bizzbee::dueWeekend());
		}
		if (ImGui::Selectable("Next week###d3", false)) {
			set(bizzbee::dueNextWeek());
		}
		ImGui::EndCombo();
	}
}

const char* emptyHint(bizzbee::View view) {
	switch (view) {
	case bizzbee::View::Inbox:
		return "Inbox is empty. File → New Task captures one.";
	case bizzbee::View::Today:
		return "Nothing for today. Flag a task or set When.";
	case bizzbee::View::Forecast:
		return "Clear week. Flag something or set a date.";
	case bizzbee::View::Projects:
		return "No projects yet. New Task, then Child to nest work under it.";
	case bizzbee::View::Done:
		return "Nothing completed yet.";
	case bizzbee::View::Outline:
		return "Nothing here. File → New Task.";
	}
	return "Nothing here.";
}

void addNewTag(HostState& state) {
	if (!state.newTag[0]) {
		return;
	}
	const int id = state.outline.ensureTag(state.newTag);
	if (id != 0 && !state.outline.selectedHasTag(id)) {
		state.outline.toggleTaskTag(id);
	}
	state.newTag[0] = 0;
}

void handleKeys(HostState& state) {
	const ImGuiIO& io = ImGui::GetIO();
	if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_S, false)) {
		state.outline.save();
	}
	if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_L, false)) {
		state.outline.toggleFlag();
	}
	if (io.KeyCtrl && !io.WantTextInput) {
		const bizzbee::View views[] = {bizzbee::View::Inbox,	   bizzbee::View::Today,	  bizzbee::View::Forecast,
									  bizzbee::View::Projects, bizzbee::View::Outline, bizzbee::View::Done};
		const ImGuiKey keys[] = {ImGuiKey_1, ImGuiKey_2, ImGuiKey_3, ImGuiKey_4, ImGuiKey_5, ImGuiKey_6};
		for (int i = 0; i < 6; ++i) {
			if (ImGui::IsKeyPressed(keys[i], false)) {
				state.view = views[i];
			}
		}
		if (ImGui::IsKeyPressed(ImGuiKey_N, false)) {
			state.outline.addSibling();
			state.focusTitle = true;
		}
		if (ImGui::IsKeyPressed(ImGuiKey_Enter, false)) {
			state.outline.addChild();
			state.focusTitle = true;
		}
	}
	if (io.WantTextInput) {
		return;
	}
	if (io.KeyAlt && ImGui::IsKeyPressed(ImGuiKey_RightArrow, false)) {
		state.outline.indent();
	}
	if (io.KeyAlt && ImGui::IsKeyPressed(ImGuiKey_LeftArrow, false)) {
		state.outline.outdent();
	}
}

void seedDockLayout(ImGuiID dockspaceId) {
	ImGuiDockNode* node = ImGui::DockBuilderGetNode(dockspaceId);
	if (!node || node->IsSplitNode()) {
		return;
	}
	const ImGuiViewport* vp = ImGui::GetMainViewport();
	ImGui::DockBuilderRemoveNode(dockspaceId);
	ImGui::DockBuilderAddNode(dockspaceId, ImGuiDockNodeFlags_DockSpace);
	ImGui::DockBuilderSetNodeSize(dockspaceId, vp->WorkSize);

	ImGuiID left = 0, center = 0, right = 0;
	ImGui::DockBuilderSplitNode(dockspaceId, ImGuiDir_Left, 0.20f, &left, &center);
	ImGui::DockBuilderSplitNode(center, ImGuiDir_Right, 0.34f, &right, &center);
	ImGui::DockBuilderDockWindow("Views", left);
	ImGui::DockBuilderDockWindow("Tasks", center);
	ImGui::DockBuilderDockWindow("Inspector", right);
	ImGui::DockBuilderFinish(dockspaceId);
}

void drawMenuBar(HostState& state) {
	if (!ImGui::BeginMainMenuBar()) {
		return;
	}
	if (ImGui::BeginMenu("File")) {
		if (ImGui::MenuItem("New Task", "Ctrl+N")) {
			state.outline.addSibling();
			state.focusTitle = true;
		}
		if (ImGui::MenuItem("New Child", "Ctrl+Enter")) {
			state.outline.addChild();
			state.focusTitle = true;
		}
		ImGui::Separator();
		if (ImGui::MenuItem("Save", "Ctrl+S", false, state.outline.dirty())) {
			state.outline.save();
		}
		ImGui::Separator();
		if (ImGui::MenuItem("Quit", "Alt+F4")) {
			if (state.window) {
				glfwSetWindowShouldClose(state.window, GLFW_TRUE);
			}
		}
		ImGui::EndMenu();
	}
	if (ImGui::BeginMenu("Edit")) {
		if (ImGui::MenuItem("Flag", "Ctrl+L")) {
			state.outline.toggleFlag();
		}
		if (ImGui::MenuItem("Indent", "Alt+Right")) {
			state.outline.indent();
		}
		if (ImGui::MenuItem("Outdent", "Alt+Left")) {
			state.outline.outdent();
		}
		ImGui::Separator();
		if (ImGui::MenuItem("Delete")) {
			state.outline.remove();
		}
		ImGui::EndMenu();
	}
	if (ImGui::BeginMenu("View")) {
		for (int i = 0; i < kViewCount; ++i) {
			char shortcut[8];
			std::snprintf(shortcut, sizeof shortcut, "Ctrl+%d", i + 1);
			if (ImGui::MenuItem(kViews[i], shortcut, state.view == (bizzbee::View)i)) {
				state.view = (bizzbee::View)i;
			}
		}
		ImGui::Separator();
		ImGui::MenuItem("Views window", nullptr, &state.showViews);
		ImGui::MenuItem("Tasks window", nullptr, &state.showTasks);
		ImGui::MenuItem("Inspector window", nullptr, &state.showInspector);
		ImGui::Separator();
		if (ImGui::BeginMenu("Theme")) {
			if (ImGui::MenuItem("Dark", nullptr, state.theme == 0)) {
				state.theme = 0;
				applyTheme(0, state.dpi);
			}
			if (ImGui::MenuItem("Light", nullptr, state.theme == 1)) {
				state.theme = 1;
				applyTheme(1, state.dpi);
			}
			ImGui::EndMenu();
		}
		ImGui::EndMenu();
	}
	if (ImGui::BeginMenu("Help")) {
		if (ImGui::MenuItem("About Bizzbee")) {
			state.showAbout = true;
		}
		ImGui::EndMenu();
	}
	if (state.outline.dirty()) {
		ImGui::SameLine(ImGui::GetWindowWidth() - ImGui::CalcTextSize("unsaved").x - 16.f);
		ImGui::TextDisabled("unsaved");
	}
	ImGui::EndMainMenuBar();
}

void drawViewsWindow(HostState& state) {
	if (!state.showViews) {
		return;
	}
	if (!ImGui::Begin("Views", &state.showViews)) {
		ImGui::End();
		return;
	}
	sectionLabel("PERSPECTIVES");
	for (int i = 0; i < kViewCount; ++i) {
		const int n = state.outline.countVisible((bizzbee::View)i, state.search, state.showDone, state.filterTag);
		ImGui::PushID(i);
		const float countW = ImGui::CalcTextSize("88").x;
		const float gap = ImGui::GetStyle().ItemSpacing.x;
		if (ImGui::Selectable(kViews[i], state.view == (bizzbee::View)i, 0,
							  ImVec2(ImMax(0.f, ImGui::GetContentRegionAvail().x - countW - gap),
									 ImGui::GetFrameHeight()))) {
			state.view = (bizzbee::View)i;
		}
		ImGui::SameLine(0.f, gap);
		ImGui::TextDisabled("%d", n);
		ImGui::PopID();
	}
	if (state.view == bizzbee::View::Outline || state.view == bizzbee::View::Projects) {
		ImGui::Spacing();
		ImGui::Checkbox("Show done", &state.showDone);
	}
	ImGui::Spacing();
	ImGui::Separator();
	sectionLabel("TAGS");
	if (ImGui::Selectable("All tags###tagall", state.filterTag == 0, 0, ImVec2(0, ImGui::GetFrameHeight()))) {
		state.filterTag = 0;
	}
	for (const auto& tag : state.outline.tags()) {
		const int n = state.outline.tagUseCount(tag.id);
		ImGui::PushID(tag.id);
		const float countW = ImGui::CalcTextSize("88").x;
		const float gap = ImGui::GetStyle().ItemSpacing.x;
		if (ImGui::Selectable(tag.name.c_str(), state.filterTag == tag.id, 0,
							  ImVec2(ImMax(0.f, ImGui::GetContentRegionAvail().x - countW - gap),
									 ImGui::GetFrameHeight()))) {
			state.filterTag = state.filterTag == tag.id ? 0 : tag.id;
		}
		ImGui::SameLine(0.f, gap);
		ImGui::TextDisabled("%d", n);
		ImGui::PopID();
	}
	ImGui::End();
}

void drawTasksWindow(HostState& state, const std::vector<bizzbee::OutlineRow>& rows) {
	if (!state.showTasks) {
		return;
	}
	if (!ImGui::Begin("Tasks", &state.showTasks)) {
		ImGui::End();
		return;
	}
	ImGui::TextUnformatted(kViews[(int)state.view]);
	ImGui::SameLine();
	ImGui::TextDisabled("%d", (int)rows.size());
	ImGui::SetNextItemWidth(-FLT_MIN);
	ImGui::InputTextWithHint("##search", "Search titles, notes, tags…", state.search, sizeof state.search);
	ImGui::Spacing();

	if (rows.empty()) {
		ImGui::Dummy(ImVec2(0, ImGui::GetFrameHeight() * 2.f));
		ImGui::TextDisabled("%s", emptyHint(state.view));
		ImGui::End();
		return;
	}

	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.f, 0.f));
	const bool listOpen = ImGui::BeginChild("tasklist", ImVec2(0, 0), ImGuiChildFlags_None);
	ImGui::PopStyleVar();
	if (listOpen) {
		for (const auto& row : rows) {
			bizzbee::Task shown = row.task;
			if (shown.id == state.outline.selectedId()) {
				shown.title = state.outline.draftTitle();
				shown.flagged = state.outline.draftFlagged();
				shown.due = state.outline.draftDue();
				shown.defer = state.outline.draftDefer();
			}

			char meta[160] = "";
			if (shown.flagged) {
				std::strncat(meta, "Flag  ", sizeof meta - 1);
			}
			if (shown.defer > 0) {
				char bit[48];
				std::snprintf(bit, sizeof bit, "When %s  ", bizzbee::dateLabel(shown.defer, ""));
				std::strncat(meta, bit, sizeof meta - std::strlen(meta) - 1);
			}
			if (shown.due > 0) {
				char bit[48];
				std::snprintf(bit, sizeof bit, "Due %s  ", bizzbee::dateLabel(shown.due, ""));
				std::strncat(meta, bit, sizeof meta - std::strlen(meta) - 1);
			}
			const std::string tags = state.outline.tagSummary(shown);
			if (!tags.empty()) {
				std::strncat(meta, tags.c_str(), sizeof meta - std::strlen(meta) - 1);
			}
			const float gap = ImGui::GetStyle().ItemSpacing.x;
			const float metaW = meta[0] ? ImGui::CalcTextSize(meta).x + gap : 0.f;

			ImGui::PushID(shown.id);
			bool done = shown.done;
			if (ImGui::Checkbox("##done", &done)) {
				state.outline.toggleDone(shown.id);
			}
			ImGui::SameLine(0.f, gap);
			if (row.depth > 0) {
				ImGui::Dummy(ImVec2((float)row.depth * 18.f, 0.f));
				ImGui::SameLine(0.f, 0.f);
			}
			const char* title = shown.title.empty() ? "Untitled" : shown.title.c_str();
			const float pickW = ImMax(40.f, ImGui::GetContentRegionAvail().x - metaW);
			if (shown.done) {
				ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
			}
			ImGui::PushID("pick");
			if (ImGui::Selectable(title, state.outline.selectedId() == shown.id, 0, ImVec2(pickW, 0.f))) {
				state.outline.select(shown.id);
			}
			ImGui::PopID();
			if (shown.done) {
				ImGui::PopStyleColor();
			}
			if (meta[0]) {
				ImGui::SameLine(0.f, gap);
				ImGui::PushStyleColor(ImGuiCol_Text, metaColor(shown));
				ImGui::TextUnformatted(meta);
				ImGui::PopStyleColor();
			}
			ImGui::PopID();
		}
	}
	ImGui::EndChild();
	ImGui::End();
}

void drawInspectorWindow(HostState& state) {
	if (!state.showInspector) {
		return;
	}
	if (!ImGui::Begin("Inspector", &state.showInspector)) {
		ImGui::End();
		return;
	}
	if (state.outline.selectedId() == 0) {
		ImGui::Dummy(ImVec2(0, ImGui::GetFrameHeight()));
		ImGui::TextDisabled("Select a task, or File → New Task.");
		ImGui::End();
		return;
	}
	sectionLabel("TASK");
	if (state.focusTitle) {
		ImGui::SetKeyboardFocusHere();
		state.focusTitle = false;
	}
	ImGui::SetNextItemWidth(-FLT_MIN);
	if (inputTextString("##title", state.outline.draftTitle())) {
		state.outline.markDirty();
	}
	if (ImGui::Checkbox("Done", &state.outline.draftDone())) {
		state.outline.markDirty();
		state.outline.save();
	}
	ImGui::SameLine();
	if (ImGui::Checkbox("Flagged", &state.outline.draftFlagged())) {
		state.outline.markDirty();
		state.outline.save();
	}
	sectionLabel("WHEN");
	dateCombo("##when", state.outline.draftDefer(), "Anytime", [&](std::int64_t v) { state.outline.setDefer(v); });
	sectionLabel("DEADLINE");
	dateCombo("##deadline", state.outline.draftDue(), "None", [&](std::int64_t v) { state.outline.setDue(v); });
	sectionLabel("TAGS");
	float wrap = ImGui::GetContentRegionAvail().x;
	float used = 0.f;
	for (const auto& tag : state.outline.tags()) {
		const bool on = state.outline.selectedHasTag(tag.id);
		const ImVec2 sz = ImGui::CalcTextSize(tag.name.c_str());
		const float chipW = sz.x + ImGui::GetStyle().FramePadding.x * 2.f + 4.f;
		if (used > 0.f && used + chipW > wrap) {
			used = 0.f;
		} else if (used > 0.f) {
			ImGui::SameLine();
		}
		char chipId[96];
		std::snprintf(chipId, sizeof chipId, "%s###chip%d", tag.name.c_str(), tag.id);
		if (on) {
			ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_Header));
		}
		if (ImGui::SmallButton(chipId)) {
			state.outline.toggleTaskTag(tag.id);
		}
		if (on) {
			ImGui::PopStyleColor();
		}
		used += chipW + ImGui::GetStyle().ItemSpacing.x;
	}
	ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - 56.f);
	if (ImGui::InputTextWithHint("##newtag", "New tag…", state.newTag, sizeof state.newTag,
								 ImGuiInputTextFlags_EnterReturnsTrue)) {
		addNewTag(state);
	}
	ImGui::SameLine();
	if (ImGui::Button("Add")) {
		addNewTag(state);
	}
	sectionLabel("NOTES");
	if (inputTextMultilineString("##notes", state.outline.draftNotes(),
								 ImVec2(-FLT_MIN, ImGui::GetTextLineHeight() * 10.f))) {
		state.outline.markDirty();
	}
	ImGui::Spacing();
	if (ImGui::Button("Save")) {
		state.outline.save();
	}
	ImGui::SameLine();
	if (ImGui::Button("Indent")) {
		state.outline.indent();
	}
	ImGui::SameLine();
	if (ImGui::Button("Outdent")) {
		state.outline.outdent();
	}
	ImGui::SameLine();
	ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.45f, 0.22f, 0.20f, 0.85f));
	if (ImGui::Button("Delete")) {
		state.outline.remove();
	}
	ImGui::PopStyleColor();
	ImGui::End();
}

void drawAboutModal(HostState& state) {
	static bool openOnce = false;
	if (state.showAbout) {
		ImGui::OpenPopup("About Bizzbee");
		openOnce = true;
		state.showAbout = false;
	}
	if (ImGui::BeginPopupModal("About Bizzbee", &openOnce, ImGuiWindowFlags_AlwaysAutoResize)) {
		ImGui::TextUnformatted("Bizzbee");
		ImGui::TextDisabled("A Windows project manager on ImClay + SQLite.");
		ImGui::Separator();
		ImGui::TextUnformatted("When = start (Things). Deadline = must-by (OmniFocus).");
		ImGui::TextUnformatted("Flag pulls work into Today and Forecast.");
		ImGui::TextUnformatted("Projects are root tasks that have children.");
		ImGui::Separator();
		ImGui::TextUnformatted("Ctrl+1–6 views   Ctrl+N new   Ctrl+Enter child");
		ImGui::TextUnformatted("Ctrl+L flag   Alt+arrows nest   Ctrl+S save");
		if (ImGui::Button("Close")) {
			ImGui::CloseCurrentPopup();
			openOnce = false;
		}
		ImGui::EndPopup();
	}
}

void drawStatusBar(const HostState& state, int shown) {
	const float h = ImGui::GetFrameHeight();
	const ImGuiViewport* vp = ImGui::GetMainViewport();
	ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x, vp->WorkPos.y + vp->WorkSize.y - h));
	ImGui::SetNextWindowSize(ImVec2(vp->WorkSize.x, h));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.f);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.f, 0.f));
	ImGui::Begin("##status", nullptr,
				 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoNav |
					 ImGuiWindowFlags_NoSavedSettings);
	ImGui::AlignTextToFramePadding();
	ImGui::Text("%s  ·  %d shown", kViews[(int)state.view], shown);
	if (state.filterTag != 0) {
		if (const bizzbee::Tag* tag = state.outline.findTag(state.filterTag)) {
			ImGui::SameLine();
			ImGui::TextDisabled("@%s", tag->name.c_str());
		}
	}
	if (!state.outline.lastError().empty()) {
		ImGui::SameLine();
		ImGui::TextColored(ImGui::GetStyleColorVec4(ImGuiCol_PlotLinesHovered), "%s",
						   state.outline.lastError().c_str());
	}
	ImGui::End();
	ImGui::PopStyleVar(3);
}

void drawApp(HostState& state) {
	handleKeys(state);
	drawMenuBar(state);

	const ImGuiViewport* vp = ImGui::GetMainViewport();
	const float statusH = ImGui::GetFrameHeight();
	ImGui::SetNextWindowPos(vp->WorkPos);
	ImGui::SetNextWindowSize(ImVec2(vp->WorkSize.x, vp->WorkSize.y - statusH));
	ImGui::SetNextWindowViewport(vp->ID);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.f);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.f, 0.f));
	ImGui::Begin("DockSpace", nullptr,
				 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize |
					 ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBringToFrontOnFocus |
					 ImGuiWindowFlags_NoNavFocus | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoSavedSettings);
	ImGui::PopStyleVar(3);

	const ImGuiID dockId = ImGui::GetID("BizzbeeDock");
	if (!state.seededDock) {
		seedDockLayout(dockId);
		state.seededDock = true;
	} else {
		ImGuiDockNode* node = ImGui::DockBuilderGetNode(dockId);
		if (node && !node->IsSplitNode()) {
			seedDockLayout(dockId);
		}
	}
	ImGui::DockSpace(dockId, ImVec2(0.f, 0.f), ImGuiDockNodeFlags_None);
	ImGui::End();

	const auto rows = state.outline.visible(state.view, state.search, state.showDone, state.filterTag);
	drawViewsWindow(state);
	drawTasksWindow(state, rows);
	drawInspectorWindow(state);
	drawAboutModal(state);
	drawStatusBar(state, (int)rows.size());
}

void update(GLFWwindow* window, HostState& state) {
	glfwPollEvents();
	const float dpi = contentScale(window);
	if (fabsf(dpi - state.dpi) > 0.02f) {
		state.dpi = dpi;
		applyTheme(state.theme, state.dpi);
	}
}

void draw(GLFWwindow* window, HostState& state) {
	ImGui_ImplOpenGL3_NewFrame();
	ImGui_ImplGlfw_NewFrame();
	ImGui::NewFrame();
	drawApp(state);
	ImGui::Render();
	int w = 0, h = 0;
	glfwGetFramebufferSize(window, &w, &h);
	glViewport(0, 0, w, h);
	const ImVec4 clear = ImGui::GetStyleColorVec4(ImGuiCol_WindowBg);
	glClearColor(clear.x, clear.y, clear.z, 1.f);
	glClear(GL_COLOR_BUFFER_BIT);
	ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
	glfwSwapBuffers(window);
}

void exitHost(GLFWwindow* window, HostState& state) {
	state.outline.close();
	ImGui_ImplOpenGL3_Shutdown();
	ImGui_ImplGlfw_Shutdown();
	ImGui::DestroyContext();
	if (window) {
		glfwDestroyWindow(window);
	}
	glfwTerminate();
}

} // namespace

int main(int argc, char** argv) {
	bool smoke = false;
	for (int i = 1; i < argc; ++i) {
		if (std::strcmp(argv[i], "--smoke-sqlite") == 0) {
			smoke = true;
		}
		if (std::strcmp(argv[i], "--help") == 0 || std::strcmp(argv[i], "-h") == 0) {
			fprintf(stdout,
					"Bizzbee — SQLite project manager\n\n"
					"  --smoke-sqlite    insert, update, delete, exit\n"
					"  --help\n");
			return 0;
		}
	}

	HostState state{};
	if (smoke) {
		state.dbPath = (exeDir() / "data" / "bizzbee-smoke.sqlite").string();
		std::error_code ec;
		fs::remove(state.dbPath, ec);
		if (!state.outline.open(state.dbPath) || !state.outline.runSmoke()) {
			fprintf(stderr, "Bizzbee --smoke-sqlite failed: %s\n", state.outline.lastError().c_str());
			state.outline.close();
			return 1;
		}
		fprintf(stdout, "Bizzbee --smoke-sqlite OK\n");
		state.outline.close();
		return 0;
	}

	enableDpiAwareness();
	glfwSetErrorCallback(glfwError);
	if (!glfwInit()) {
		return 1;
	}

	const char* glsl = nullptr;
#if defined(__APPLE__)
	glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
	glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 2);
	glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
	glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);
#else
	glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
	glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 0);
#endif
#if defined(GLFW_SCALE_TO_MONITOR)
	glfwWindowHint(GLFW_SCALE_TO_MONITOR, GLFW_TRUE);
#endif
#if defined(GLFW_SCALE_FRAMEBUFFER)
	glfwWindowHint(GLFW_SCALE_FRAMEBUFFER, GLFW_TRUE);
#endif

	state.window = glfwCreateWindow(1440, 900, "Bizzbee", nullptr, nullptr);
	if (!state.window) {
		glfwTerminate();
		return 1;
	}
	glfwMakeContextCurrent(state.window);
	glfwSwapInterval(1);
	IMGUI_CHECKVERSION();
	ImGui::CreateContext();
	ImGuiIO& io = ImGui::GetIO();
	io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
	io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
	io.ConfigDpiScaleFonts = true;
	io.ConfigDpiScaleViewports = true;
	loadUiFont();
	state.iniPath = (exeDir() / "bizzbee.ini").string();
	io.IniFilename = state.iniPath.c_str();
	ImGui_ImplGlfw_InitForOpenGL(state.window, true);
	ImGui_ImplOpenGL3_Init(glsl);
	state.dpi = contentScale(state.window);
	applyTheme(state.theme, state.dpi);

	state.dbPath = (exeDir() / "data" / "bizzbee.sqlite").string();
	if (!state.outline.open(state.dbPath)) {
		fprintf(stderr, "Bizzbee: open db failed: %s\n", state.outline.lastError().c_str());
	} else if (!state.outline.seedIfEmpty()) {
		fprintf(stderr, "Bizzbee: seed failed: %s\n", state.outline.lastError().c_str());
	} else if (!state.outline.tasks().empty()) {
		state.outline.select(state.outline.tasks().front().id);
	}

	while (!glfwWindowShouldClose(state.window)) {
		update(state.window, state);
		draw(state.window, state);
	}
	exitHost(state.window, state);
	return 0;
}
