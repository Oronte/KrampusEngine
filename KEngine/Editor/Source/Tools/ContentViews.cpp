#include "EditorContext.h"
#include "EditorWidgets.h"
#include "EditorTheme.h"
#include "Shortcuts.h"
#include "EditorIcons.h"
#include "Core/ContentPath.h"
#include <imgui.h>
#include <imgui_internal.h>
#include <chrono>
#include <ctime>
#include "ContentSearch.h"
#include "EditorThumbnails.h"
#include "ContentBrowser.h"

using namespace Krampus;
using namespace Krampus::ContentInternal;

// What a Content browser shows: the sources (favorites, folder tree) on the left, the files of the folder as tiles, a list or columns.

namespace
{
	std::string Lower(std::string _text)
	{
		std::transform(_text.begin(), _text.end(), _text.begin(), [](unsigned char _c) { return static_cast<char>(std::tolower(_c)); });
		return _text;
	}

	const AssetType* TypeOf(const AssetRecord& _record)
	{
		return _record.folder ? &AssetTypes::Folder() : AssetTypes::OfExtension(_record.extension);
	}

	// The name shown: without the extension when the type says what the file is.
	std::string ShownName(const AssetRecord& _record, const AssetType* _type)
	{
		if (_record.folder || !_type) return _record.name;
		return std::filesystem::path(_record.name).stem().string();
	}

	bool IsInside(const std::filesystem::path& _folder, const std::filesystem::path& _path)
	{
		const std::string _a = AssetRegistry::Key(_folder) + "/", _b = AssetRegistry::Key(_path) + "/";
		return _b.starts_with(_a);
	}

	void AcceptMove(const std::filesystem::path& _folder)
	{
		if (!ImGui::BeginDragDropTarget()) return;
		if (const ImGuiPayload* _payload = ImGui::AcceptDragDropPayload(DRAG_CONTENT))
		{
			g_moveSource = std::filesystem::path(static_cast<const char*>(_payload->Data));
			g_moveFolder = _folder;
		}
		ImGui::EndDragDropTarget();
	}

	// The menu of several selected files: what can be done to all of them at once.
	void SelectionMenu(BrowserState& _browser, const std::vector<std::filesystem::path>& _selection)
	{
		ImGui::TextDisabled("%zu items selected", _selection.size());
		ImGui::Separator();
		if (ImGui::MenuItem("Copy Asset Names"))
		{
			std::string _names;
			for (const std::filesystem::path& _path : _selection) _names += ContentPath::AssetNameOf(_path) + "\n";
			ImGui::SetClipboardText(_names.c_str());
		}
		EditorUI::Tooltip("Copies the names scenes and code use for them, one per line.");
		AddToCollectionMenu(_selection);
		if (!_browser.collection.empty() && ImGui::MenuItem(_browser.collection == RECENT_COLLECTION ? "Remove from Recent" : "Remove from Collection"))
			RemoveFromCollection(_browser.collection, _selection);
		ImGui::Separator();
		if (ImGui::MenuItem("Rename...", Shortcuts::Text("Rename File").c_str())) StartBatchRename(_browser, _selection);
		EditorUI::Tooltip("Renames them together: find and replace, prefix, suffix, numbers, with a preview. The scenes and assets that name them follow.");
		if (ImGui::MenuItem("Delete", Shortcuts::Text("Delete File").c_str())) StartDelete(_browser, _selection);
		EditorUI::Tooltip("Sends them to the Recycle Bin, after a confirmation.");
	}

