#include "EditorContext.h"
#include "EditorWidgets.h"
#include "EditorAssets.h"
#include "AssetUsage.h"
#include <imgui.h>
#include <set>
#include "ContentBrowser.h"

// The Reference Viewer: which files name an asset, which assets a file names, and the assets nothing names (AssetUsage).
using namespace Krampus;
using namespace Krampus::ContentInternal;

namespace
{
	struct ReferencesState
	{
		AssetUsage::Graph				graph;
		std::uint64_t					version		= 0;
		bool							scanned		= false;
		bool							open		= false;
		int								showTab		= -1;	// a tab to bring to the front once (0 references, 1 unused)
		std::string						target;				// "Content/..." of the file looked at
		std::set<std::string>			checked;			// in the unused list
	} state;

	const std::filesystem::path SETTINGS_FILE = "Settings/EngineSettings.cfg";	// names the start scene

	// Scanned again only when a file of Content changed (the index's version): the scenes are read, not per frame.
	const AssetUsage::Graph& Graph()
	{
		if (!state.scanned || state.version != ContentIndex().Version())
		{
			state.graph = AssetUsage::Scan(CONTENT_DIRECTORY, { SETTINGS_FILE });
			state.version = ContentIndex().Version();
			state.scanned = true;
		}
		return state.graph;
	}

	bool Under(const std::string& _path, const std::string& _folder)
	{
		return _path == _folder || (_path.starts_with(_folder) && _path.size() > _folder.size() && _path[_folder.size()] == '/');
	}

	const std::vector<std::string>& Of(const std::map<std::string, std::vector<std::string>>& _map, const std::string& _key)
	{
		static const std::vector<std::string> NONE;
		const auto _it = _map.find(_key);
		return _it == _map.end() ? NONE : _it->second;
	}

	// One file of a list: click shows it in the Content browser, double click opens it, right click looks at its references.
	void FileRow(EditorContext& _context, const std::string& _path)
	{
		const bool _inContent = Under(_path, CONTENT_DIRECTORY.generic_string());
		if (ImGui::Selectable(_path.c_str(), false, ImGuiSelectableFlags_AllowDoubleClick))
		{
			if (!_inContent)								ShowInExplorer(_path);
			else if (ImGui::IsMouseDoubleClicked(0))		OpenAsset(_context, _path);
			else											ShowInContentBrowser(_path);
		}
		EditorUI::Tooltip(_inContent ? "Click: show it in the Content browser. Double click: open it. Right click: its own references." : "Click: show it in the Explorer.");
		if (_inContent && ImGui::BeginPopupContextItem())
		{
			if (ImGui::MenuItem("References of This File")) state.target = _path;
			EditorUI::Tooltip("Looks at what names this file and what it names.");
			ImGui::EndPopup();
		}
	}

	void FileList(EditorContext& _context, const char* _title, const std::vector<std::string>& _files, const char* _empty)
	{
		ImGui::SeparatorText((std::string(_title) + " (" + std::to_string(_files.size()) + ")").c_str());
		if (_files.empty()) ImGui::TextDisabled("%s", _empty);
		ImGui::PushID(_title);
		for (const std::string& _file : _files) FileRow(_context, _file);
		ImGui::PopID();
	}

	void DrawReferencesTab(EditorContext& _context)
	{
		if (state.target.empty())
		{
			ImGui::TextDisabled("Right click a file in the Content browser > References.");
			return;
		}
		ImGui::TextUnformatted(state.target.c_str());
		const AssetUsage::Graph& _graph = Graph();
		FileList(_context, "Used by", Of(_graph.usedBy, state.target), "Nothing names it: no scene, asset, script string or setting.");
		FileList(_context, "Uses", Of(_graph.uses, state.target), "It names no other asset.");
	}

