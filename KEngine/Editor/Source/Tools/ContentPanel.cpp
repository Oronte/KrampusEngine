#include "EditorContext.h"
#include "EditorPanels.h"
#include "EditorWidgets.h"
#include "EditorIcons.h"
#include "EditorThumbnails.h"
#include "Shortcuts.h"
#include "ScriptCreator.h"
#include "FileDrop.h"
#include <imgui.h>
#include <imgui_internal.h>
#include "ContentSearch.h"
#include "ContentBrowser.h"

using namespace Krampus;
using namespace Krampus::ContentInternal;

// The Content browsers: "Content" (always there) and the ones opened with New Content Browser. Each has its toolbar (history, path,
// search, view), its sources, its files and a status bar; the Assets menu acts on the last one used.

namespace
{
	struct ContentPanelState
	{
		std::vector<BrowserState>	browsers;
		bool						loaded		= false;
		int							active		= 0;	// index of the browser used last: the Assets menu and Show in Content Browser go there
		std::vector<ImRect>			rects;				// where each window was, for files dropped from the Explorer
		int							copyFrom	= -1;	// New Content Browser asked by the browser of this id
		bool						undoFiles	= false;	// asked this frame (key or menu), done after the browsers are drawn
		bool						redoFiles	= false;
		bool						focused		= false;	// a browser has the focus: the Undo key is the files' (ContentBrowserFocused)
	} state;

	bool IsInside(const std::string& _path, const std::filesystem::path& _shown)
	{
		const std::string _a = _path + "/", _b = AssetRegistry::Key(_shown) + "/";
		return _b.starts_with(_a);
	}

	int NextId()
	{
		int _id = 0;
		for (const BrowserState& _browser : state.browsers) if (!_browser.drawer) _id = std::max(_id, _browser.id + 1);
		return _id;
	}

	bool IconButton(const char* _icon, const char* _fallback, const char* _tooltip, const bool& _enabled = true, const bool& _active = false)
	{
		ImGui::BeginDisabled(!_enabled);
		if (_active) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
		const bool _pressed = ImGui::Button(Icons::Get(_icon, _fallback));
		if (_active) ImGui::PopStyleColor();
		ImGui::EndDisabled();
		EditorUI::Tooltip(_tooltip);
		return _pressed && _enabled;
	}

	void GoBack(BrowserState& _browser)
	{
		if (_browser.back.empty()) return;
		_browser.forward.push_back(_browser.current);
		_browser.current = _browser.back.back();
		_browser.back.pop_back();
		_browser.selected.clear();
		_browser.collection.clear();
		_browser.revealInTree = true;
	}

	void GoForward(BrowserState& _browser)
	{
		if (_browser.forward.empty()) return;
		_browser.back.push_back(_browser.current);
		_browser.current = _browser.forward.back();
		_browser.forward.pop_back();
		_browser.selected.clear();
		_browser.collection.clear();
		_browser.revealInTree = true;
	}

	// The path as buttons; the arrow after each one lists its folders (like the Windows Explorer). A crumb takes a dropped file.
	void DrawBreadcrumb(BrowserState& _browser)
	{
		const std::filesystem::path _shown = _browser.current;
		std::filesystem::path _walk;
		std::filesystem::path _clicked;
		for (const std::filesystem::path& _part : _shown)
		{
			if (!_walk.empty()) ImGui::SameLine(0.f, 2.f);
			_walk = _walk.empty() ? _part : _walk / _part;
			ImGui::PushID(_walk.generic_string().c_str());
			if (ImGui::Button(_part.string().c_str())) _clicked = _walk;
			EditorUI::Tooltip(_walk == _shown ? "The folder shown." : "Goes to this folder. Drop a file here to move it in.");
			if (ImGui::BeginDragDropTarget())
			{
				if (const ImGuiPayload* _payload = ImGui::AcceptDragDropPayload(DRAG_CONTENT))
				{
					g_moveSource = std::filesystem::path(static_cast<const char*>(_payload->Data));
					g_moveFolder = _walk;
				}
				ImGui::EndDragDropTarget();
			}

			std::vector<const AssetRecord*> _folders;
			for (const AssetRecord* _record : ContentIndex().ChildrenOf(_walk))
				if (_record->folder && !IsInternalPath(_record->name)) _folders.push_back(_record);
			if (!_folders.empty())
			{
				ImGui::SameLine(0.f, 0.f);
				if (ImGui::ArrowButton("##folders", ImGuiDir_Right)) ImGui::OpenPopup("##subfolders");
				EditorUI::Tooltip("The folders in it.");
				if (ImGui::BeginPopup("##subfolders"))
				{
					for (const AssetRecord* _folder : _folders)
						if (ImGui::MenuItem(Icons::Label(Icons::Folder, _folder->name).c_str(), nullptr, IsInside(_folder->path, _shown))) _clicked = _folder->path;
					ImGui::EndPopup();
				}
			}
			ImGui::PopID();
		}
		if (!_clicked.empty() && _clicked != _browser.current) Navigate(_browser, _clicked);
	}

