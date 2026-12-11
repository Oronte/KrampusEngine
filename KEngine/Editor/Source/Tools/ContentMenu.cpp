#include "EditorPanels.h"
#include "EditorAssets.h"
#include "EditorWidgets.h"
#include "Shortcuts.h"
#include "ContentInternal.h"
#include <imgui.h>

using namespace Krampus;
using namespace Krampus::ContentInternal;

// The Assets menu of the menu bar: the actions of the Content browser's right click menus, on the folder it shows and the file
// selected in it. What needs a window of the browser (a name to type, a confirmation) is asked to it (g_menuRequests) and the
// browser comes to the front to show it.
void Krampus::DrawAssetsMenu(EditorContext& _context)
{
	std::error_code _error;
	const std::filesystem::path _folder = g_shownFolder.empty() ? CONTENT_DIRECTORY : g_shownFolder;
	const std::filesystem::path _selected = std::filesystem::exists(g_selectedEntry, _error) ? g_selectedEntry : std::filesystem::path();
	const bool _hasSelection = !_selected.empty();
	const auto _ask = []() { ImGui::SetWindowFocus("Content"); };

	ImGui::TextDisabled("Folder: %s", PrintablePath(_folder).c_str());
	ImGui::TextDisabled("Selected: %s", _hasSelection ? _selected.filename().string().c_str() : "nothing");

	ImGui::SeparatorText("Creation");
	if (ImGui::BeginMenu("Create"))
	{
		const std::vector<NewAsset>& _kinds = NewAssetKinds();
		for (int _i = 0; _i < static_cast<int>(_kinds.size()); ++_i)
		{
			if (ImGui::MenuItem(_kinds[_i].label.c_str())) { g_menuRequests.createKind = _i; _ask(); }
			EditorUI::Tooltip(_kinds[_i].tooltip.c_str());
		}
		ImGui::EndMenu();
	}
	EditorUI::Tooltip("A new file of the engine's formats, in the folder shown by the Content browser.");
	if (ImGui::MenuItem("New Folder")) { g_menuRequests.newFolder = true; _ask(); }
	EditorUI::Tooltip("A folder in the folder shown by the Content browser.");
	if (ImGui::MenuItem("New Script...")) { g_menuRequests.newScript = true; _ask(); }
	EditorUI::Tooltip("A class of the game (actor, component, widget) in Content/Scripts, compiled with the game.");

	ImGui::SeparatorText("Navigation");
	if (ImGui::MenuItem("Open", nullptr, false, _hasSelection))
	{
		if (std::filesystem::is_directory(_selected, _error)) { g_menuRequests.openFolder = _selected; _ask(); }
		else OpenAsset(_context, _selected);
	}
	EditorUI::Tooltip("Opens the selected file in its editor (a folder: shows it in the Content browser).");
	if (ImGui::MenuItem("Show in Explorer")) ShowInExplorer(_hasSelection ? _selected : _folder);
	EditorUI::Tooltip("The selected file (or the folder shown) in Windows Explorer.");
	if (ImGui::MenuItem("Copy Path", nullptr, false, _hasSelection)) ImGui::SetClipboardText(_selected.generic_string().c_str());
	EditorUI::Tooltip("Copies the path of the selected file.");
	if (ImGui::MenuItem("Content Browser")) _ask();
	EditorUI::Tooltip("Brings the Content browser to the front.");

	ImGui::SeparatorText("Editing");
	const bool _editable = _hasSelection && CanDelete(_selected);
	if (ImGui::MenuItem("Rename", Shortcuts::Text("Rename File").c_str(), false, _editable)) { g_menuRequests.rename = true; _ask(); }
	EditorUI::Tooltip("Renames the selected file; the scenes and assets that name it follow.");
	if (ImGui::MenuItem("Delete", Shortcuts::Text("Delete File").c_str(), false, _editable)) { g_menuRequests.remove = true; _ask(); }
	EditorUI::Tooltip("Sends the selected file to the Recycle Bin, after a confirmation.");

	ImGui::SeparatorText("Organization");
	FavoriteMenuItem(_folder);
}
