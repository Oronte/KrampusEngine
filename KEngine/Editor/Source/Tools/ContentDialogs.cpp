#include "EditorContext.h"
#include "EditorBuild.h"
#include "EditorWidgets.h"
#include "EditorThumbnails.h"
#include "ScriptCreator.h"
#include <imgui.h>
#include "EditorNotifications.h"
#include "ContentBrowser.h"

using namespace Krampus;
using namespace Krampus::ContentInternal;

// The windows of a Content browser that ask a name or a confirmation: create, rename, delete, new script.

namespace
{
	void DrawNewScript(BrowserState& _browser)
	{
		BrowserDialogs& _d = _browser.dialogs;
		if (_d.create.script)
		{
			_d.create.script = false;
			_d.scriptError.clear();
			RefreshClassNames();	// scripts may have been added or renamed since the last time
			ImGui::OpenPopup("New C++ Script");
		}
		if (!ImGui::BeginPopupModal("New C++ Script", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;

		if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
		ImGui::SetNextItemWidth(260.f);
		ImGui::InputText("Class name", _d.scriptName, sizeof(_d.scriptName));
		EditorUI::Tooltip("Name of the C++ class of the new script (also its file names).");

		// The parent: every class of the engine and of the game that can have children, grouped by what they are.
		const std::vector<ScriptParent> _parents = ScriptParents();
		const auto _chosen = std::find_if(_parents.begin(), _parents.end(), [&](const ScriptParent& _p) { return _p.name == _d.scriptParent; });
		ImGui::SetNextItemWidth(260.f);
		if (ImGui::BeginCombo("Parent class", _d.scriptParent.c_str(), ImGuiComboFlags_HeightLarge))
		{
			ImGui::SetNextItemWidth(-FLT_MIN);
			EditorUI::SearchField("##parentFilter", "Search...", _d.parentFilter, sizeof(_d.parentFilter), "Filters the list of classes.");
			std::string _search = _d.parentFilter;
			std::transform(_search.begin(), _search.end(), _search.begin(), [](unsigned char _c) { return static_cast<char>(std::tolower(_c)); });
			for (const ScriptBase _base : { ScriptBase::Actor, ScriptBase::Component, ScriptBase::Widget, ScriptBase::WidgetComponent })
			{
				ImGui::SeparatorText(NameOfBase(_base));
				for (const ScriptParent& _parent : _parents)
				{
					if (_parent.base != _base) continue;
					std::string _lower = _parent.name;
					std::transform(_lower.begin(), _lower.end(), _lower.begin(), [](unsigned char _c) { return static_cast<char>(std::tolower(_c)); });
					if (!_search.empty() && _lower.find(_search) == std::string::npos) continue;
					const std::string _label = _parent.name + (_parent.isScript ? "  (script)" : "") + (_parent.isDiegetic ? "  (diegetic)" : "");
					if (ImGui::Selectable(_label.c_str(), _parent.name == _d.scriptParent)) _d.scriptParent = _parent.name;
				}
			}
			ImGui::EndCombo();
		}
		EditorUI::Tooltip("The class the new script derives from (Actor, a component, a widget, or one of your scripts).");

		// Where: the folder shown when it is in Content/Scripts, else Content/Scripts.
		const bool _inScripts = _browser.current.generic_string().starts_with(SCRIPTS_DIRECTORY.generic_string());
		const std::filesystem::path _folder = _inScripts ? _browser.current : SCRIPTS_DIRECTORY;
		ImGui::TextDisabled("Created in %s", _folder.generic_string().c_str());

		// The name is checked as it is typed: an existing class, a C++ word, a file that is already there...
		const std::string _name = _d.scriptName;
		const std::string _problem = _name.empty() ? std::string() : CheckNewClassName(_name);
		if (!_problem.empty()) EditorUI::Status(NotifyType::Warning, "%s", _problem.c_str());

		ImGui::BeginDisabled(_name.empty() || !_problem.empty() || _chosen == _parents.end());
		if (ImGui::Button("Create", ImVec2(110.f, 0.f)))
		{
			_d.scriptError = CreateScript(_name, *_chosen, _folder);
			if (_d.scriptError.empty())
			{
				_d.scriptName[0] = '\0';
				ImGui::CloseCurrentPopup();
			}
		}
		ImGui::EndDisabled();
		ImGui::SameLine();
		if (ImGui::Button("Cancel", ImVec2(110.f, 0.f)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
		if (_chosen == _parents.end()) ImGui::TextDisabled("Pick a parent class");
		if (!_d.scriptError.empty()) EditorUI::Status(NotifyType::Error, "%s", _d.scriptError.c_str());
		ImGui::EndPopup();
	}

	void DrawCreate(EditorContext& _context, BrowserState& _browser)
	{
		CreateRequest& _create = _browser.dialogs.create;
		if (_create.ask)
		{
			ImGui::OpenPopup("Create");
			_create.ask = false;
		}
		if (!ImGui::BeginPopupModal("Create", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;

		const NewAsset _kind = NewAssetKinds()[std::clamp(_create.kind, 0, static_cast<int>(NewAssetKinds().size()) - 1)];
		ImGui::Text("New %s in %s", _kind.label.c_str(), PrintablePath(_create.folder).c_str());
		if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
		const bool _enter = ImGui::InputText("##createName", _create.name, sizeof(_create.name), ImGuiInputTextFlags_EnterReturnsTrue);
		EditorUI::Tooltip("Name of the file. Enter creates it and opens it in its editor, Escape cancels.");
		ImGui::SameLine();
		ImGui::TextDisabled("%s", _kind.extension.c_str());
		if (!_create.error.empty()) EditorUI::Status(NotifyType::Error, "%s", _create.error.c_str());

		if (ImGui::Button("Create", ImVec2(110.f, 0.f)) || _enter)
		{
			std::filesystem::path _result;
			_create.error = CreateAsset(_kind, _create.folder, _create.name, _result);
			if (_create.error.empty())
			{
				Navigate(_browser, _create.folder);
				_browser.selected = _result;
				ContentIndex().Refresh(_result);	// shown at once, before the watcher reports it
				RecordCreated("Create " + _result.filename().string(), { _result });
				OpenAsset(_context, _result);
				ImGui::CloseCurrentPopup();
			}
		}
		ImGui::SameLine();
		if (ImGui::Button("Cancel", ImVec2(110.f, 0.f)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
	}

	void DrawRename(EditorContext& _context, BrowserState& _browser)
	{
		BrowserDialogs& _d = _browser.dialogs;
		if (_d.askRename)
		{
			ImGui::OpenPopup("Rename");
			_d.askRename = false;
		}
		if (!ImGui::BeginPopupModal("Rename", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;

		const bool _isFile = !std::filesystem::is_directory(_d.renameTarget);
		if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
		const bool _enter = ImGui::InputText("##name", _d.renameBuffer, sizeof(_d.renameBuffer), ImGuiInputTextFlags_EnterReturnsTrue);
		EditorUI::Tooltip("The new name. Enter renames, Escape cancels. The scenes and assets that name it follow.");
		if (_isFile)
		{
			ImGui::SameLine();
			ImGui::TextDisabled("%s", _d.renameTarget.extension().string().c_str());
		}
		if (IsScriptFile(_d.renameTarget)) ImGui::TextDisabled("The .h and the .cpp are renamed, and the class name changes inside.");
		if (!_d.renameError.empty()) EditorUI::Status(NotifyType::Error, "%s", _d.renameError.c_str());

		if (ImGui::Button("Rename", ImVec2(110.f, 0.f)) || _enter)
		{
			std::string _newName = _d.renameBuffer;
			if (_isFile && !IsScriptFile(_d.renameTarget)) _newName += _d.renameTarget.extension().string();

			std::filesystem::path _result;
			const AssetReferences::Renames _renames = AssetReferences::NamesOf(_d.renameTarget, _d.renameTarget.parent_path() / _newName);
			_d.renameError = RenameEntry(_d.renameTarget, _newName, _result);
			if (_d.renameError.empty())
			{
				FollowMove(_context, _renames, _d.renameTarget, _result);
				RecordMoves("Rename " + _d.renameTarget.filename().string(), { { _d.renameTarget, _result } });
				LOG_MSG("Renamed " + _d.renameTarget.generic_string() + " to " + _result.generic_string());
				ContentIndex().Refresh(_d.renameTarget);
				ContentIndex().Refresh(_result);
				_browser.selected = _result;
				ForgetPreview(_d.renameTarget);
				ImGui::CloseCurrentPopup();
			}
		}
		ImGui::SameLine();
		if (ImGui::Button("Cancel", ImVec2(110.f, 0.f)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
	}

	void DrawDelete(BrowserState& _browser)
	{
		BrowserDialogs& _d = _browser.dialogs;
		if (_d.askDelete)
		{
			ImGui::OpenPopup("Delete from Content");
			_d.askDelete = false;
			_d.deleteUsers = UsersOutside(_d.pendingDelete);	// read once: it reads the scenes
		}
		if (!ImGui::BeginPopupModal("Delete from Content", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;

		ImGui::TextUnformatted("These will be moved to the Recycle Bin:");
		for (std::size_t _i = 0; _i < _d.pendingDelete.size(); ++_i)
		{
			const std::filesystem::path& _file = _d.pendingDelete[_i];
			if (_i == 12) { ImGui::BulletText("and %zu more", _d.pendingDelete.size() - _i); break; }	// a long selection: the dialog stays small
			ImGui::BulletText("%s", _file.generic_string().c_str());
			if (std::filesystem::is_directory(_file)) ImGui::TextDisabled("    (the folder and everything in it)");
		}
		if (!_d.deleteUsers.empty())
		{
			ImGui::Spacing();
			EditorUI::Status(NotifyType::Warning, "Still named by %zu file(s): they will show it missing.", _d.deleteUsers.size());
			for (std::size_t _i = 0; _i < _d.deleteUsers.size(); ++_i)
			{
				if (_i == 8) { ImGui::BulletText("and %zu more", _d.deleteUsers.size() - _i); break; }
				ImGui::BulletText("%s", _d.deleteUsers[_i].c_str());
			}
		}
		ImGui::Spacing();

		if (ImGui::Button("Delete", ImVec2(110.f, 0.f)))
		{
			bool _scriptsDeleted = false;
			for (const std::filesystem::path& _file : _d.pendingDelete)
				if (IsScriptFile(_file) || std::filesystem::is_directory(_file)) _scriptsDeleted = true;	// a folder may hold scripts

			const std::string _label = "Delete " + (_d.pendingDelete.size() == 1 ? _d.pendingDelete.front().filename().string() : std::to_string(_d.pendingDelete.size()) + " items");
			const bool _recorded = RecordBefore(_label, _d.pendingDelete);
			if (!_recorded) Notify("Too big for the Content history: Ctrl+Z will not bring it back, the Recycle Bin will.", NotifyType::Warning);
			const bool _deleted = MoveToRecycleBin(_d.pendingDelete);
			if (_recorded) { if (_deleted) RecordAfter(); else DropLastRecord(); }
			if (_deleted)
				LOG_MSG("Moved to the Recycle Bin: " + _d.pendingDelete.front().generic_string() + (_d.pendingDelete.size() > 1 ? " and " + std::to_string(_d.pendingDelete.size() - 1) + " more" : ""));
			else
				LOG_ERROR("Cannot delete " + _d.pendingDelete.front().generic_string() + " (file in use?)");

			for (const std::filesystem::path& _file : _d.pendingDelete)
			{
				ContentIndex().Refresh(_file);
				ForgetPreview(_file);
			}
			_browser.selected.clear();
			_browser.selection.clear();
			_d.pendingDelete.clear();
			if (_scriptsDeleted) RefreshSolution(true);	// they must leave the Visual Studio project too
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		if (ImGui::Button("Cancel", ImVec2(110.f, 0.f)) || ImGui::IsKeyPressed(ImGuiKey_Escape))
		{
			_d.pendingDelete.clear();
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
}

void ContentInternal::FollowMove(EditorContext& _context, const AssetReferences::Renames& _renames, const std::filesystem::path& _from, const std::filesystem::path& _to)
{
	// The path of the scene being edited follows too.
	std::error_code _error;
	const std::filesystem::path _inside = std::filesystem::relative(_context.scenePath, _from, _error);
	if (!_context.scenePath.empty() && !_error && !_inside.empty() && _inside.begin()->string() != "..")
		_context.scenePath = _inside == "." ? _to : _to / _inside;

	CollectionsFollow(_from, _to);	// the collections and the recent files keep the file
	const int _files = AssetReferences::Update(_context, _renames);
	if (_files > 0) LOG_MSG("Content: " + std::to_string(_files) + " scene(s) or asset(s) now use the new name");
}

void ContentInternal::DrawDialogs(EditorContext& _context, BrowserState& _browser)
{
	DrawNewScript(_browser);
	DrawCreate(_context, _browser);
	DrawRename(_context, _browser);
	DrawDelete(_browser);
	DrawBatchRename(_context, _browser);
	DrawImportConflicts(_browser);
}