	void ItemMenu(EditorContext& _context, BrowserState& _browser, const AssetRecord& _record)
	{
		const std::filesystem::path _path = _record.path;
		if (const std::vector<std::filesystem::path> _selection = Selection(_browser); _selection.size() > 1 && IsSelected(_browser, _path))
		{
			SelectionMenu(_browser, _selection);
			return;
		}
		if (ImGui::MenuItem(_record.folder ? "Open Folder" : "Open"))
		{
			if (_record.folder) _browser.openFolder = _path;
			else OpenAsset(_context, _path);
		}
		EditorUI::Tooltip(_record.folder ? "Shows this folder." : "Opens the file in its editor (Windows opens the files the engine has no editor for).");
		if (ImGui::MenuItem("Show in Explorer")) ShowInExplorer(_path);
		EditorUI::Tooltip("Shows it in Windows Explorer.");
		if (ImGui::MenuItem("Copy Path")) ImGui::SetClipboardText(_path.generic_string().c_str());
		EditorUI::Tooltip("Copies its path from the project folder.");
		if (!_record.folder)
		{
			const std::string _name = ContentPath::AssetNameOf(_path);
			if (ImGui::MenuItem("Copy Asset Name")) ImGui::SetClipboardText(_name.c_str());
			EditorUI::Tooltip(("Copies the name scenes and code use for it: " + _name).c_str());
		}
		if (_record.folder)
		{
			FavoriteMenuItem(_path);
			DrawCreateMenu(_path, _browser.dialogs.create);
		}
		AddToCollectionMenu({ _path });
		if (!_browser.collection.empty())
		{
			if (ImGui::MenuItem(_browser.collection == RECENT_COLLECTION ? "Remove from Recent" : "Remove from Collection")) RemoveFromCollection(_browser.collection, { _path });
			EditorUI::Tooltip("Takes it out of the list. The file stays where it is.");
			if (ImGui::MenuItem("Show in Folder")) { _browser.openFolder = _record.parent; _browser.collection.clear(); }
			EditorUI::Tooltip("Shows the folder it is in.");
		}
		if (!_record.folder)
		{
			if (ImGui::MenuItem("References...")) ShowReferences(_path);
			EditorUI::Tooltip("Which scenes, assets, scripts and settings name it, and what it names.");
		}
		if (!_record.folder && CanDelete(_path))
		{
			if (ImGui::MenuItem("Reload from Disk")) ReloadFromDisk(_path);
			EditorUI::Tooltip("Reads the file again: the scene and the previews show what is on the disk now (changed by another program).");
			if (ImGui::MenuItem("Replace with File...")) StartReplace(_context, _path);
			EditorUI::Tooltip("Picks a file of the same type that takes its place, under the same name: what names it keeps working. Undo brings the old one back.");
		}
		ImGui::Separator();
		if (ImGui::MenuItem("Rename", Shortcuts::Text("Rename File").c_str(), false, CanDelete(_path))) StartRename(_browser, _path);
		EditorUI::Tooltip("Renames it; the scenes and assets that name it follow.");
		if (ImGui::MenuItem("Delete", Shortcuts::Text("Delete File").c_str(), false, CanDelete(_path))) StartDelete(_browser, { _path });
		EditorUI::Tooltip("Sends it to the Recycle Bin, after a confirmation.");
	}

