#include "imgui_ui.h"

#include <algorithm>
#include <cstdio>
#include <sstream>
#include <string>
#include <vector>

#include "file_browser.h"
#include "functions_view.h"
#include "imgui.h"
#include "names_view.h"
#include "strings_view.h"
#include "view_window.h"

namespace client {

namespace {

bool parse_u64_text(const char* text, std::uint64_t& value) {
    value = 0;
    if (!text || text[0] == '\0') {
        return false;
    }
    std::string s = text;
    if (s.size() > 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        s = s.substr(2);
        if (s.empty()) {
            return false;
        }
        std::istringstream iss(s);
        iss >> std::hex >> value;
        return !iss.fail();
    }
    std::istringstream iss(s);
    iss >> value;
    return !iss.fail();
}

const char* xref_kind_label(engine::xrefs::XrefKind kind) {
    switch (kind) {
        case engine::xrefs::XrefKind::kDataPointer:
            return "data";
        case engine::xrefs::XrefKind::kCodeCall:
            return "call";
        case engine::xrefs::XrefKind::kCodeJump:
            return "jump";
        case engine::xrefs::XrefKind::kCodeCallIndirect:
            return "call*";
        case engine::xrefs::XrefKind::kCodeJumpIndirect:
            return "jump*";
    }
    return "unknown";
}

std::string format_hex(std::uint64_t value) {
    std::ostringstream oss;
    oss << "0x" << std::hex << value;
    return oss.str();
}

std::string build_summary_clipboard(const UiState& state) {
    std::ostringstream oss;
    oss << "Path:\t" << state.session.path() << "\n";
    oss << "Entry:\t" << format_hex(state.session.binary_info().entry) << "\n";
    oss << "Program headers:\t" << state.session.binary_info().ph_num << "\n";
    oss << "Section headers:\t" << state.session.binary_info().sh_num << "\n";
    return oss.str();
}

std::string build_segments_clipboard(const Session& session) {
    std::ostringstream oss;
    oss << "type\tflags\tvaddr\toffset\tfilesz\tmemsz\n";
    for (const auto& seg : session.segments()) {
        oss << seg.type << "\t";
        oss << format_hex(seg.flags) << "\t";
        oss << format_hex(seg.vaddr) << "\t";
        oss << format_hex(seg.offset) << "\t";
        oss << format_hex(seg.filesz) << "\t";
        oss << format_hex(seg.memsz) << "\n";
    }
    return oss.str();
}

std::string build_sections_clipboard(const Session& session) {
    std::ostringstream oss;
    oss << "name\ttype\taddr\toffset\tsize\n";
    for (const auto& sec : session.sections()) {
        oss << (sec.name.empty() ? "<noname>" : sec.name) << "\t";
        oss << sec.type << "\t";
        oss << format_hex(sec.addr) << "\t";
        oss << format_hex(sec.offset) << "\t";
        oss << format_hex(sec.size) << "\n";
    }
    return oss.str();
}

std::string build_xrefs_clipboard(const std::vector<engine::xrefs::XrefEntry>& entries) {
    std::ostringstream oss;
    oss << "source\tkind\ttarget\n";
    for (const auto& entry : entries) {
        oss << format_hex(entry.source) << "\t";
        oss << xref_kind_label(entry.kind) << "\t";
        oss << format_hex(entry.target) << "\n";
    }
    return oss.str();
}

std::string build_output_clipboard(const UiState& state) {
    std::ostringstream oss;
    if (state.session.loaded()) {
        oss << "Loaded:\t" << state.session.path() << "\n";
    } else {
        oss << "Loaded:\t<none>\n";
    }
    if (!state.status.empty()) {
        oss << "Status:\t" << state.status << "\n";
    }
    return oss.str();
}

void render_readonly_text(const char* label, const std::string& text, const ImVec2& size) {
    std::vector<char> buffer(text.begin(), text.end());
    buffer.push_back('\0');
    ImGui::InputTextMultiline(label, buffer.data(), buffer.size(), size, ImGuiInputTextFlags_ReadOnly);
}

void refresh_xrefs(UiState& state, std::uint64_t target) {
    auto& xr = state.xrefs;
    xr.entries.clear();
    xr.error.clear();
    if (xr.max_results < 1) {
        xr.max_results = 1;
    }
    if (!state.session.find_xrefs_to_address(target,
                                             static_cast<std::size_t>(xr.max_results),
                                             xr.entries)) {
        xr.error = "xrefs search failed";
    }
    xr.last_target = target;
    xr.needs_refresh = false;
}

void apply_loaded_state(UiState& state) {
    state.view.go_to(state.session.cursor());
    state.view.last_error.clear();
    state.view.disasm.clear();
    state.view.bytes.clear();
    state.view.llir_lines.clear();
    state.view.mlil_lines.clear();
    state.view.ir_error.clear();
    state.view.mlil_error.clear();
    state.functions.selected_entry = static_cast<std::size_t>(-1);
    state.functions.discovered.clear();
    state.functions.discovery_error.clear();
    state.functions.discovery_dirty = true;
    state.names.selected_entry = static_cast<std::size_t>(-1);
    state.strings.selected_entry = static_cast<std::size_t>(-1);
    state.xrefs.entries.clear();
    state.xrefs.error.clear();
    state.xrefs.last_target = 0;
    state.xrefs.needs_refresh = true;
    std::snprintf(state.xrefs.target,
                  sizeof(state.xrefs.target),
                  "0x%llx",
                  static_cast<unsigned long long>(state.session.cursor()));
}

bool open_session(UiState& state, const char* path) {
    if (!path || path[0] == '\0') {
        state.status = "path is empty";
        return false;
    }
    std::string error;
    if (!state.session.open(path, error)) {
        state.status = "load error: " + error;
        return false;
    }
    std::snprintf(state.path, sizeof(state.path), "%s", state.session.path().c_str());
    state.status = "loaded: " + state.session.path();
    apply_loaded_state(state);
    return true;
}

void close_session(UiState& state) {
    state.session.close();
    state.status = "session closed";
    state.view = ViewState{};
    state.functions = FunctionsViewState{};
    state.names = NamesViewState{};
    state.strings = StringsViewState{};
    state.xrefs = UiState::XrefsState{};
}

void render_about_popup(const engine::EngineInfo& info, bool& open_flag) {
    if (open_flag) {
        ImGui::OpenPopup("About");
        open_flag = false;
    }
    if (ImGui::BeginPopupModal("About", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("%s %s", info.name.c_str(), info.version.c_str());
        ImGui::Separator();
        ImGui::TextUnformatted("ImGui client");
        ImGui::Spacing();
        if (ImGui::Button("Close")) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

void render_toolbar_contents(UiState& state, const engine::EngineInfo& info) {
    if (ImGui::Button("Open...")) {
        state.request_open = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("Reload") && state.session.loaded()) {
        open_session(state, state.session.path().c_str());
    }
    ImGui::SameLine();
    if (ImGui::Button("Entry") && state.session.loaded()) {
        state.view.go_to(state.session.binary_info().entry);
    }

    ImGui::SameLine();
    ImGui::TextDisabled("|");
    ImGui::SameLine();
    ImGui::TextDisabled("%s %s", info.name.c_str(), info.version.c_str());
}

void render_inspector(UiState& state) {
    ImGui::Begin("Binary Info");

    ImGui::TextUnformatted("File");
    ImGui::PushItemWidth(-1.0f);
    ImGui::InputText("##BinaryPath", state.path, sizeof(state.path));
    ImGui::PopItemWidth();

    if (ImGui::Button("Open...")) {
        state.request_open = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("Load")) {
        open_session(state, state.path);
    }
    ImGui::SameLine();
    if (ImGui::Button("Entry") && state.session.loaded()) {
        state.view.go_to(state.session.binary_info().entry);
    }

    if (!state.status.empty()) {
        ImGui::TextColored(ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled), "%s", state.status.c_str());
    }

    ImGui::Separator();

    if (!state.session.loaded()) {
        ImGui::TextDisabled("No binary loaded.");
        ImGui::End();
        return;
    }

    if (ImGui::BeginTabBar("BinaryTabs")) {
        if (ImGui::BeginTabItem("Summary")) {
            if (ImGui::Button("Copy")) {
                const std::string text = build_summary_clipboard(state);
                ImGui::SetClipboardText(text.c_str());
            }
            ImGui::Text("Path: %s", state.session.path().c_str());
            ImGui::Text("Entry: 0x%llx", static_cast<unsigned long long>(state.session.binary_info().entry));
            ImGui::Text("Program headers: %u", state.session.binary_info().ph_num);
            ImGui::Text("Section headers: %u", state.session.binary_info().sh_num);
            if (ImGui::CollapsingHeader("Text View")) {
                const std::string text = build_summary_clipboard(state);
                render_readonly_text("##SummaryText", text, ImVec2(0, 120.0f));
            }
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Xrefs")) {
            auto& xr = state.xrefs;
            bool refresh_requested = false;

            ImGui::Checkbox("Auto follow view", &xr.auto_follow);
            ImGui::SameLine();
            if (ImGui::Button("Use View")) {
                std::uint64_t addr = state.view.last_address != 0 ? state.view.last_address : state.session.cursor();
                std::snprintf(xr.target, sizeof(xr.target), "0x%llx", static_cast<unsigned long long>(addr));
                refresh_requested = true;
            }
            ImGui::SameLine();
            if (ImGui::Button("Refresh")) {
                refresh_requested = true;
            }
            ImGui::SameLine();
            if (ImGui::Button("Copy")) {
                const std::string text = build_xrefs_clipboard(xr.entries);
                ImGui::SetClipboardText(text.c_str());
            }

            ImGui::SetNextItemWidth(150.0f);
            ImGui::InputText("Target", xr.target, sizeof(xr.target));
            ImGui::SameLine();
            ImGui::SetNextItemWidth(90.0f);
            ImGui::InputInt("Max", &xr.max_results);
            if (xr.max_results < 1) {
                xr.max_results = 1;
            }

            if (xr.auto_follow) {
                std::uint64_t view_addr = 0;
                if (parse_u64_text(state.view.address, view_addr)) {
                    if (view_addr != xr.last_target) {
                        std::snprintf(xr.target,
                                      sizeof(xr.target),
                                      "0x%llx",
                                      static_cast<unsigned long long>(view_addr));
                        xr.needs_refresh = true;
                    }
                }
            }

            if (refresh_requested || xr.needs_refresh) {
                std::uint64_t target = 0;
                if (parse_u64_text(xr.target, target)) {
                    refresh_xrefs(state, target);
                } else {
                    xr.error = "invalid target";
                    xr.entries.clear();
                    xr.needs_refresh = false;
                }
            }

            if (!xr.error.empty()) {
                ImGui::TextColored(ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled), "%s", xr.error.c_str());
            }

            ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV |
                                    ImGuiTableFlags_BordersOuter | ImGuiTableFlags_ScrollY |
                                    ImGuiTableFlags_Resizable;
            if (ImGui::BeginTable("XrefsTable", 3, flags)) {
                ImGui::TableSetupColumn("Source", ImGuiTableColumnFlags_WidthFixed, 120.0f);
                ImGui::TableSetupColumn("Kind", ImGuiTableColumnFlags_WidthFixed, 70.0f);
                ImGui::TableSetupColumn("Target", ImGuiTableColumnFlags_WidthFixed, 120.0f);
                ImGui::TableHeadersRow();
                for (std::size_t i = 0; i < xr.entries.size(); ++i) {
                    const auto& entry = xr.entries[i];
                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    ImGui::PushID(static_cast<int>(i));
                    ImGuiSelectableFlags select_flags =
                        ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowDoubleClick;
                    std::ostringstream oss;
                    oss << "0x" << std::hex << entry.source;
                    std::string label = oss.str();
                    if (ImGui::Selectable(label.c_str(), false, select_flags)) {
                        state.view.go_to(entry.source);
                    }
                    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) {
                        state.view.go_to(entry.source);
                    }
                    ImGui::PopID();
                    ImGui::TableSetColumnIndex(1);
                    ImGui::TextUnformatted(xref_kind_label(entry.kind));
                    ImGui::TableSetColumnIndex(2);
                    ImGui::Text("0x%llx", static_cast<unsigned long long>(entry.target));
                }
                ImGui::EndTable();
            }
            if (xr.entries.empty()) {
                ImGui::TextDisabled("No xrefs found for this target.");
            }
            if (ImGui::CollapsingHeader("Text View")) {
                const std::string text = build_xrefs_clipboard(xr.entries);
                render_readonly_text("##XrefsText", text, ImVec2(0, 140.0f));
            }
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Segments")) {
            if (ImGui::Button("Copy")) {
                const std::string text = build_segments_clipboard(state.session);
                ImGui::SetClipboardText(text.c_str());
            }
            ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV |
                                    ImGuiTableFlags_BordersOuter | ImGuiTableFlags_ScrollY |
                                    ImGuiTableFlags_Resizable;
            if (ImGui::BeginTable("SegmentsTable", 6, flags)) {
                ImGui::TableSetupColumn("Type");
                ImGui::TableSetupColumn("Flags");
                ImGui::TableSetupColumn("Vaddr");
                ImGui::TableSetupColumn("Offset");
                ImGui::TableSetupColumn("FileSz");
                ImGui::TableSetupColumn("MemSz");
                ImGui::TableHeadersRow();
                for (const auto& seg : state.session.segments()) {
                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    ImGui::Text("%u", seg.type);
                    ImGui::TableSetColumnIndex(1);
                    ImGui::Text("0x%x", seg.flags);
                    ImGui::TableSetColumnIndex(2);
                    ImGui::Text("0x%llx", static_cast<unsigned long long>(seg.vaddr));
                    ImGui::TableSetColumnIndex(3);
                    ImGui::Text("0x%llx", static_cast<unsigned long long>(seg.offset));
                    ImGui::TableSetColumnIndex(4);
                    ImGui::Text("0x%llx", static_cast<unsigned long long>(seg.filesz));
                    ImGui::TableSetColumnIndex(5);
                    ImGui::Text("0x%llx", static_cast<unsigned long long>(seg.memsz));
                }
                ImGui::EndTable();
            }
            if (ImGui::CollapsingHeader("Text View")) {
                const std::string text = build_segments_clipboard(state.session);
                render_readonly_text("##SegmentsText", text, ImVec2(0, 160.0f));
            }
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Sections")) {
            if (ImGui::Button("Copy")) {
                const std::string text = build_sections_clipboard(state.session);
                ImGui::SetClipboardText(text.c_str());
            }
            ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV |
                                    ImGuiTableFlags_BordersOuter | ImGuiTableFlags_ScrollY |
                                    ImGuiTableFlags_Resizable;
            if (ImGui::BeginTable("SectionsTable", 5, flags)) {
                ImGui::TableSetupColumn("Name");
                ImGui::TableSetupColumn("Type");
                ImGui::TableSetupColumn("Addr");
                ImGui::TableSetupColumn("Offset");
                ImGui::TableSetupColumn("Size");
                ImGui::TableHeadersRow();
                for (const auto& sec : state.session.sections()) {
                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    ImGui::Text("%s", sec.name.empty() ? "<noname>" : sec.name.c_str());
                    ImGui::TableSetColumnIndex(1);
                    ImGui::Text("%u", sec.type);
                    ImGui::TableSetColumnIndex(2);
                    ImGui::Text("0x%llx", static_cast<unsigned long long>(sec.addr));
                    ImGui::TableSetColumnIndex(3);
                    ImGui::Text("0x%llx", static_cast<unsigned long long>(sec.offset));
                    ImGui::TableSetColumnIndex(4);
                    ImGui::Text("0x%llx", static_cast<unsigned long long>(sec.size));
                }
                ImGui::EndTable();
            }
            if (ImGui::CollapsingHeader("Text View")) {
                const std::string text = build_sections_clipboard(state.session);
                render_readonly_text("##SectionsText", text, ImVec2(0, 160.0f));
            }
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }

    ImGui::End();
}

void render_output(UiState& state) {
    ImGui::Begin("Output");
    if (ImGui::Button("Copy")) {
        const std::string text = build_output_clipboard(state);
        ImGui::SetClipboardText(text.c_str());
    }
    const std::string output_text = build_output_clipboard(state);
    render_readonly_text("##OutputText", output_text, ImVec2(0, ImGui::GetContentRegionAvail().y));
    ImGui::End();
}

}  // namespace

void render_ui(UiState& state, const engine::EngineInfo& info) {
    ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImVec2 host_pos = viewport ? viewport->Pos : ImVec2(0.0f, 0.0f);
    ImVec2 host_size = viewport ? viewport->Size : ImGui::GetIO().DisplaySize;

    ImGui::SetNextWindowPos(host_pos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(host_size, ImGuiCond_Always);
    ImGuiWindowFlags host_flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse |
                                  ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                                  ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNavFocus |
                                  ImGuiWindowFlags_MenuBar;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::Begin("MainHost", nullptr, host_flags);
    ImGui::PopStyleVar(2);

    if (ImGui::BeginMenuBar()) {
        if (ImGui::BeginMenu("File")) {
            if (ImGui::MenuItem("Open...", "Ctrl+O")) {
                state.request_open = true;
            }
            if (ImGui::MenuItem("Reload", "F5", false, state.session.loaded())) {
                open_session(state, state.session.path().c_str());
            }
            if (ImGui::MenuItem("Close", nullptr, false, state.session.loaded())) {
                close_session(state);
            }
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("View")) {
            ImGui::MenuItem("Reset layout", nullptr, false, false);
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Help")) {
            if (ImGui::MenuItem("About")) {
                state.show_about = true;
            }
            ImGui::EndMenu();
        }
        ImGui::EndMenuBar();
    }

    float toolbar_height = ImGui::GetFrameHeight() + ImGui::GetStyle().FramePadding.y * 2.0f + 2.0f;
    ImGui::BeginChild("Toolbar", ImVec2(0.0f, toolbar_height), false,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    render_toolbar_contents(state, info);
    ImGui::EndChild();

    ImVec2 workspace_pos = ImGui::GetCursorScreenPos();
    ImVec2 workspace_size = ImGui::GetContentRegionAvail();
    ImGui::End();

    const ImGuiStyle& style = ImGui::GetStyle();
    const float spacing = style.ItemSpacing.x;
    float left_width = std::min(260.0f, workspace_size.x * 0.26f);
    float right_width = std::min(340.0f, workspace_size.x * 0.30f);
    float bottom_height = std::min(180.0f, workspace_size.y * 0.25f);
    float top_height = workspace_size.y - bottom_height - spacing;
    if (top_height < 120.0f) {
        top_height = workspace_size.y;
        bottom_height = 0.0f;
    }
    float center_width = workspace_size.x - left_width - right_width - spacing * 2.0f;
    if (center_width < 200.0f) {
        float deficit = 200.0f - center_width;
        right_width = std::max(200.0f, right_width - deficit * 0.6f);
        left_width = std::max(180.0f, left_width - deficit * 0.4f);
        center_width = workspace_size.x - left_width - right_width - spacing * 2.0f;
    }
    if (center_width < 120.0f) {
        center_width = std::max(120.0f, center_width);
    }

    ImVec2 left_pos = workspace_pos;
    ImVec2 right_pos = ImVec2(workspace_pos.x + left_width + center_width + spacing * 2.0f, workspace_pos.y);
    ImVec2 center_pos = ImVec2(workspace_pos.x + left_width + spacing, workspace_pos.y);

    const float min_panel = 110.0f;
    float names_height = std::max(min_panel, top_height * 0.38f);
    float functions_height = std::max(min_panel, top_height * 0.32f);
    float strings_height = top_height - names_height - functions_height - spacing * 2.0f;
    if (strings_height < min_panel) {
        strings_height = min_panel;
        float remaining = top_height - strings_height - spacing * 2.0f;
        if (remaining < min_panel * 2.0f) {
            names_height = std::max(min_panel, remaining * 0.5f);
            functions_height = std::max(min_panel, remaining - names_height);
        } else {
            names_height = remaining * 0.55f;
            functions_height = remaining - names_height;
        }
    }
    float total_left = names_height + functions_height + strings_height;
    float available_left = top_height - spacing * 2.0f;
    if (total_left > 0.0f && available_left > 0.0f && total_left > available_left) {
        float scale = available_left / total_left;
        names_height *= scale;
        functions_height *= scale;
        strings_height *= scale;
    }

    ImGui::SetNextWindowPos(left_pos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(left_width, names_height), ImGuiCond_Always);
    render_names_view(state.names, state.session, state.view);

    ImGui::SetNextWindowPos(ImVec2(left_pos.x, left_pos.y + names_height + spacing), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(left_width, functions_height), ImGuiCond_Always);
    render_functions_view(state.functions, state.session, state.view);

    ImGui::SetNextWindowPos(ImVec2(left_pos.x, left_pos.y + names_height + functions_height + spacing * 2.0f),
                            ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(left_width, strings_height), ImGuiCond_Always);
    render_strings_view(state.strings, state.session, state.view);

    ImGui::SetNextWindowPos(center_pos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(center_width, top_height), ImGuiCond_Always);
    render_view_window(state.view, state.session);

    ImGui::SetNextWindowPos(right_pos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(right_width, top_height), ImGuiCond_Always);
    render_inspector(state);

    if (bottom_height > 0.0f) {
        ImGui::SetNextWindowPos(ImVec2(workspace_pos.x, workspace_pos.y + top_height + spacing),
                                ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(workspace_size.x, bottom_height), ImGuiCond_Always);
        render_output(state);
    }

    render_about_popup(info, state.show_about);

    if (state.request_open) {
        ImGui::OpenPopup("Open Binary");
        state.file_browser_open = true;
        state.request_open = false;
    }

    std::string selected_path;
    if (render_file_browser(state.browser, selected_path, &state.file_browser_open)) {
        open_session(state, selected_path.c_str());
    }
}

}  // namespace client
