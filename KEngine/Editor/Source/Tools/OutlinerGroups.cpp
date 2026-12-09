#include "OutlinerPanel.h"
#include "EditorNotifications.h"
#include "EditorWidgets.h"
#include "EditorTheme.h"
#include <functional>
#include "Actors/Actor.h"

// Selection groups: actors saved under a name ("All Enemies") to select them again. Unlike folders they do not organize the list,
// unlike gameplay tags the game never sees them, and an actor can be in several. They are kept in the scene by actor id
// (Level::selectionGroups); ids of deleted actors are skipped here and dropped when the scene is read.

using namespace Krampus;
using namespace Krampus::Outliner;

namespace
{
	struct GroupState
	{
		bool	opening		= false;	// OpenPopup on the next draw (asked from inside a menu)
		int		renaming	= -1;		// index of the group being renamed, -1: a new group from the selection
		char	name[128]	= "";
	} state;

	const char* const POPUP = "Selection Group";

	std::vector<std::uint64_t> SelectionIds(const EditorContext& _context)
	{
		std::vector<std::uint64_t> _ids;
		for (const Actor* _actor : _context.selection) _ids.push_back(_actor->GetId());
		return _ids;
	}

	void AskName(const int& _renaming, const std::string& _name)
	{
		state.renaming = _renaming;
		std::snprintf(state.name, sizeof(state.name), "%s", _name.c_str());
		state.opening = true;
	}

	// Changes the ids of a group as one undo step (the groups are saved with the scene).
	void ChangeGroup(EditorContext& _context, Level& _level, const size_t& _index, const std::string& _label, const std::function<void(std::vector<std::uint64_t>&)>& _change)
	{
		_context.history.Record(_context, _label);
		std::vector<std::uint64_t>& _ids = _level.selectionGroups[_index].ids;
		_change(_ids);
		// Drops the ids of actors that are gone, and doubles.
		std::vector<std::uint64_t> _kept;
		for (const Actor* _actor : GroupMembers(_level, _level.selectionGroups[_index])) _kept.push_back(_actor->GetId());
		_ids = std::move(_kept);
		LOG(VerbosityType::Log, "Outliner: " + _label);
	}

	void GroupMenu(EditorContext& _context, Level& _level, const size_t& _index)
	{
		const Level::SelectionGroup& _group = _level.selectionGroups[_index];
		const std::vector<Actor*> _members = GroupMembers(_level, _group);
		const std::string _name = _group.name;
		const bool _any = !_context.selection.empty();
		if (!ImGui::BeginMenu((_name + "  (" + std::to_string(_members.size()) + ")##group" + std::to_string(_index)).c_str())) return;

		if (ImGui::MenuItem("Select", nullptr, false, !_members.empty()))
		{
			_context.Select(nullptr);
			for (Actor* _actor : _members) _context.AddToSelection(_actor);
		}
		EditorUI::Tooltip("Selects the actors of this group (instead of the current selection).");
		if (ImGui::MenuItem("Add To Selection", nullptr, false, !_members.empty()))
			for (Actor* _actor : _members) _context.AddToSelection(_actor);
		EditorUI::Tooltip("Selects them too, keeping what is selected.");
		ImGui::Separator();
		if (ImGui::MenuItem("Add Selected Actors", nullptr, false, _any))
		{
			const std::vector<std::uint64_t> _ids = SelectionIds(_context);
			panel.deferred.push_back([&_context, &_level, _index, _name, _ids]()
				{ ChangeGroup(_context, _level, _index, "Add to group " + _name, [&_ids](std::vector<std::uint64_t>& _group) { _group.insert(_group.end(), _ids.begin(), _ids.end()); }); });
		}
		EditorUI::Tooltip("Puts the selected actors in this group too.");
		if (ImGui::MenuItem("Remove Selected Actors", nullptr, false, _any))
		{
			const std::vector<std::uint64_t> _ids = SelectionIds(_context);
			panel.deferred.push_back([&_context, &_level, _index, _name, _ids]()
				{
					ChangeGroup(_context, _level, _index, "Remove from group " + _name, [&_ids](std::vector<std::uint64_t>& _group)
						{ std::erase_if(_group, [&_ids](const std::uint64_t _id) { return std::find(_ids.begin(), _ids.end(), _id) != _ids.end(); }); });
				});
		}
		EditorUI::Tooltip("Takes the selected actors out of this group. The actors are not changed.");
		if (ImGui::MenuItem("Update From Selection", nullptr, false, _any))
		{
			const std::vector<std::uint64_t> _ids = SelectionIds(_context);
			panel.deferred.push_back([&_context, &_level, _index, _name, _ids]()
				{ ChangeGroup(_context, _level, _index, "Update group " + _name, [&_ids](std::vector<std::uint64_t>& _group) { _group = _ids; }); });
		}
		EditorUI::Tooltip("The group becomes exactly the current selection.");
		ImGui::Separator();
		if (ImGui::MenuItem("Rename...")) AskName(static_cast<int>(_index), _name);
		EditorUI::Tooltip("Gives the group another name.");
		if (ImGui::MenuItem("Delete Group"))
			panel.deferred.push_back([&_context, &_level, _index, _name]()
				{
					_context.history.Record(_context, "Delete group " + _name);
					_level.selectionGroups.erase(_level.selectionGroups.begin() + static_cast<std::ptrdiff_t>(_index));
					LOG(VerbosityType::Log, "Outliner: deleted group " + _name);
				});
		EditorUI::Tooltip("Forgets the group. Its actors stay in the scene, unchanged.");
		ImGui::EndMenu();
	}
}