	// What every view does with its item (the last ImGui item): drag, drop on a folder, select, open, tooltip, menu.
	void ItemBehavior(EditorContext& _context, BrowserState& _browser, const AssetRecord& _record, const AssetType* _type)
	{
		const std::filesystem::path _path = _record.path;
		if (CanDelete(_path) && ImGui::BeginDragDropSource())
		{
			ImGui::SetDragDropPayload(DRAG_CONTENT, _record.path.c_str(), _record.path.size() + 1);	// one path: what the viewport and the pickers read
			g_dragSelection = IsSelected(_browser, _path) ? Selection(_browser) : std::vector<std::filesystem::path>{ _path };
			if (g_dragSelection.size() > 1) ImGui::Text("%zu items", g_dragSelection.size());
			else
			{
				if (_type) ImGui::TextColored(EditorTheme::Get(_type->color), "%s", _type->label.c_str());
				ImGui::TextUnformatted(_record.name.c_str());
			}
			ImGui::EndDragDropSource();
		}
		if (_record.folder) AcceptMove(_path);

		// A plain press on a file of a group keeps the group (it may be dragged); a release without a drag selects the file alone.
		const ImGuiIO& _io = ImGui::GetIO();
		const bool _inGroup = !_io.KeyCtrl && !_io.KeyShift && IsSelected(_browser, _path) && Selection(_browser).size() > 1;
		if (ImGui::IsItemClicked(ImGuiMouseButton_Left) && !_inGroup) ClickSelect(_browser, _path, false);
		if (_inGroup && ImGui::IsItemDeactivated() && _io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Left] < _io.MouseDragThreshold * _io.MouseDragThreshold)
			ClickSelect(_browser, _path, false);
		if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) ClickSelect(_browser, _path, true);
		if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
		{
			if (_record.folder) _browser.openFolder = _path;
			else OpenAsset(_context, _path);
		}
		if (ImGui::BeginItemTooltip())
		{
			ImGui::TextUnformatted(_record.name.c_str());
			if (_type) ImGui::TextColored(EditorTheme::Get(_type->color), "%s", _type->label.c_str());
			else ImGui::TextDisabled("File");
			if (!_record.folder) ImGui::TextDisabled("%s, modified %s", FileSizeText(_record.size).c_str(), DateText(_record.modified).c_str());
			ImGui::TextDisabled("%s", _record.path.c_str());
			ImGui::EndTooltip();
		}
		if (ImGui::BeginPopupContextItem("##itemMenu"))
		{
			ItemMenu(_context, _browser, _record);
			ImGui::EndPopup();
		}
	}

	void DrawGrid(EditorContext& _context, BrowserState& _browser, const std::vector<const AssetRecord*>& _items, const ImVec2* _drop)
	{
		const float _tile = _browser.tileSize;
		const float _labelHeight = ImGui::GetTextLineHeight() * 2.f + 4.f;
		const float _padding = 8.f;
		const int _columns = std::max(1, static_cast<int>((ImGui::GetContentRegionAvail().x + _padding) / (_tile + _padding)));
		const int _rows = (static_cast<int>(_items.size()) + _columns - 1) / _columns;
		const ImU32 _textColor = ImGui::GetColorU32(ImGuiCol_Text);

		ImGuiListClipper _clipper;	// only the rows in view are drawn (thousands of files stay fast)
		_clipper.Begin(_rows, _tile + _labelHeight + ImGui::GetStyle().ItemSpacing.y);
		while (_clipper.Step())
			for (int _row = _clipper.DisplayStart; _row < _clipper.DisplayEnd; ++_row)
				for (int _column = 0; _column < _columns; ++_column)
				{
					const size_t _index = static_cast<size_t>(_row * _columns + _column);
					if (_index >= _items.size()) break;
					const AssetRecord& _record = *_items[_index];
					const AssetType* _type = TypeOf(_record);
					if (_column > 0) ImGui::SameLine(0.f, _padding);

					ImGui::PushID(_record.path.c_str());
					const ImVec2 _min = ImGui::GetCursorScreenPos();
					ImGui::InvisibleButton("##tile", ImVec2(_tile, _tile + _labelHeight));
					const bool _hovered = ImGui::IsItemHovered();
					const bool _selected = IsSelected(_browser, _record.path);
					const ImVec2 _max(_min.x + _tile, _min.y + _tile + _labelHeight);
					if (_drop && _record.folder && ImRect(_min, _max).Contains(*_drop)) _browser.dropFolder = _record.path;
					ItemBehavior(_context, _browser, _record, _type);

					// Short fades (Settings > Editor > Animations): the hover and the selection come and go, never in the way of a click.
					ImDrawList* _draw = ImGui::GetWindowDrawList();
					const float _hover = EditorUI::Fade(ImGui::GetID("##hover"), _hovered && !_selected, 0.10f);
					const float _select = EditorUI::Fade(ImGui::GetID("##select"), _selected, 0.12f, _selected);
					if (_hover > 0.f) _draw->AddRectFilled(_min, _max, ImGui::GetColorU32(ImGuiCol_HeaderHovered, _hover), 6.f);
					if (_select > 0.f)
					{
						_draw->AddRectFilled(_min, _max, ImGui::GetColorU32(ImGuiCol_Header, _select), 6.f);
						_draw->AddRect(_min, _max, ImGui::GetColorU32(ImGuiCol_HeaderActive, _select), 6.f, 0, 1.5f);
					}

					const float _inset = 6.f;
					const ImVec2 _iconMin(_min.x + _inset, _min.y + _inset), _iconMax(_max.x - _inset, _min.y + _tile - _inset + 2.f);
					DrawIcon(_draw, _iconMin, _iconMax, _record.path, _type, _hovered);
					if (_type && _type->id == "Texture")	// a picture that just loaded fades in
					{
						const bool _loaded = !IsThumbnailPending(_record.path);
						const float _appear = EditorUI::Fade(ImGui::GetID("##appear"), _loaded, 0.15f, _loaded);
						if (_appear < 1.f) _draw->AddRectFilled(_iconMin, _iconMax, ImGui::GetColorU32(ImGuiCol_ChildBg, 1.f - _appear), 4.f);
					}
					if (const float _flash = FlashOf(_record.path); _flash > 0.f)	// just created, moved, renamed or imported here
					{
						_draw->AddRectFilled(_min, _max, ImGui::GetColorU32(ImGuiCol_HeaderActive, 0.35f * _flash), 6.f);
						_draw->AddRect(_min, _max, ImGui::GetColorU32(ImGuiCol_HeaderActive, _flash), 6.f, 0, 2.f);
					}
					if (_type && !_record.folder)	// the color of its type under the picture: the kind of file at a glance
						_draw->AddRectFilled(ImVec2(_min.x + _inset, _min.y + _tile - 1.f), ImVec2(_max.x - _inset, _min.y + _tile + 1.f), EditorTheme::GetU32(_type->color), 1.f);

					// The name under the icon, up to two lines.
					const std::string _shown = ShownName(_record, _type);
					const ImVec2 _textMin(_min.x + 3.f, _min.y + _tile + 3.f);
					_draw->PushClipRect(_textMin, ImVec2(_max.x - 3.f, _max.y), true);
					const ImVec2 _textSize = ImGui::CalcTextSize(_shown.c_str(), nullptr, false, _tile - 6.f);
					_draw->AddText(ImGui::GetFont(), ImGui::GetFontSize(), ImVec2(_textMin.x + std::max(0.f, (_tile - 6.f - _textSize.x) * 0.5f), _textMin.y),
						_textColor, _shown.c_str(), nullptr, _tile - 6.f);
					_draw->PopClipRect();
					ImGui::PopID();
				}
	}

	// One row: the selectable over the whole width, then the icon and the name drawn on it.
	void DrawRow(EditorContext& _context, BrowserState& _browser, const AssetRecord& _record, const ImVec2* _drop, const bool& _spanColumns)
	{
		const AssetType* _type = TypeOf(_record);
		const float _height = ImGui::GetTextLineHeight();
		const bool _selected = IsSelected(_browser, _record.path);
		ImGui::PushID(_record.path.c_str());
		const ImVec2 _start = ImGui::GetCursorScreenPos();
		ImGui::Selectable("##row", _selected, ImGuiSelectableFlags_AllowDoubleClick | (_spanColumns ? ImGuiSelectableFlags_SpanAllColumns : 0), ImVec2(0.f, _height));
		if (_drop && _record.folder && ImGui::IsMouseHoveringRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), false)) _browser.dropFolder = _record.path;
		const bool _hovered = ImGui::IsItemHovered();
		ItemBehavior(_context, _browser, _record, _type);

		ImDrawList* _draw = ImGui::GetWindowDrawList();
		if (const float _flash = FlashOf(_record.path); _flash > 0.f)
			_draw->AddRectFilled(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), ImGui::GetColorU32(ImGuiCol_HeaderActive, 0.4f * _flash), 3.f);
		DrawIcon(_draw, _start, ImVec2(_start.x + _height, _start.y + _height), _record.path, _type, _hovered);
		_draw->AddText(ImVec2(_start.x + _height + 6.f, _start.y), ImGui::GetColorU32(ImGuiCol_Text), ShownName(_record, _type).c_str());
		ImGui::PopID();
	}

	void DrawList(EditorContext& _context, BrowserState& _browser, const std::vector<const AssetRecord*>& _items, const ImVec2* _drop)
	{
		ImGuiListClipper _clipper;
		_clipper.Begin(static_cast<int>(_items.size()));
		while (_clipper.Step())
			for (int _i = _clipper.DisplayStart; _i < _clipper.DisplayEnd; ++_i)
				DrawRow(_context, _browser, *_items[_i], _drop, false);
	}

	void DrawDetails(EditorContext& _context, BrowserState& _browser, const std::vector<const AssetRecord*>& _items, const ImVec2* _drop)
	{
		const ImGuiTableFlags _flags = ImGuiTableFlags_Sortable | ImGuiTableFlags_Resizable | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV
			| ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp;
		if (!ImGui::BeginTable("##details", 5, _flags)) return;
		ImGui::TableSetupScrollFreeze(0, 1);
		const auto _sortFlag = [&_browser](const ContentSort& _sort)
		{
			return _browser.sort == _sort ? (ImGuiTableColumnFlags_DefaultSort | (_browser.descending ? ImGuiTableColumnFlags_PreferSortDescending : ImGuiTableColumnFlags_PreferSortAscending)) : 0;
		};
		ImGui::TableSetupColumn("Name", _sortFlag(ContentSort::Name), 3.f, static_cast<ImGuiID>(ContentSort::Name));
		ImGui::TableSetupColumn("Type", _sortFlag(ContentSort::Type), 1.4f, static_cast<ImGuiID>(ContentSort::Type));
		ImGui::TableSetupColumn("Size", _sortFlag(ContentSort::Size), 1.f, static_cast<ImGuiID>(ContentSort::Size));
		ImGui::TableSetupColumn("Modified", _sortFlag(ContentSort::Modified), 1.6f, static_cast<ImGuiID>(ContentSort::Modified));
		ImGui::TableSetupColumn("Folder", ImGuiTableColumnFlags_NoSort, 1.6f, 100);	// where a search result is
		ImGui::TableHeadersRow();
		if (ImGuiTableSortSpecs* _specs = ImGui::TableGetSortSpecs(); _specs && _specs->SpecsDirty && _specs->SpecsCount > 0)
		{
			_browser.sort = static_cast<ContentSort>(_specs->Specs[0].ColumnUserID);
			_browser.descending = _specs->Specs[0].SortDirection == ImGuiSortDirection_Descending;
			_specs->SpecsDirty = false;
		}

		ImGuiListClipper _clipper;
		_clipper.Begin(static_cast<int>(_items.size()));
		while (_clipper.Step())
			for (int _i = _clipper.DisplayStart; _i < _clipper.DisplayEnd; ++_i)
			{
				const AssetRecord& _record = *_items[_i];
				const AssetType* _type = TypeOf(_record);
				ImGui::TableNextRow();
				ImGui::TableNextColumn();
				DrawRow(_context, _browser, _record, _drop, true);
				ImGui::TableNextColumn();
				if (_type) ImGui::TextColored(EditorTheme::Get(_type->color), "%s", _type->label.c_str());
				else ImGui::TextDisabled("File");
				ImGui::TableNextColumn();
				if (!_record.folder) ImGui::TextUnformatted(FileSizeText(_record.size).c_str());
				ImGui::TableNextColumn();
				ImGui::TextDisabled("%s", DateText(_record.modified).c_str());
				ImGui::TableNextColumn();
				ImGui::TextDisabled("%s", _record.parent.c_str());
			}
		ImGui::EndTable();
	}

	void DrawFolderTree(BrowserState& _browser, const std::filesystem::path& _path, const bool& _isRoot)
	{
		ImGuiTreeNodeFlags _flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_OpenOnDoubleClick | ImGuiTreeNodeFlags_SpanAvailWidth;
		if (_isRoot) _flags |= ImGuiTreeNodeFlags_DefaultOpen;
		std::vector<std::filesystem::path> _folders;
		for (const AssetRecord* _record : ContentIndex().ChildrenOf(_path))
			if (_record->folder && !IsInternalPath(_record->name)) _folders.push_back(_record->path);	// _internal: engine and editor files
		if (_folders.empty()) _flags |= ImGuiTreeNodeFlags_Leaf;
		if (_path == _browser.current) _flags |= ImGuiTreeNodeFlags_Selected;
		if (_browser.revealInTree && _path != _browser.current && IsInside(_path, _browser.current)) ImGui::SetNextItemOpen(true);	// the folder shown is visible in the tree

		const std::string _label = Icons::Label(Icons::Folder, _isRoot ? "Content" : _path.filename().string());
		const bool _open = ImGui::TreeNodeEx(_path.generic_string().c_str(), _flags, "%s", _label.c_str());
		if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) _browser.openFolder = _path;
		AcceptMove(_path);
		if (ImGui::BeginPopupContextItem("##treeMenu"))
		{
			FavoriteMenuItem(_path);
			DrawCreateMenu(_path, _browser.dialogs.create);
			if (ImGui::MenuItem("Show in Explorer")) ShowInExplorer(_path);
			EditorUI::Tooltip("Shows this folder in Windows Explorer.");
			ImGui::EndPopup();
		}
		if (!_open) return;
		for (const std::filesystem::path& _folder : _folders) DrawFolderTree(_browser, _folder, false);
		ImGui::TreePop();
	}
}