	void DrawMoreMenu(BrowserState& _browser)
	{
		if (ImGui::MenuItem("New Content Browser")) state.copyFrom = _browser.id;	// added after the loop over the browsers (it may reallocate them)
		EditorUI::Tooltip("Another Content browser window, on the same folder: to drag files between two folders, or keep one open on a folder.");
		ImGui::Separator();
		ImGui::SetNextItemWidth(140.f);
		EditorUI::SliderFloat("Tile size", &_browser.tileSize, 56.f, 192.f, "%.0f");
		EditorUI::Tooltip("The size of the tiles in the grid view (also Ctrl + mouse wheel over the files).");
		if (ImGui::MenuItem("Show Sources", nullptr, _browser.showSources)) _browser.showSources = !_browser.showSources;
		EditorUI::Tooltip("The favorites and the folder tree on the left.");
		ImGui::Separator();
		if (ImGui::MenuItem("Show in Explorer")) ShowInExplorer(_browser.current);
		EditorUI::Tooltip("The folder shown, in Windows Explorer.");
		if (ImGui::MenuItem("Unused Assets...")) ShowUnusedAssets();
		EditorUI::Tooltip("The assets that no scene, asset, script or setting names, to clean the project up.");
		ImGui::Separator();
		if (ImGui::MenuItem(CanUndoFiles() ? ("Undo " + UndoFilesLabel()).c_str() : "Undo", Shortcuts::Text("Undo").c_str(), false, CanUndoFiles())) state.undoFiles = true;
		EditorUI::Tooltip("Takes back the last thing the Content browsers did to the files (rename, move, create, delete, replace, import). Also the Undo key while a browser has the focus.");
		if (ImGui::MenuItem(CanRedoFiles() ? ("Redo " + RedoFilesLabel()).c_str() : "Redo", Shortcuts::Text("Redo").c_str(), false, CanRedoFiles())) state.redoFiles = true;
		EditorUI::Tooltip("Does again the last file change taken back.");
	}

