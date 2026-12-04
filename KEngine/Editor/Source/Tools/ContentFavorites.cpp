#include "EditorContext.h"
#include "EditorWidgets.h"
#include "ContentInternal.h"
#include <fstream>

using namespace Krampus;

// Folders pinned at the top of the Content panel (Settings/Editor/ContentFavorites.txt, one path per line).

namespace
{
	struct FavoritesState
	{
		std::vector<std::filesystem::path>	folders;
		bool								loaded	= false;
	} state;

	void Load()
	{
		if (state.loaded) return;
		state.loaded = true;
		std::ifstream _file(CONTENT_FAVORITES_FILE);
		for (std::string _line; std::getline(_file, _line);)
			if (!_line.empty()) state.folders.emplace_back(_line);
	}

	void Save()
	{
		std::error_code _error;
		std::filesystem::create_directories(CONTENT_FAVORITES_FILE.parent_path(), _error);
		std::ofstream _file(CONTENT_FAVORITES_FILE, std::ios::trunc);
		for (const std::filesystem::path& _folder : state.folders)
			_file << _folder.generic_string() << "\n";
	}
}

bool ContentInternal::IsFavorite(const std::filesystem::path& _folder)
{
	Load();
	return std::find(state.folders.begin(), state.folders.end(), _folder) != state.folders.end();
}

void ContentInternal::FavoriteMenuItem(const std::filesystem::path& _folder)
{
	const bool _favorite = IsFavorite(_folder);
	if (ImGui::MenuItem(_favorite ? "Remove from Favorites" : "Add to Favorites"))
	{
		if (_favorite) std::erase(state.folders, _folder);
		else state.folders.push_back(_folder);
		Save();
	}
	EditorUI::Tooltip("Favorite folders are listed at the top of the folder tree: one click to go there.");
}

void ContentInternal::DrawFavorites(std::filesystem::path& _current)
{
	Load();
	std::error_code _error;
	bool _any = false;
	const std::vector<std::filesystem::path> _folders = state.folders;	// a copy: the menu below may remove one
	for (const std::filesystem::path& _folder : _folders)
	{
		if (!std::filesystem::is_directory(_folder, _error)) continue;	// moved or deleted: kept in the file, not shown
		if (!_any) ImGui::SeparatorText("Favorites");
		_any = true;
		ImGui::PushID(_folder.generic_string().c_str());
		if (ImGui::Selectable(_folder.filename().string().c_str(), _folder == _current)) _current = _folder;
		EditorUI::Tooltip(_folder.generic_string().c_str());
		if (ImGui::BeginPopupContextItem("##favoriteMenu"))
		{
			FavoriteMenuItem(_folder);
			ImGui::EndPopup();
		}
		ImGui::PopID();
	}
	if (_any) ImGui::SeparatorText("Folders");
}