std::string ContentInternal::DateText(const std::int64_t _modified)
{
	if (_modified == 0) return "";
	using namespace std::chrono;
	const auto _system = clock_cast<system_clock>(file_clock::time_point(file_clock::duration(_modified)));
	const std::time_t _time = system_clock::to_time_t(time_point_cast<system_clock::duration>(_system));
	std::tm _local = { };
	localtime_s(&_local, &_time);
	char _buffer[32];
	std::strftime(_buffer, sizeof(_buffer), "%Y-%m-%d %H:%M", &_local);
	return _buffer;
}

void ContentInternal::DrawCreateItems(const std::filesystem::path& _folder, CreateRequest& _request)
{
	// The categories in the order of the types (Common first), each kind once under its own.
	const std::vector<NewAsset>& _kinds = NewAssetKinds();
	std::vector<std::string> _categories;
	for (const NewAsset& _kind : _kinds)
		if (std::find(_categories.begin(), _categories.end(), _kind.category) == _categories.end()) _categories.push_back(_kind.category);
	for (const std::string& _category : _categories)
	{
		ImGui::SeparatorText(_category.c_str());
		for (int _i = 0; _i < static_cast<int>(_kinds.size()); ++_i)
		{
			if (_kinds[_i].category != _category) continue;
			if (ImGui::MenuItem(_kinds[_i].label.c_str()))
			{
				_request.kind = _i;
				_request.folder = _folder;
				std::snprintf(_request.name, sizeof(_request.name), "%s", FreeName(_folder, _kinds[_i]).c_str());
				_request.error.clear();
				_request.ask = true;
			}
			EditorUI::Tooltip(_kinds[_i].tooltip.c_str());
		}
	}
	ImGui::SeparatorText("Code");
	if (ImGui::MenuItem("C++ Script...")) _request.script = true;
	EditorUI::Tooltip("A class of the game (actor, component, widget) in Content/Scripts, compiled with the game.");
}