	void DrawToolbar(BrowserState& _browser)
	{
		if (IconButton(Icons::Back, "<", ("Back to the folder shown before (" + Shortcuts::Text("Content: Back") + ", mouse back button).").c_str(), !_browser.back.empty())) GoBack(_browser);
		ImGui::SameLine(0.f, 2.f);
		if (IconButton(Icons::Forward, ">", ("Forward again (" + Shortcuts::Text("Content: Forward") + ", mouse forward button).").c_str(), !_browser.forward.empty())) GoForward(_browser);
		ImGui::SameLine(0.f, 2.f);
		if (IconButton(Icons::Up, "^", ("The parent folder (" + Shortcuts::Text("Content: Up") + ").").c_str(), _browser.current != CONTENT_DIRECTORY))
			Navigate(_browser, _browser.current.parent_path());
		ImGui::SameLine();
		if (ImGui::Button(Icons::Label(Icons::Add, "Add").c_str())) ImGui::OpenPopup("##add");
		EditorUI::Tooltip("Creates a file or a folder in the folder shown.");
		if (ImGui::BeginPopup("##add"))
		{
			if (ImGui::MenuItem(Icons::Label(Icons::Folder, "New Folder").c_str()))
			{
				_browser.selected = NewFolderIn(_browser.current);
				RecordCreated("New folder " + _browser.selected.filename().string(), { _browser.selected });
				ContentIndex().Refresh(_browser.selected);
			}
			EditorUI::Tooltip("A folder in the folder shown.");
			DrawCreateItems(_browser.current, _browser.dialogs.create);
			ImGui::EndPopup();
		}
		const float _buttons = ImGui::GetFrameHeight() * 7.f + 12.f * ImGui::GetStyle().ItemSpacing.x;
		const float _searchWidth = std::clamp(ImGui::GetContentRegionAvail().x * 0.35f, 90.f, 260.f);
		// On the right: search, views, sources, more.
		ImGui::SameLine();	// then pushed to the right edge when there is room
		ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX() + 8.f, ImGui::GetWindowContentRegionMax().x - _searchWidth - _buttons));
		if (std::exchange(_browser.focusSearch, false)) ImGui::SetKeyboardFocusHere();
		ImGui::SetNextItemWidth(_searchWidth);
		EditorUI::SearchField("##search", "Search...", _browser.filter, sizeof(_browser.filter),
			("Finds files by name, in this folder and its subfolders (" + Shortcuts::Text("Content: Search") + "). Letters in order are enough (hro: Hero).\n"
			"\"exact text\", -not, a,b (either), type:texture, ext:png, path:Characters, name:hero").c_str());
		ImGui::SameLine(0.f, 2.f);
		if (IconButton(Icons::Filter, "Filters", "Filters by type (shown as tags under the path), search in the subfolders.", true, !_browser.typeFilters.empty()))
			ImGui::OpenPopup("##filters");
		if (ImGui::BeginPopup("##filters"))
		{
			DrawFilters(_browser);
			ImGui::EndPopup();
		}
		ImGui::SameLine();
		if (IconButton(Icons::GridView, "Grid", "Tiles with pictures.", true, _browser.view == ContentView::Grid)) _browser.view = ContentView::Grid;
		ImGui::SameLine(0.f, 2.f);
		if (IconButton(Icons::List, "List", "A compact list of names.", true, _browser.view == ContentView::List)) _browser.view = ContentView::List;
		ImGui::SameLine(0.f, 2.f);
		if (IconButton(Icons::Details, "Details", "Columns: type, size, date (click a column to sort).", true, _browser.view == ContentView::Details)) _browser.view = ContentView::Details;
		ImGui::SameLine();
		if (IconButton(Icons::Sources, "Tree", "Shows or hides the favorites and the folder tree.", true, _browser.showSources)) _browser.showSources = !_browser.showSources;
		ImGui::SameLine(0.f, 2.f);
		if (IconButton(Icons::Info, "Info", "Shows or hides the Preview panel: the selected file large, with its details (pixels, length, clips...).", true, _browser.showPreview))
			_browser.showPreview = !_browser.showPreview;
		ImGui::SameLine(0.f, 2.f);
		if (IconButton(Icons::More, "...", "More: another Content browser, tile size, Explorer.")) ImGui::OpenPopup("##more");
		if (ImGui::BeginPopup("##more"))
		{
			DrawMoreMenu(_browser);
			ImGui::EndPopup();
		}
		// The path on its own line, scrolled to its end when it is too long: the deepest folder stays visible.
		if (ImGui::BeginChild("##path", ImVec2(0.f, ImGui::GetFrameHeight()), ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse))
		{
			if (_browser.collection.empty()) DrawBreadcrumb(_browser);
			else
			{
				ImGui::AlignTextToFramePadding();
				ImGui::TextDisabled(_browser.collection == RECENT_COLLECTION ? "Recent files" : "Collection:");
				if (_browser.collection != RECENT_COLLECTION) { ImGui::SameLine(); ImGui::TextUnformatted(_browser.collection.c_str()); }
				ImGui::SameLine();
				if (ImGui::SmallButton(("Back to " + PrintablePath(_browser.current)).c_str())) { _browser.collection.clear(); _browser.selected.clear(); }
				EditorUI::Tooltip("Shows the folder again.");
			}
			ImGui::SetScrollHereX(1.f);
		}
		ImGui::EndChild();

		// The filters as tags, and what is wrong in the search.
		ContentQuery _query;
		_query.Parse(_browser.filter);
		if (!_browser.typeFilters.empty())
		{
			ImGui::AlignTextToFramePadding();
			ImGui::TextDisabled("Filters:");
			DrawFilterTags(_browser);
		}
		if (!_query.Error().empty()) EditorUI::Status(NotifyType::Warning, "%s", _query.Error().c_str());
	}

	void DrawStatusBar(const BrowserState& _browser)
	{
		const std::vector<const AssetRecord*> _items = ItemsOf(_browser);
		const std::vector<std::filesystem::path> _selection = Selection(_browser);
		if (!_browser.collection.empty())
			ImGui::TextDisabled("%zu item%s in %s", _items.size(), _items.size() == 1 ? "" : "s", _browser.collection == RECENT_COLLECTION ? "the recent files" : ("collection " + _browser.collection).c_str());
		else if (_browser.IsSearching())
			ImGui::TextDisabled("%zu result%s in %s%s", _items.size(), _items.size() == 1 ? "" : "s", PrintablePath(_browser.current).c_str(), _browser.searchSubfolders ? " and its subfolders" : "");
		else
			ImGui::TextDisabled("%zu item%s", _items.size(), _items.size() == 1 ? "" : "s");
		if (_selection.size() > 1)
		{
			std::uintmax_t _size = 0;
			for (const std::filesystem::path& _path : _selection)
				if (const AssetRecord* _record = ContentIndex().Find(_path)) _size += _record->size;
			ImGui::SameLine();
			ImGui::TextDisabled("|  %zu selected, %s", _selection.size(), FileSizeText(_size).c_str());
		}
		else if (const AssetRecord* _selected = _browser.selected.empty() ? nullptr : ContentIndex().Find(_browser.selected))
		{
			ImGui::SameLine();
			const AssetType* _type = _selected->folder ? &AssetTypes::Folder() : AssetTypes::OfExtension(_selected->extension);
			ImGui::TextDisabled("|  %s", _selected->name.c_str());
			if (_type) { ImGui::SameLine(); ImGui::TextColored(EditorTheme::Get(_type->color), "%s", _type->label.c_str()); }
			if (!_selected->folder) { ImGui::SameLine(); ImGui::TextDisabled("%s", FileSizeText(_selected->size).c_str()); }
		}
		if (!ContentIndex().IsReady())
		{
			ImGui::SameLine();
			EditorUI::Spinner();
			ImGui::SameLine();
			ImGui::TextDisabled("Reading Content (%zu files)...", ContentIndex().Count());
		}
	}

	void HandleKeys(BrowserState& _browser)
	{
		if (!ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)) return;
		if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows))
		{
			if (ImGui::IsMouseClicked(3)) GoBack(_browser);		// the mouse's back and forward buttons
			if (ImGui::IsMouseClicked(4)) GoForward(_browser);
		}
		if (Shortcuts::Pressed("Content: Back")) GoBack(_browser);
		if (Shortcuts::Pressed("Content: Forward")) GoForward(_browser);
		if (Shortcuts::Pressed("Content: Up") && _browser.current != CONTENT_DIRECTORY) Navigate(_browser, _browser.current.parent_path());
		if (Shortcuts::Pressed("Content: Search")) _browser.focusSearch = true;
		if (Shortcuts::Pressed("Content: Select All")) SelectAll(_browser);
		if (Shortcuts::Pressed("Undo")) state.undoFiles = true;	// the scene's Undo is off while a browser has the focus (EditorCommands.cpp)
		if (Shortcuts::Pressed("Redo") || Shortcuts::Pressed("Redo (second key)")) state.redoFiles = true;
		const std::vector<std::filesystem::path> _selection = Selection(_browser);
		if (_selection.size() > 1)
		{
			if (Shortcuts::Pressed("Rename File")) StartBatchRename(_browser, _selection);
			if (Shortcuts::Pressed("Delete File")) StartDelete(_browser, _selection);
		}
		else if (!_browser.selected.empty() && CanDelete(_browser.selected))
		{
			if (Shortcuts::Pressed("Rename File")) StartRename(_browser, _browser.selected);
			if (Shortcuts::Pressed("Delete File")) StartDelete(_browser, { _browser.selected });
		}
	}

	void DrawBrowser(EditorContext& _context, BrowserState& _browser, const int& _index, const ImVec2* _drop)
	{
		bool _visible = true;
		if (_browser.drawer)
		{
			if (!BeginDrawer(_browser))
			{
				if (state.active == _index) state.active = 0;	// hidden: the Assets menu and Show in Content Browser go to a panel
				return;
			}
		}
		else
		{
			bool* _open = _browser.id == 0 ? nullptr : &_browser.open;
			if (_browser.id != 0) ImGui::SetNextWindowSize(ImVec2(760.f, 420.f), ImGuiCond_FirstUseEver);	// a new browser floats: big enough to use
			_visible = ImGui::Begin(_browser.WindowName().c_str(), _open);
		}
		if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows))
		{
			state.active = _index;
			state.focused = true;
		}
		if (!_visible)
		{
			ImGui::End();
			return;
		}
		const ImVec2 _position = ImGui::GetWindowPos(), _size = ImGui::GetWindowSize();
		state.rects[_index] = ImRect(_position, ImVec2(_position.x + _size.x, _position.y + _size.y));
		if (!ContentIndex().Find(_browser.current) && ContentIndex().IsReady()) _browser.current = CONTENT_DIRECTORY;	// deleted or moved away
		if (IsInternalPath(_browser.current)) _browser.current = CONTENT_DIRECTORY;	// never inside an _internal folder

		DrawToolbar(_browser);
		HandleKeys(_browser);

		const float _statusHeight = ImGui::GetFrameHeightWithSpacing();
		if (_browser.showSources)
		{
			ImGui::SetNextWindowSizeConstraints(ImVec2(80.f, 0.f), ImVec2(600.f, FLT_MAX));
			if (ImGui::BeginChild("##sources", ImVec2(_browser.sourcesWidth, -_statusHeight), ImGuiChildFlags_Borders | ImGuiChildFlags_ResizeX))
			{
				_browser.sourcesWidth = ImGui::GetWindowWidth();
				DrawSources(_context, _browser);
			}
			ImGui::EndChild();
			ImGui::SameLine();
		}
		const float _previewWidth = _browser.showPreview ? std::min(_browser.previewWidth, ImGui::GetContentRegionAvail().x * 0.5f) : 0.f;
		if (ImGui::BeginChild("##files", ImVec2(_browser.showPreview ? -(_previewWidth + ImGui::GetStyle().ItemSpacing.x) : 0.f, -_statusHeight), ImGuiChildFlags_Borders))
			DrawItems(_context, _browser, _drop);
		ImGui::EndChild();
		if (_browser.showPreview)
		{
			ImGui::SameLine();
			if (ImGui::BeginChild("##preview", ImVec2(0.f, -_statusHeight), ImGuiChildFlags_Borders))
				DrawPreviewPanel(_context, _browser);
			ImGui::EndChild();
		}
		DrawStatusBar(_browser);
		DrawDialogs(_context, _browser);
		if (_browser.drawer) { if (EndDrawer(_browser)) state.copyFrom = _browser.id; }
		else ImGui::End();

		if (!_browser.openFolder.empty())
		{
			Navigate(_browser, _browser.openFolder);
			_browser.openFolder.clear();
		}
		if (!_browser.openCollection.empty())
		{
			_browser.collection = _browser.openCollection;
			_browser.openCollection.clear();
			_browser.selected.clear();
			_browser.selection.clear();
		}
	}
}