	void DrawUnusedTab(EditorContext& _context, BrowserState& _browser)
	{
		const std::vector<std::string> _unused = AssetUsage::Unused(Graph());
		std::erase_if(state.checked, [&](const std::string& _path) { return std::find(_unused.begin(), _unused.end(), _path) == _unused.end(); });

		ImGui::TextWrapped("%zu assets that no scene, asset, script string or EngineSettings.cfg names. A name built by code (\"Level\" + number) is not seen: check before deleting.", _unused.size());
		if (ImGui::Button("Check All")) state.checked.insert(_unused.begin(), _unused.end());
		EditorUI::Tooltip("Checks every file of the list.");
		ImGui::SameLine();
		if (ImGui::Button("Uncheck All")) state.checked.clear();
		EditorUI::Tooltip("Unchecks every file of the list.");
		ImGui::SameLine();
		ImGui::BeginDisabled(state.checked.empty());
		if (ImGui::Button(("Delete Checked (" + std::to_string(state.checked.size()) + ")...").c_str()))
			StartDelete(_browser, std::vector<std::filesystem::path>(state.checked.begin(), state.checked.end()));
		ImGui::EndDisabled();
		EditorUI::Tooltip("Asks first, then moves the checked files to the Recycle Bin (Undo in a Content browser brings them back).");

		if (ImGui::BeginChild("##unused", ImVec2(0.f, 0.f), ImGuiChildFlags_Borders))
			for (const std::string& _path : _unused)
			{
				ImGui::PushID(_path.c_str());
				bool _checked = state.checked.contains(_path);
				if (ImGui::Checkbox("##check", &_checked)) { if (_checked) state.checked.insert(_path); else state.checked.erase(_path); }
				EditorUI::Tooltip("Checked: deleted by Delete Checked.");
				ImGui::SameLine();
				FileRow(_context, _path);
				ImGui::PopID();
			}
		ImGui::EndChild();
	}
}

void ContentInternal::ShowReferences(const std::filesystem::path& _file)
{
	state.target = _file.generic_string();
	state.open = true;
	state.showTab = 0;
	ImGui::SetWindowFocus("Reference Viewer");
}

void ContentInternal::ShowUnusedAssets()
{
	state.open = true;
	state.showTab = 1;
	ImGui::SetWindowFocus("Reference Viewer");
}

std::vector<std::string> ContentInternal::UsersOutside(const std::vector<std::filesystem::path>& _paths)
{
	std::vector<std::string> _folders;
	for (const std::filesystem::path& _path : _paths) _folders.push_back(_path.generic_string());
	const auto _deleted = [&](const std::string& _file) { return std::any_of(_folders.begin(), _folders.end(), [&](const std::string& _f) { return Under(_file, _f); }); };

	std::set<std::string> _users;
	for (const auto& [_asset, _by] : Graph().usedBy)
		if (_deleted(_asset))
			for (const std::string& _user : _by) if (!_deleted(_user)) _users.insert(_user);
	return { _users.begin(), _users.end() };
}

void ContentInternal::DrawReferenceViewer(EditorContext& _context, BrowserState& _browser)
{
	if (!state.open) return;
	ImGui::SetNextWindowSize(ImVec2(520.f, 420.f), ImGuiCond_FirstUseEver);
	if (ImGui::Begin("Reference Viewer", &state.open))
	{
		ImGui::TextDisabled("Saved files only: unsaved changes of the open scene are not counted.");
		if (ImGui::BeginTabBar("##references"))
		{
			if (ImGui::BeginTabItem("References", nullptr, state.showTab == 0 ? ImGuiTabItemFlags_SetSelected : 0))
			{
				DrawReferencesTab(_context);
				ImGui::EndTabItem();
			}
			if (ImGui::BeginTabItem("Unused Assets", nullptr, state.showTab == 1 ? ImGuiTabItemFlags_SetSelected : 0))
			{
				DrawUnusedTab(_context, _browser);
				ImGui::EndTabItem();
			}
			state.showTab = -1;
			ImGui::EndTabBar();
		}
	}
	ImGui::End();
}
