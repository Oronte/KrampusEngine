#include "OutlinerPanel.h"
#include "EditorNotifications.h"
#include "EditorTheme.h"
#include "EditorWidgets.h"
#include "Reflection/Reflection.h"
#include "Actors/Actor.h"

// Batch Rename: the selected actors renamed by find / replace, a pattern ({name}_{index:03}), a prefix, a suffix and a case, shown
// name by name before anything changes, applied as one undo step.

using namespace Krampus;
using namespace Krampus::Outliner;

namespace
{
	struct BatchRenameState
	{
		bool						open			= false;
		bool						opening			= false;	// OpenPopup on the next draw (asked from inside a menu)
		std::vector<std::uint64_t>	ids;						// in the order they are numbered
		BatchRename					options;
		char						find[128]		= "";
		char						replace[128]	= "";
		char						pattern[128]	= "{name}";
		char						prefix[128]		= "";
		char						suffix[128]		= "";
	} state;

	const char* const POPUP = "Batch Rename";

	struct Preview
	{
		Actor*			actor	= nullptr;
		std::string		name;
		std::string		problem;	// empty: fine
		bool			blocking	= false;
	};

	std::vector<Preview> MakePreview(Level& _level)
	{
		std::vector<Preview> _rows;
		std::unordered_map<std::uint64_t, Actor*> _byId;
		for (const std::unique_ptr<Actor>& _actor : _level.GetActorManager().GetActors())
			if (!_actor->IsPendingDestroy()) _byId[_actor->GetId()] = _actor.get();
		int _position = 0;
		for (const std::uint64_t& _id : state.ids)
			if (const auto _found = _byId.find(_id); _found != _byId.end())
			{
				Preview& _row = _rows.emplace_back();
				_row.actor = _found->second;
				_row.name = BatchName(state.options, _row.actor->GetName(), ClassNameOf(*_row.actor), _position++);
			}

		// Names the result would share: with another renamed actor or with one that keeps its name.
		std::unordered_map<std::string, int> _count;
		std::unordered_set<const Actor*> _renamed;
		for (const Preview& _row : _rows) { ++_count[_row.name]; _renamed.insert(_row.actor); }
		for (const auto& [_id, _actor] : _byId)
			if (!_renamed.contains(_actor)) ++_count[_actor->GetName()];
		for (Preview& _row : _rows)
		{
			if (_row.name.empty()) { _row.problem = "Empty name"; _row.blocking = true; }
			else if (_count[_row.name] > 1) _row.problem = "Name used " + std::to_string(_count[_row.name]) + " times";
			else if (_row.name == _row.actor->GetName()) _row.problem = "Unchanged";
		}
		return _rows;
	}

	void Field(const char* _label, char* _buffer, const size_t& _size, std::string& _value, const char* _tip)
	{
		ImGui::SetNextItemWidth(-FLT_MIN);
		if (ImGui::InputTextWithHint(_label, _label + 2, _buffer, _size)) _value = _buffer;
		EditorUI::Tooltip(_tip);
	}
}

void Outliner::SayRenameResult(const RenameResult& _result)
{
	if (_result.retargeted > 0)
		Notify(std::to_string(_result.retargeted) + " event list call(s) now point at the new name", NotifyType::Success);
	if (_result.ambiguous > 0)
		Notify(std::to_string(_result.ambiguous) + " event list call(s) named an old name several objects had: check their target in the Inspector", NotifyType::Warning);
}

void Outliner::OpenBatchRename(EditorContext& _context)
{
	// Numbered in the order the Outliner lists them, then the others in the order of the level.
	state.ids.clear();
	for (const Row& _row : panel.tree.rows)
		if (_row.actor && _context.IsSelected(_row.actor)) state.ids.push_back(_row.actor->GetId());
	for (Actor* _actor : _context.selection)
		if (std::find(state.ids.begin(), state.ids.end(), _actor->GetId()) == state.ids.end()) state.ids.push_back(_actor->GetId());
	state.opening = true;
}