void ContentInternal::DrawCreateMenu(const std::filesystem::path& _folder, CreateRequest& _request)
{
	if (!ImGui::BeginMenu("Create")) return;
	DrawCreateItems(_folder, _request);
	ImGui::EndMenu();
}

std::vector<const AssetRecord*> ContentInternal::ItemsOf(const BrowserState& _browser)
{
	// The same list as last frame while nothing it depends on changed (the index's version covers every file change).
	std::string _cacheKey = AssetRegistry::Key(_browser.current) + '|' + _browser.filter + '|' + std::to_string(static_cast<int>(_browser.sort))
		+ (_browser.descending ? "d" : "a") + (_browser.searchSubfolders ? "s" : "") + '|';
	for (const std::string& _type : _browser.typeFilters) _cacheKey += _type + ',';
	_cacheKey += '|' + _browser.collection + '|' + std::to_string(CollectionsVersion());
	if (_browser.cache.version == ContentIndex().Version() && _browser.cache.key == _cacheKey) return _browser.cache.items;

	ContentQuery _query;
	_query.Parse(_browser.filter);
	const bool _searching = _browser.IsSearching();
	std::vector<const AssetRecord*> _candidates;
	if (std::vector<std::string> _paths; !_browser.collection.empty() && CollectionItems(_browser.collection, _paths))
	{
		for (const std::string& _path : _paths)
			if (const AssetRecord* _record = ContentIndex().Find(_path)) _candidates.push_back(_record);	// a deleted file is not shown (it stays listed)
	}
	else _candidates = _searching && _browser.searchSubfolders ? ContentIndex().DescendantsOf(_browser.current) : ContentIndex().ChildrenOf(_browser.current);

	std::vector<const AssetRecord*> _items;
	for (const AssetRecord* _record : _candidates)
	{
		if (IsInternalPath(_record->path)) continue;	// the engine and editor files are not shown
		const AssetType* _type = TypeOf(*_record);
		if (!_browser.typeFilters.empty()
			&& (_record->folder || !_type || std::find(_browser.typeFilters.begin(), _browser.typeFilters.end(), _type->id) == _browser.typeFilters.end())) continue;
		if (!_query.Empty() && !_query.Matches(*_record, _type ? std::string_view(_type->id) : std::string_view(), _type ? std::string_view(_type->label) : std::string_view())) continue;
		_items.push_back(_record);
	}
	const auto _key = [&_browser](const AssetRecord* _a, const AssetRecord* _b) -> int	// <0, 0, >0
	{
		switch (_browser.sort)
		{
		case ContentSort::Type:
		{
			const AssetType* _ta = TypeOf(*_a);
			const AssetType* _tb = TypeOf(*_b);
			return (_ta ? _ta->label : _a->extension).compare(_tb ? _tb->label : _b->extension);
		}
		case ContentSort::Size:		return _a->size < _b->size ? -1 : (_a->size > _b->size ? 1 : 0);
		case ContentSort::Modified:	return _a->modified < _b->modified ? -1 : (_a->modified > _b->modified ? 1 : 0);
		default:					return 0;
		}
	};
	if (_browser.collection != RECENT_COLLECTION || _browser.sort != ContentSort::Name)	// the recent files stay in the order they were opened
	std::stable_sort(_items.begin(), _items.end(), [&](const AssetRecord* _a, const AssetRecord* _b)
	{
		if (_a->folder != _b->folder) return _a->folder;	// folders first, whatever the order
		int _order = _key(_a, _b);
		if (_order == 0) _order = _a->lowerName.compare(_b->lowerName);
		return _browser.descending ? _order > 0 : _order < 0;
	});
	_browser.cache = { ContentIndex().Version(), std::move(_cacheKey), _items };
	return _items;
}