std::string BrowserState::WindowName() const
{
	if (drawer) return "Content Drawer###ContentDrawer";
	if (id == 0) return "Content";
	return "Content " + std::to_string(id + 1) + "###ContentBrowser" + std::to_string(id);
}

void ContentInternal::Navigate(BrowserState& _browser, const std::filesystem::path& _folder)
{
	if (_folder.empty()) return;
	if (_folder == _browser.current)
	{
		if (!_browser.collection.empty()) { _browser.collection.clear(); _browser.selected.clear(); }	// back from a collection to the folder
		return;
	}
	_browser.collection.clear();
	_browser.back.push_back(_browser.current);
	if (_browser.back.size() > 64) _browser.back.erase(_browser.back.begin());
	_browser.forward.clear();
	_browser.current = _folder;
	_browser.selected.clear();
	_browser.revealInTree = true;
}

void ContentInternal::StartRename(BrowserState& _browser, const std::filesystem::path& _path)
{
	BrowserDialogs& _d = _browser.dialogs;
	_d.renameTarget = _path;
	std::snprintf(_d.renameBuffer, sizeof(_d.renameBuffer), "%s", (std::filesystem::is_directory(_path) ? _path.filename() : _path.stem()).string().c_str());
	_d.renameError.clear();
	_d.askRename = true;
	RefreshClassNames();
}