void Outliner::SelectionGroupsMenu(EditorContext& _context, Level& _level)
{
	if (!ImGui::BeginMenu("Selection Groups")) return;
	if (ImGui::MenuItem("Save Selection As Group...", nullptr, false, !_context.selection.empty())) AskName(-1, UniqueGroupName(_level, "Group"));
	EditorUI::Tooltip("Keeps the selected actors under a name, to select them again later. Saved in the scene.");
	if (!_level.selectionGroups.empty()) ImGui::Separator();
	for (size_t _index = 0; _index < _level.selectionGroups.size(); ++_index) GroupMenu(_context, _level, _index);
	if (_level.selectionGroups.empty()) ImGui::TextDisabled("No group yet");
	ImGui::EndMenu();
}

void Outliner::DrawGroupPopup(EditorContext& _context, Level& _level)
{
	if (state.opening) { ImGui::OpenPopup(POPUP); state.opening = false; }
	if (!ImGui::BeginPopupModal(POPUP, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
	if (state.renaming >= static_cast<int>(_level.selectionGroups.size())) { ImGui::CloseCurrentPopup(); ImGui::EndPopup(); return; }	// an undo removed it

	ImGui::TextUnformatted(state.renaming < 0 ? "Name of the new group:" : "New name of the group:");
	if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
	ImGui::SetNextItemWidth(320.f);
	const bool _enter = ImGui::InputText("##groupName", state.name, sizeof(state.name), ImGuiInputTextFlags_EnterReturnsTrue);
	EditorUI::Tooltip("Any name, e.g. All Enemies. Two groups cannot share a name.");

	const std::string _name = state.name;
	const bool _same = state.renaming >= 0 && _level.selectionGroups[state.renaming].name == _name;
	const bool _taken = !_same && UniqueGroupName(_level, _name) != _name;
	const bool _valid = !_name.empty() && !_taken;
	if (_taken) ImGui::TextColored(EditorTheme::Get(EditorTheme::Custom::ConsoleWarning), "A group already has this name.");

	ImGui::BeginDisabled(!_valid);
	const bool _ok = ImGui::Button("OK") || (_enter && _valid);
	ImGui::EndDisabled();
	ImGui::SameLine();
	if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) { ImGui::CloseCurrentPopup(); ImGui::EndPopup(); return; }

	if (_ok)
	{
		if (state.renaming < 0)
		{
			_context.history.Record(_context, "New group " + _name);
			_level.selectionGroups.push_back(Level::SelectionGroup{ _name, SelectionIds(_context) });
			Notify("Group \"" + _name + "\" saved (" + std::to_string(_context.selection.size()) + " actor(s))", NotifyType::Info);
		}
		else if (!_same)
		{
			_context.history.Record(_context, "Rename group " + _level.selectionGroups[state.renaming].name);
			_level.selectionGroups[state.renaming].name = _name;
		}
		LOG(VerbosityType::Log, "Outliner: group " + _name);
		ImGui::CloseCurrentPopup();
	}
	ImGui::EndPopup();
}