void ContentInternal::DrawFilters(BrowserState& _browser)
{
	// One check box per type, by category; a filter shows only its types (several: any of them).
	std::vector<std::string> _categories;
	for (const AssetType& _type : AssetTypes::All())
		if (_type.id != "Folder" && std::find(_categories.begin(), _categories.end(), _type.category) == _categories.end()) _categories.push_back(_type.category);
	for (const std::string& _category : _categories)
	{
		ImGui::SeparatorText(_category.c_str());
		for (const AssetType& _type : AssetTypes::All())
		{
			if (_type.id == "Folder" || _type.category != _category) continue;
			const auto _found = std::find(_browser.typeFilters.begin(), _browser.typeFilters.end(), _type.id);
			bool _on = _found != _browser.typeFilters.end();
			ImGui::PushStyleColor(ImGuiCol_CheckMark, EditorTheme::Get(_type.color));
			if (ImGui::Checkbox(_type.label.c_str(), &_on))
			{
				if (_on) _browser.typeFilters.push_back(_type.id);
				else _browser.typeFilters.erase(_found);
			}
			ImGui::PopStyleColor();
			EditorUI::Tooltip(("Shows only the " + _type.label + " files (with the other types checked). Search: type:" + _type.id).c_str());
		}
	}
	ImGui::Separator();
	ImGui::Checkbox("Search in subfolders", &_browser.searchSubfolders);
	EditorUI::Tooltip("A search or a filter also looks in every folder under the one shown. Off: this folder only.");
	ImGui::BeginDisabled(_browser.typeFilters.empty());
	if (ImGui::MenuItem("Clear Filters")) _browser.typeFilters.clear();
	ImGui::EndDisabled();
	EditorUI::Tooltip("Shows every type again.");
}