void Outliner::DrawBatchRename(EditorContext& _context, Level& _level)
{
	if (state.opening) { ImGui::OpenPopup(POPUP); state.opening = false; state.open = true; }
	if (!state.open) return;
	ImGui::SetNextWindowSize(ImVec2(620.f, 520.f), ImGuiCond_Appearing);
	if (!ImGui::BeginPopupModal(POPUP, &state.open)) return;

	BatchRename& _options = state.options;
	if (ImGui::BeginTable("##fields", 2))
	{
		ImGui::TableNextColumn();
		Field("##Find", state.find, sizeof(state.find), _options.find, "Text to look for in each name.");
		ImGui::TableNextColumn();
		Field("##Pattern", state.pattern, sizeof(state.pattern), _options.pattern,
			"The new name. {name}: the name (after Find / Replace), {class}: the class, {index}: a number, {index:03}: a number on 3 digits (007).");
		ImGui::TableNextColumn();
		Field("##Replace with", state.replace, sizeof(state.replace), _options.replace, "What replaces it. Empty: the text found is removed.");
		ImGui::TableNextColumn();
		Field("##Prefix", state.prefix, sizeof(state.prefix), _options.prefix, "Added in front of every name.");
		ImGui::TableNextColumn();
		ImGui::Checkbox("Match case", &_options.matchCase);
		EditorUI::Tooltip("Find only the text written with the same capitals.");
		ImGui::TableNextColumn();
		Field("##Suffix", state.suffix, sizeof(state.suffix), _options.suffix, "Added at the end of every name.");
		ImGui::EndTable();
	}

	const char* _cases[] = { "Keep Case", "UPPER CASE", "lower case" };
	int _case = static_cast<int>(_options.casing);
	ImGui::SetNextItemWidth(140.f);
	if (ImGui::Combo("##case", &_case, _cases, IM_ARRAYSIZE(_cases))) _options.casing = static_cast<BatchRename::Case>(_case);
	EditorUI::Tooltip("Changes the capitals of the whole new name.");
	ImGui::SameLine();
	ImGui::SetNextItemWidth(110.f);
	ImGui::InputInt("Start", &_options.start);
	EditorUI::Tooltip("The {index} of the first actor (they are numbered in the order of the Outliner).");
	ImGui::SameLine();
	ImGui::SetNextItemWidth(110.f);
	ImGui::InputInt("Step", &_options.step);
	EditorUI::Tooltip("Added to {index} from one actor to the next.");

	const std::vector<Preview> _preview = MakePreview(_level);
	int _changes = 0, _warnings = 0;
	bool _blocked = false;
	for (const Preview& _row : _preview)
	{
		_changes += _row.name != _row.actor->GetName() ? 1 : 0;
		_warnings += !_row.problem.empty() && _row.problem != "Unchanged" ? 1 : 0;
		_blocked = _blocked || _row.blocking;
	}

	ImGui::Separator();
	const float _footer = ImGui::GetFrameHeightWithSpacing() * 2.f;
	if (ImGui::BeginTable("##preview", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable, ImVec2(0.f, -_footer)))
	{
		ImGui::TableSetupScrollFreeze(0, 1);
		ImGui::TableSetupColumn("Current Name");
		ImGui::TableSetupColumn("New Name");
		ImGui::TableSetupColumn("Check", ImGuiTableColumnFlags_WidthFixed, 150.f);
		ImGui::TableHeadersRow();
		ImGuiListClipper _clipper;
		_clipper.Begin(static_cast<int>(_preview.size()));
		while (_clipper.Step())
			for (int _i = _clipper.DisplayStart; _i < _clipper.DisplayEnd; ++_i)
			{
				const Preview& _row = _preview[_i];
				ImGui::TableNextRow();
				ImGui::TableNextColumn();
				ImGui::TextUnformatted(_row.actor->GetName().c_str());
				ImGui::TableNextColumn();
				ImGui::TextUnformatted(_row.name.c_str());
				ImGui::TableNextColumn();
				if (_row.problem.empty()) ImGui::TextColored(EditorTheme::Get(EditorTheme::Custom::NotifySuccess), "OK");
				else if (_row.problem == "Unchanged") ImGui::TextDisabled("Unchanged");
				else ImGui::TextColored(EditorTheme::Get(_row.blocking ? EditorTheme::Custom::ConsoleError : EditorTheme::Custom::ConsoleWarning), "%s", _row.problem.c_str());
			}
		ImGui::EndTable();
	}

	ImGui::TextDisabled("%d of %d renamed%s", _changes, static_cast<int>(_preview.size()),
		_warnings > 0 ? (", " + std::to_string(_warnings) + " name(s) shared: event lists aim at names, keep them unique").c_str() : "");
	ImGui::BeginDisabled(_blocked || _changes == 0);
	if (ImGui::Button("Rename"))
	{
		std::vector<Renaming> _renamings;
		for (const Preview& _row : _preview)
			if (_row.name != _row.actor->GetName()) _renamings.push_back({ _row.actor, nullptr, _row.name });
		_context.history.Record(_context, "Batch Rename " + std::to_string(_renamings.size()) + " actors");
		const RenameResult _result = RenameObjects(_level, _renamings);
		for (const Renaming& _renaming : _renamings) Flash("a" + std::to_string(_renaming.actor->GetId()));
		LOG(VerbosityType::Log, "Outliner: batch renamed " + std::to_string(_result.renamed) + " actor(s)");
		Notify(std::to_string(_result.renamed) + " actor(s) renamed (Ctrl+Z undoes it all)", NotifyType::Success);
		SayRenameResult(_result);
		state.open = false;
		ImGui::CloseCurrentPopup();
	}
	ImGui::EndDisabled();
	EditorUI::Tooltip(_blocked ? "A new name is empty: fix the fields first." : "Applies the new names, as one undo step. Event lists that named an actor follow its new name.");
	ImGui::SameLine();
	if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) { state.open = false; ImGui::CloseCurrentPopup(); }
	EditorUI::Tooltip("Closes without renaming anything.");
	ImGui::EndPopup();
}