void ContentInternal::StartDelete(BrowserState& _browser, const std::vector<std::filesystem::path>& _paths)
{
	std::vector<std::filesystem::path>& _pending = _browser.dialogs.pendingDelete;
	_pending.clear();
	for (const std::filesystem::path& _path : Outermost(_paths))
		if (CanDelete(_path))
			for (const std::filesystem::path& _file : FilesToDelete(_path))	// a script brings its other half
				if (std::find(_pending.begin(), _pending.end(), _file) == _pending.end()) _pending.push_back(_file);
	if (_pending.empty()) return;
	_browser.dialogs.askDelete = true;
}

bool Krampus::ContentBrowserFocused()
{
	return state.focused;
}

void ContentInternal::SaveOpenBrowsers()
{
	if (state.loaded) SaveBrowsers(state.browsers);
}

void Krampus::DrawContentPanel(EditorContext& _context)
{
	UpdateContentIndex(_context);	// even when the window is hidden: the index and the repairs do not wait for it
	if (!state.loaded)
	{
		LoadBrowsers(state.browsers);
		state.loaded = true;
	}
	state.active = std::clamp(state.active, 0, static_cast<int>(state.browsers.size()) - 1);

	// ---- What the Assets menu asked (ContentMenu.cpp): done by the browser used last.
	{
		BrowserState& _browser = state.browsers[state.active];
		MenuRequests& _menu = g_menuRequests;
		if (_menu.createKind >= 0 && _menu.createKind < static_cast<int>(NewAssetKinds().size()))
		{
			CreateRequest& _create = _browser.dialogs.create;
			_create.kind = _menu.createKind;
			_create.folder = _browser.current;
			std::snprintf(_create.name, sizeof(_create.name), "%s", FreeName(_browser.current, NewAssetKinds()[_menu.createKind]).c_str());
			_create.error.clear();
			_create.ask = true;
		}
		if (_menu.newFolder)
		{
			_browser.selected = NewFolderIn(_browser.current);
				RecordCreated("New folder " + _browser.selected.filename().string(), { _browser.selected });
			ContentIndex().Refresh(_browser.selected);
		}
		if (_menu.newScript) _browser.dialogs.create.script = true;
		const std::vector<std::filesystem::path> _selection = Selection(_browser);
		if (_menu.rename && _selection.size() > 1) StartBatchRename(_browser, _selection);
		else if (_menu.rename && !_browser.selected.empty() && CanDelete(_browser.selected)) StartRename(_browser, _browser.selected);
		if (_menu.remove && !_selection.empty()) StartDelete(_browser, _selection);
		if (!_menu.openFolder.empty()) Navigate(_browser, _menu.openFolder);
		if (!_menu.selectFile.empty() && std::filesystem::exists(_menu.selectFile))
		{
			Navigate(_browser, _menu.selectFile.parent_path());
			_browser.selected = _menu.selectFile;
			ImGui::SetWindowFocus(_browser.WindowName().c_str());
		}
		_menu = MenuRequests();
	}

	// Files dropped from the Explorer (anywhere on the editor): copied into the folder shown, or into the folder tile they are dropped on.
	FileDrop::Drop _drop;
	const bool _dropped = FileDrop::Take(_drop);

	PumpReplace();	// a file picked for Replace with File
	state.focused = false;
	state.rects.assign(state.browsers.size(), ImRect());
	const size_t _count = state.browsers.size();
	for (size_t _i = 0; _i < state.browsers.size(); ++_i)
	{
		BrowserState& _browser = state.browsers[_i];
		_browser.dropFolder.clear();
		const ImVec2 _position = _dropped ? _drop.position : ImVec2();
		DrawBrowser(_context, _browser, static_cast<int>(_i), _dropped ? &_position : nullptr);
	}
	if (state.copyFrom >= 0)
	{
		const auto _from = std::find_if(state.browsers.begin(), state.browsers.end(), [](const BrowserState& _b) { return _b.id == state.copyFrom; });
		BrowserState _copy;
		_copy.id = NextId();
		if (_from != state.browsers.end())
		{
			_copy.current = _from->current;
			_copy.view = _from->view;
			_copy.tileSize = _from->tileSize;
			if (_from->drawer)	// Dock in Layout: the panel takes what the drawer showed
			{
				std::snprintf(_copy.filter, sizeof(_copy.filter), "%s", _from->filter);
				_copy.typeFilters = _from->typeFilters;
				_copy.sort = _from->sort;
				_copy.descending = _from->descending;
				_copy.selected = _from->selected;
				_copy.selection = _from->selection;
				_copy.collection = _from->collection;
			}
		}
		state.browsers.push_back(std::move(_copy));
		state.copyFrom = -1;
		SaveOpenBrowsers();
	}
	std::erase_if(state.browsers, [](const BrowserState& _browser) { return !_browser.open; });
	if (state.browsers.size() != _count)
	{
		state.active = 0;
		SaveOpenBrowsers();
	}

	// ---- Moves asked by a drop on a folder (tile, tree, path), from any browser.
	if (!g_moveSource.empty())
	{
		// The selection the dragged file was in moves with it.
		std::vector<std::pair<std::filesystem::path, std::filesystem::path>> _moved;
		const bool _group = std::find(g_dragSelection.begin(), g_dragSelection.end(), g_moveSource) != g_dragSelection.end();
		for (const std::filesystem::path& _source : Outermost(_group ? g_dragSelection : std::vector<std::filesystem::path>{ g_moveSource }))
		{
			if (_source.parent_path() == g_moveFolder || _source == g_moveFolder) continue;	// already there, or onto itself
			const std::filesystem::path _destination = g_moveFolder / _source.filename();
			const AssetReferences::Renames _renames = AssetReferences::NamesOf(_source, _destination);
			const std::string _error = MoveEntry(_source, g_moveFolder);
			if (!_error.empty())
			{
				LOG_ERROR(_error);
				continue;
			}
			FollowMove(_context, _renames, _source, _destination);
			_moved.emplace_back(_source, _destination);
			LOG_MSG("Moved " + _source.generic_string() + " to " + g_moveFolder.generic_string());
			ContentIndex().Refresh(_source);
			ContentIndex().Refresh(_destination);
			for (BrowserState& _browser : state.browsers)
			{
				if (_browser.selected == _source) _browser.selected = _destination;
				if (_browser.anchor == _source) _browser.anchor = _destination;
				std::replace(_browser.selection.begin(), _browser.selection.end(), _source, _destination);
			}
			ForgetPreview(_source);
		}
		RecordMoves(_moved.size() == 1 ? "Move " + _moved.front().first.filename().string() : "Move " + std::to_string(_moved.size()) + " items", _moved);
		g_moveSource.clear();
		g_dragSelection.clear();
	}

	// ---- Explorer files: into the browser under the mouse (its folder tile, or its folder), else the one used last.
	if (_dropped)
	{
		int _target = state.active;
		for (size_t _i = 0; _i < state.rects.size() && _i < state.browsers.size(); ++_i)
			if (state.rects[_i].Contains(_drop.position)) _target = static_cast<int>(_i);
		BrowserState& _browser = state.browsers[std::clamp(_target, 0, static_cast<int>(state.browsers.size()) - 1)];
		ImportInto(_browser, _drop.paths, _browser.dropFolder.empty() ? _browser.current : _browser.dropFolder);	// asks when a name is taken
	}

	DrawReferenceViewer(_context, state.browsers[std::clamp(state.active, 0, static_cast<int>(state.browsers.size()) - 1)]);

	if (state.undoFiles) UndoFiles(_context);
	if (state.redoFiles) RedoFiles(_context);
	state.undoFiles = state.redoFiles = false;

	const BrowserState& _active = state.browsers[std::clamp(state.active, 0, static_cast<int>(state.browsers.size()) - 1)];
	g_shownFolder = _active.current;
	g_selectedEntry = _active.selected;
}