void ContentInternal::DrawFilterTags(BrowserState& _browser)
{
	std::string _removed;
	for (const std::string& _id : _browser.typeFilters)
	{
		const AssetType* _type = AssetTypes::Find(_id);
		if (!_type) continue;	// a plugin's type that is gone
		ImGui::SameLine(0.f, 4.f);
		ImGui::PushID(_id.c_str());
		const ImVec4 _color = EditorTheme::Get(_type->color);
		ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(_color.x, _color.y, _color.z, 0.25f));
		ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(_color.x, _color.y, _color.z, 0.45f));
		ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, ImGui::GetFrameHeight() * 0.5f);
		if (ImGui::SmallButton((_type->label + "  " + Icons::Get(Icons::Clear, "x")).c_str())) _removed = _id;
		ImGui::PopStyleVar();
		ImGui::PopStyleColor(2);
		EditorUI::Tooltip("Filter: only this type is shown. Click to remove the filter.");
		ImGui::PopID();
	}
	if (!_removed.empty()) std::erase(_browser.typeFilters, _removed);
}

void ContentInternal::DrawSources(EditorContext&, BrowserState& _browser)
{
	std::filesystem::path _favorite = _browser.current;
	DrawFavorites(_favorite);
	if (_favorite != _browser.current) _browser.openFolder = _favorite;
	DrawCollections(_browser);
	ImGui::SeparatorText("Folders");
	DrawFolderTree(_browser, CONTENT_DIRECTORY, true);
	_browser.revealInTree = false;
}

