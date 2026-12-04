#include "Panels.hpp"
#include "StudioApp.hpp"

#include "px/editor/LuauSyntax.hpp"

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <format>

// The script editor's windows (docs/studio.md#the-script-editor): one per open
// script, docked by the Scene view. The code is CodeEditorView's; this keeps it
// in step with the project's script buffer (which Play uses right away), the
// file on disk, and the errors found when compiling and playing.
namespace px::studio {

namespace {

std::string windowId(const assets::AssetId& script) { return "###script-" + script.toString(); }

} // namespace

std::vector<std::string> ScriptEditorPanel::windowIds() const {
    std::vector<std::string> ids;
    for (const OpenScript& script : m_open) ids.push_back(windowId(script.id));
    return ids;
}

CodeEditorView* ScriptEditorPanel::editor(assets::AssetId script) {
    const auto it = std::find_if(m_open.begin(), m_open.end(), [&](const OpenScript& s) { return s.id == script; });
    return it == m_open.end() ? nullptr : it->view.get();
}

void ScriptEditorPanel::open(StudioApp& app, assets::AssetId script, int line) {
    auto* project = app.project();
    if (project == nullptr || project->asset(script) == nullptr) return;
    auto it = std::find_if(m_open.begin(), m_open.end(), [&](const OpenScript& s) { return s.id == script; });
    if (it == m_open.end()) {
        auto text = project->scriptText(script);
        if (!text) {
            app.notify(text.error().message, true);
            return;
        }
        OpenScript opened;
        opened.id = script;
        opened.text = std::move(text.value());
        opened.view = std::make_unique<CodeEditorView>();
        opened.view->setText(opened.text);
        m_open.push_back(std::move(opened));
        it = std::prev(m_open.end());
    }
    it->focus = true;
    it->view->focus();
    if (line > 0) it->view->gotoLine(line);
}

void ScriptEditorPanel::draw(StudioApp& app) {
    auto* project = app.project();
    if (project == nullptr) {
        m_open.clear();
        return;
    }
    static int frame = 0;
    ++frame;
    std::optional<std::size_t> closeIndex;
    for (std::size_t i = 0; i < m_open.size(); ++i) {
        OpenScript& script = m_open[i];
        CodeEditorView& view = *script.view;
        const auto* entry = project->asset(script.id);
        if (entry == nullptr) {
            closeIndex = i;
            continue;
        }
        const bool dirty = project->scriptBufferDirty(script.id);
        // Pick up edits made by other programs while there are no unsaved changes here.
        if (!dirty && frame % 60 == 0) {
            if (auto disk = project->scriptText(script.id); disk && disk.value() != script.text) {
                script.text = disk.value();
                view.reload(script.text);
            }
        }
        // Errors while playing that name a line of this script.
        if (frame % 15 == 0 && app.log().revision() != script.seenLog) {
            script.seenLog = app.log().revision();
            const auto entries = app.log().entries();
            for (auto e = entries.rbegin(); e != entries.rend(); ++e) {
                if (e->level == log::Level::Error && editor::code::errorLineFor(e->text, entry->path) > 0) {
                    if (e->text != script.dismissedError) script.runtimeError = e->text;
                    break;
                }
            }
        }
        const std::string title = std::format("{}{}{}", entry->name, dirty ? " *" : "", windowId(script.id));
        if (script.focus) {
            ImGui::SetNextWindowFocus();
            script.focus = false;
        }
        if (ImGuiWindow* scene = ImGui::FindWindowByName(kSceneWindow); scene != nullptr && scene->DockId != 0) {
            ImGui::SetNextWindowDockID(scene->DockId, ImGuiCond_FirstUseEver);
        }
        bool open = true;
        if (ImGui::Begin(title.c_str(), &open)) {
            const editor::ScriptInfo* info = project->scriptInfo(script.id);
            const bool compileError = info != nullptr && !info->error.empty();
            int compileLine = 0;
            if (compileError) {
                compileLine = editor::code::errorLineFor(info->error, entry->path);
                if (compileLine == 0) compileLine = editor::code::errorLineFor(info->error, ".luau");
            }
            std::vector<CodeEditorView::Marker> markers;
            if (compileLine > 0) markers.push_back({compileLine, info->error, false});
            if (!script.runtimeError.empty()) {
                const int line = editor::code::errorLineFor(script.runtimeError, entry->path);
                if (line > 0 && line != compileLine) markers.push_back({line, script.runtimeError, true});
            }
            view.setMarkers(std::move(markers));
            std::vector<std::string> moduleNames;
            for (const auto& [name, id] : project->modules()) moduleNames.push_back(name);
            view.setModules(std::move(moduleNames));

            if (ImGui::Button("Save")) {
                if (auto ok = project->saveScript(script.id); !ok) app.notify(ok.error().message, true);
            }
            ui::explain("Save", "Writes this script to disk. Play uses unsaved changes too.", "Ctrl+S saves everything");
            ImGui::SameLine();
            ImGui::BeginDisabled(!dirty);
            if (ImGui::Button("Revert")) {
                project->discardScriptBuffer(script.id);
                if (auto disk = project->scriptText(script.id)) {
                    script.text = disk.value();
                    view.reload(script.text);
                }
            }
            ImGui::EndDisabled();
            ui::explain("Revert", "Puts the script back as it is on disk (Ctrl+Z undoes this too).");
            ImGui::SameLine();
            if (ImGui::Button("Find")) view.openFind(false);
            ui::explain("Find and Replace", "Finds (and replaces) text in this script.", "Ctrl+F, Ctrl+H");
            ImGui::SameLine();
            if (ImGui::Button(m_showApi ? "Hide API" : "API")) m_showApi = !m_showApi;
            ui::explain("API", "The list of everything a script can use, beside the code: double-click one to put it in.");
            ImGui::SameLine();
            if (ImGui::Button("Open In System Editor")) app.openPath(project->absolutePath(script.id));
            ui::explain("Open In System Editor", "Opens the file in the program your computer uses for .luau files.");
            ImGui::SameLine();
            ImGui::TextDisabled("%s   Ln %d, Col %d", entry->path.c_str(), view.cursorLine(), view.cursorColumn());

            const float statusHeight = ImGui::GetFrameHeightWithSpacing() * 2.0f;
            const ImVec2 avail = ImGui::GetContentRegionAvail();
            const float height = std::max(avail.y - statusHeight, ImGui::GetFrameHeight() * 4.0f);
            const bool api = m_showApi && avail.x > 560.0f;
            const float apiWidth = api ? std::clamp(avail.x * 0.3f, 220.0f, 380.0f) : 0.0f;
            view.draw(app.monoFont(), {api ? avail.x - apiWidth - ImGui::GetStyle().ItemSpacing.x : avail.x, height});
            if (api) {
                ImGui::SameLine();
                view.drawApiPanel(app.monoFont(), {apiWidth, height});
            }
            if (view.takeChanged()) {
                script.text = view.text().text();
                project->setScriptBuffer(script.id, script.text);
                // An error from playing is about the old text.
                if (!script.runtimeError.empty()) {
                    script.dismissedError = script.runtimeError;
                    script.runtimeError.clear();
                }
            }

            if (compileError) {
                ImGui::PushTextWrapPos(0.0f);
                ImGui::TextColored(ui::kErrorColor, "%s", info->error.c_str());
                ImGui::PopTextWrapPos();
                if (compileLine > 0) {
                    ImGui::SameLine();
                    if (ImGui::SmallButton("Go to line")) view.gotoLine(compileLine);
                }
            } else if (!script.runtimeError.empty()) {
                ImGui::PushTextWrapPos(0.0f);
                ImGui::TextColored(ui::kPlayColor, "While playing: %s", script.runtimeError.c_str());
                ImGui::PopTextWrapPos();
                if (const int line = editor::code::errorLineFor(script.runtimeError, entry->path); line > 0) {
                    ImGui::SameLine();
                    if (ImGui::SmallButton("Go to line")) view.gotoLine(line);
                }
            } else if (info != nullptr && info->module) {
                ImGui::TextColored(ui::kDimColor, "A module script: compiles and returns a value. Scripts get it with "
                                                  "require(\"name in the Explorer\").");
            } else if (info != nullptr) {
                std::string summary = "Compiles. ";
                if (!info->behaviour.properties.empty()) {
                    summary += "Properties:";
                    for (const auto& [name, value] : info->behaviour.properties) summary += " " + name;
                    summary += ". ";
                }
                if (!info->behaviour.events.empty()) {
                    summary += "Handles:";
                    for (const auto& e : info->behaviour.events) summary += " " + e;
                }
                ImGui::TextColored(ui::kDimColor, "%s", summary.c_str());
            }
        }
        ImGui::End();
        if (!open) closeIndex = i;
    }
    if (closeIndex) {
        // Unsaved text stays in the project (marked unsaved) and is saved by Save All.
        if (project->scriptBufferDirty(m_open[*closeIndex].id)) {
            app.notify("The script has unsaved changes; File > Save All saves them");
        }
        m_open.erase(m_open.begin() + static_cast<std::ptrdiff_t>(*closeIndex));
    }
}

} // namespace px::studio
