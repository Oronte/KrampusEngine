#include "ConsoleInternal.h"
#include "EditorWidgets.h"
#include "EditorBuild.h"
#include "EditorIcons.h"

using namespace Krampus;
using namespace Krampus::Console;

namespace
{
	void Field(const char* _name, const std::string& _value, const char* _tooltip = nullptr)
	{
		ImGui::TableNextRow();
		ImGui::TableSetColumnIndex(0);
		ImGui::TextDisabled("%s", _name);
		ImGui::TableSetColumnIndex(1);
		if (_value.empty()) ImGui::TextDisabled("not captured");
		else ImGui::TextUnformatted(_value.c_str());
		if (_tooltip) EditorUI::Tooltip(_tooltip);
	}
}

void Console::DrawDetails(EditorContext&)
{
	if (!panel.hasFocus || !panel.store.Contains(panel.focus))
	{
		ImGui::TextDisabled("Select a line to see all it says: full message, level, category, time, frame, thread and source.");
		return;
	}
	// Collapsed: the group's row is focused, the details show one of its occurrences (the latest at first).
	const Group* _group = GroupOf(panel.focus);
	if (panel.occurrenceOf != panel.focus)
	{
		panel.occurrenceOf = panel.focus;
		panel.occurrence = _group ? _group->positions.size() - 1 : 0;
	}
	if (_group) panel.occurrence = std::min(panel.occurrence, _group->positions.size() - 1);
	const uint64_t _position = _group ? _group->positions[panel.occurrence] : panel.focus;
	const LogEntry& _entry = panel.store.At(_position);
	const std::string& _category = CategoryName(_entry.category);

	// Header: the level (icon, name, color), then the actions.
	ImGui::PushStyleColor(ImGuiCol_Text, LevelColor(_entry.type));
	if (const char* _icon = LevelIcon(_entry.type); *_icon) { ImGui::TextUnformatted(_icon); ImGui::SameLine(); }
	ImGui::TextUnformatted(VerbosityName(_entry.type));
	ImGui::PopStyleColor();
	if (!_category.empty()) { ImGui::SameLine(); ImGui::TextDisabled("%s", _category.c_str()); }
	ImGui::SameLine();
	ImGui::TextDisabled("%s", ClockText(_entry, true).c_str());
	if (_group && _group->positions.size() > 1)
	{
		const size_t _count = _group->positions.size();
		ImGui::SameLine();
		ImGui::BeginDisabled(panel.occurrence == 0);
		if (ImGui::ArrowButton("##previousOccurrence", ImGuiDir_Left)) --panel.occurrence;
		ImGui::EndDisabled();
		EditorUI::Tooltip("The previous occurrence of this line.");
		ImGui::SameLine();
		ImGui::Text("%s / %s", Thousands(panel.occurrence + 1).c_str(), Thousands(_count).c_str());
		EditorUI::Tooltip(std::format("Lines alike (Collapse): {} occurrences, the first at {}, the last at {}.", Thousands(_count),
			ClockText(panel.store.At(_group->positions.front())), ClockText(panel.store.At(_group->positions.back()))).c_str());
		ImGui::SameLine();
		ImGui::BeginDisabled(panel.occurrence + 1 >= _count);
		if (ImGui::ArrowButton("##nextOccurrence", ImGuiDir_Right)) ++panel.occurrence;
		ImGui::EndDisabled();
		EditorUI::Tooltip("The next occurrence of this line.");
	}

	if (FlowButton("Copy Message")) ImGui::SetClipboardText(_entry.message.c_str());
	EditorUI::Tooltip("The whole message, every line, to the clipboard.");
	if (FlowButton("Copy Full Details"))
		ImGui::SetClipboardText((DetailsText(_entry) + (_entry.stack.empty() ? std::string() : "\n\nCall stack:\n" + StackText(_position))).c_str());
	EditorUI::Tooltip("The message, every field below and the call stack, to the clipboard (for a bug report).");
	if (_entry.line > 0)
	{
		std::filesystem::path _source;
		const bool _exists = ResolveSource(_entry.file, _source);
		ImGui::BeginDisabled(!_exists);
		if (FlowButton("Open Source")) OpenSource(_entry.file, _entry.line);
		ImGui::EndDisabled();
		EditorUI::Tooltip(_exists ? "Opens the file that wrote this line in Visual Studio, at that line." : "The file that wrote this line is not on this computer any more.");
	}
	ObjectActions(_entry, false);
	AssetActions(_entry, false);
	const bool _marked = panel.bookmarks.contains(panel.focus);
	if (FlowButton(_marked ? "Remove Bookmark" : "Bookmark")) ToggleBookmark(panel.focus);
	EditorUI::Tooltip("A mark to find this line again (F2 / Shift+F2: next / previous bookmark).");

	// The message (selectable text, every line kept as it is) and the fields beside it.
	if (!ImGui::BeginTable("##details", 2, ImGuiTableFlags_Resizable | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchProp, ImGui::GetContentRegionAvail())) return;
	ImGui::TableSetupColumn("Message", ImGuiTableColumnFlags_WidthStretch, 2.f);
	ImGui::TableSetupColumn("Fields", ImGuiTableColumnFlags_WidthStretch, 1.f);
	ImGui::TableNextRow();
	ImGui::TableSetColumnIndex(0);
	if (ImGui::BeginTabBar("##detailsTabs"))
	{
		if (ImGui::BeginTabItem("Message"))
		{
			// Read only: ImGui never writes in the buffer, the text can be selected and copied with the mouse.
			ImGui::InputTextMultiline("##message", const_cast<char*>(_entry.message.c_str()), _entry.message.size() + 1, ImVec2(-FLT_MIN, -FLT_MIN), ImGuiInputTextFlags_ReadOnly);
			ImGui::EndTabItem();
		}
		if (ImGui::BeginTabItem(std::format("Call Stack ({})###stackTab", _entry.stack.size()).c_str()))
		{
			if (_entry.stack.empty())
				ImGui::TextDisabled("Not captured: only lines from Settings > Console > Capture Stack keep it (errors by default).");
			else if (ImGui::BeginChild("##stackChild")) DrawStack(_position);
			if (!_entry.stack.empty()) ImGui::EndChild();
			ImGui::EndTabItem();
		}
		EditorUI::Tooltip("The functions that led to this line, newest first. Click a source to open it.");
		ImGui::EndTabBar();
	}
	ImGui::TableSetColumnIndex(1);
	if (ImGui::BeginChild("##fields"))
	{
		if (ImGui::BeginTable("##fieldTable", 2, ImGuiTableFlags_SizingFixedFit))
		{
			Field("Category", _category.empty() ? std::string("(none)") : _category, "Declared with KDEFINE_LOG_CATEGORY, or the first word of the message (\"Network: ...\").");
			Field("Elapsed", std::format("{:.3f} s", _entry.elapsed), "Seconds between the start of the Logger and this line.");
			Field("Frame", std::to_string(_entry.frame), "The engine frame this line was written in (Engine::Tick).");
			Field("Thread", _entry.thread == 0 ? std::string("Main") : "#" + std::to_string(_entry.thread), "Main: the thread of the engine. #n: other threads, numbered by their first line.");
			Field("File", _entry.line > 0 ? std::string(FileName(_entry.file)) : std::string(), _entry.line > 0 ? _entry.file : nullptr);
			Field("Line", _entry.line > 0 ? std::to_string(_entry.line) : std::string());
			Field("Function", _entry.line > 0 ? std::string(_entry.function) : std::string());
			if (_entry.objectId != 0)
				Field("Actor", std::format("{} (id {}){}", _entry.objectName, _entry.objectId, ActorOf(_entry) ? "" : ", gone"),
					"The actor this line is about (KLOG_OBJECT). Gone: no longer in the open level; its name and id were kept.");
			if (!_entry.asset.empty())
				Field("Asset", _entry.asset + (AssetFileOf(_entry).empty() ? (_entry.asset.starts_with("_internal/") ? "  (engine)" : "  (missing)") : ""),
					"The asset this line is about (KLOG_ASSET). Missing: no such file in Content.");
			if (_group) Field("Occurrences", Thousands(_group->positions.size()), "Lines alike shown as this one row (Collapse).");
			Field("Id", std::to_string(_entry.id), "The order of this line in the Logger since the editor started or was last hot reloaded.");
			ImGui::EndTable();
		}
	}
	ImGui::EndChild();
	ImGui::EndTable();
}