void ContentInternal::DrawItems(EditorContext& _context, BrowserState& _browser, const ImVec2* _dropPosition)
{
	const std::vector<const AssetRecord*> _items = ItemsOf(_browser);
	switch (_browser.view)
	{
	case ContentView::Grid:		DrawGrid(_context, _browser, _items, _dropPosition); break;
	case ContentView::List:		DrawList(_context, _browser, _items, _dropPosition); break;
	case ContentView::Details:	DrawDetails(_context, _browser, _items, _dropPosition); break;
	}

	if (_items.empty())
	{
		if (!ContentIndex().IsReady()) ImGui::TextDisabled("Reading Content...");
		else if (!_browser.collection.empty()) ImGui::TextDisabled(_browser.collection == RECENT_COLLECTION ? "No file opened yet." : "This collection is empty. Drop files on its name, or right click a file > Add to Collection.");
		else ImGui::TextDisabled(!_browser.IsSearching() ? "This folder is empty. Right click to create a file, or drop files from the Explorer." : "Nothing here matches the search and the filters");
	}

	// Ctrl + mouse wheel: the size of the tiles (the grid only has sizes).
	if (_browser.view == ContentView::Grid && ImGui::IsWindowHovered() && ImGui::GetIO().KeyCtrl && ImGui::GetIO().MouseWheel != 0.f)
	{
		_browser.tileSize = std::clamp(_browser.tileSize + ImGui::GetIO().MouseWheel * 8.f, 56.f, 192.f);
		ImGui::SetScrollY(ImGui::GetScrollY());	// the wheel resized: it does not scroll too
	}

	// Click on the empty area: nothing selected. Right click: the folder's menu.
	if (ImGui::IsWindowHovered() && !ImGui::IsAnyItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ImGui::GetIO().KeyCtrl)
	{
		_browser.selected.clear();
		_browser.selection.clear();
	}
	if (_browser.collection.empty() && ImGui::BeginPopupContextWindow("##folderMenu", ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems))
	{
		DrawCreateMenu(_browser.current, _browser.dialogs.create);
		if (ImGui::MenuItem("New Folder"))
		{
			_browser.selected = NewFolderIn(_browser.current);
			ContentIndex().Refresh(_browser.selected);
			RecordCreated("New folder " + _browser.selected.filename().string(), { _browser.selected });
		}
		EditorUI::Tooltip("A folder in the folder shown.");
		if (ImGui::MenuItem("Show in Explorer")) ShowInExplorer(_browser.current);
		EditorUI::Tooltip("Shows the folder in Windows Explorer.");
		FavoriteMenuItem(_browser.current);
		ImGui::EndPopup();
	}
}
