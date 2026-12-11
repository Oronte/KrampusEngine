#include "EditorContext.h"
#include "EditorWidgets.h"
#include "EditorIcons.h"
#include "Core/ContentPath.h"
#include <imgui.h>
#include <fstream>
#include <sstream>
#include "ContentOrganize.h"
#include "ContentBrowser.h"

using namespace Krampus;
using namespace Krampus::ContentInternal;

// How a browser organizes files without moving them: the selection (one or many), the collections (shared lists of assets,
// Settings/ContentBrowser/Collections.cfg), the files opened lately (personal, Settings/Editor/ContentRecent.txt) and the batch rename.

namespace
{
	const std::filesystem::path	COLLECTIONS_FILE	= "Settings/ContentBrowser/Collections.cfg";
	const std::filesystem::path	RECENT_FILE			= EDITOR_DATA_DIRECTORY / "ContentRecent.txt";
	constexpr std::size_t		RECENT_COUNT		= 30;

	struct CollectionsState
	{
		std::vector<Collection>		collections;
		std::vector<std::string>	recent;			// the most recent first
		bool						loaded		= false;
		std::uint64_t				version		= 1;	// the lists shown are rebuilt when it changes
		char						newName[64]	= "";
		std::string					renaming;		// the collection whose name is being typed
		std::string					error;
	} state;

	std::string ReadText(const std::filesystem::path& _path)
	{
		std::ifstream _file(_path, std::ios::binary);
		std::ostringstream _text;
		_text << _file.rdbuf();
		return _text.str();
	}

	void Load()
	{
		if (state.loaded) return;
		state.loaded = true;
		state.collections = DecodeCollections(ReadText(COLLECTIONS_FILE));
		std::istringstream _recent(ReadText(RECENT_FILE));
		for (std::string _line; std::getline(_recent, _line);)
		{
			if (!_line.empty() && _line.back() == '\r') _line.pop_back();
			if (!_line.empty()) state.recent.push_back(_line);
		}
	}

	void SaveCollections()
	{
		++state.version;
		std::error_code _error;
		std::filesystem::create_directories(COLLECTIONS_FILE.parent_path(), _error);
		std::ofstream(COLLECTIONS_FILE, std::ios::binary | std::ios::trunc) << EncodeCollections(state.collections);
	}

	void SaveRecent()
	{
		++state.version;
		std::error_code _error;
		std::filesystem::create_directories(RECENT_FILE.parent_path(), _error);
		std::ofstream _file(RECENT_FILE, std::ios::binary | std::ios::trunc);
		for (const std::string& _item : state.recent) _file << _item << "\n";
	}

	Collection* Find(const std::string& _name)
	{
		for (Collection& _collection : state.collections)
			if (_collection.name == _name) return &_collection;
		return nullptr;
	}

	void AddTo(Collection& _collection, const std::vector<std::filesystem::path>& _paths)
	{
		for (const std::filesystem::path& _path : _paths)
		{
			const std::string _key = AssetRegistry::Key(_path);
			if (std::find(_collection.items.begin(), _collection.items.end(), _key) == _collection.items.end()) _collection.items.push_back(_key);
		}
		SaveCollections();
	}

	std::string FreeCollectionName()
	{
		for (int _i = 1;; ++_i)
		{
			const std::string _name = _i == 1 ? "New Collection" : "New Collection " + std::to_string(_i);
			if (!Find(_name)) return _name;
		}
	}

	// The paths a drag brings: the selection of the browser it started in, or the one file.
	std::vector<std::filesystem::path> Dropped(const ImGuiPayload& _payload)
	{
		const std::filesystem::path _path(static_cast<const char*>(_payload.Data));
		if (std::find(g_dragSelection.begin(), g_dragSelection.end(), _path) != g_dragSelection.end()) return g_dragSelection;
		return { _path };
	}

	// A name typed in place (new collection, rename). True when Enter or OK gave a valid name.
	bool NamePopup(const char* _id, const char* _hint)
	{
		bool _done = false;
		if (!ImGui::BeginPopup(_id)) return false;
		if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
		const bool _enter = ImGui::InputTextWithHint("##name", _hint, state.newName, sizeof(state.newName), ImGuiInputTextFlags_EnterReturnsTrue);
		EditorUI::Tooltip("The name of the collection. Enter confirms, Escape cancels.");
		if (!state.error.empty()) EditorUI::Status(NotifyType::Error, "%s", state.error.c_str());
		if (_enter || ImGui::Button("OK"))
		{
			const std::string _name = state.newName;
			if (_name.empty() || _name.find_first_of("\r\n") != std::string::npos) state.error = "Type a name.";
			else if (Find(_name) && _name != state.renaming) state.error = "A collection already has this name.";
			else _done = true;
			if (_done) ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
		return _done;
	}
}

// ---- Selection

std::vector<std::filesystem::path> ContentInternal::Selection(const BrowserState& _browser)
{
	if (_browser.selected.empty()) return { };
	if (std::find(_browser.selection.begin(), _browser.selection.end(), _browser.selected) == _browser.selection.end()) return { _browser.selected };	// set by a single click elsewhere
	return _browser.selection;
}

bool ContentInternal::IsSelected(const BrowserState& _browser, const std::filesystem::path& _path)
{
	if (_browser.selected.empty()) return false;
	if (_path == _browser.selected) return true;
	return std::find(_browser.selection.begin(), _browser.selection.end(), _browser.selected) != _browser.selection.end()
		&& std::find(_browser.selection.begin(), _browser.selection.end(), _path) != _browser.selection.end();
}

void ContentInternal::ClickSelect(BrowserState& _browser, const std::filesystem::path& _path, const bool& _rightClick)
{
	const ImGuiIO& _io = ImGui::GetIO();
	if (_rightClick)	// the menu acts on the selection when the file is in it, else on this file alone
	{
		if (!IsSelected(_browser, _path)) { _browser.selection = { _path }; _browser.selected = _browser.anchor = _path; }
		return;
	}
	if (_io.KeyShift && !_browser.anchor.empty())
	{
		const std::vector<const AssetRecord*> _items = ItemsOf(_browser);
		const auto _at = [&_items](const std::filesystem::path& _p)
		{
			return std::find_if(_items.begin(), _items.end(), [&_p](const AssetRecord* _r) { return std::filesystem::path(_r->path) == _p; });
		};
		auto _from = _at(_browser.anchor), _to = _at(_path);
		if (_from != _items.end() && _to != _items.end())
		{
			if (_from > _to) std::swap(_from, _to);
			if (!_io.KeyCtrl) _browser.selection.clear();
			else _browser.selection = Selection(_browser);
			for (auto _it = _from; _it <= _to; ++_it)
				if (std::find(_browser.selection.begin(), _browser.selection.end(), std::filesystem::path((*_it)->path)) == _browser.selection.end())
					_browser.selection.emplace_back((*_it)->path);
			_browser.selected = _path;
			return;
		}
	}
	if (_io.KeyCtrl)
	{
		_browser.selection = Selection(_browser);
		if (const auto _found = std::find(_browser.selection.begin(), _browser.selection.end(), _path); _found != _browser.selection.end())
		{
			_browser.selection.erase(_found);
			_browser.selected = _browser.selection.empty() ? std::filesystem::path() : _browser.selection.back();
		}
		else
		{
			_browser.selection.push_back(_path);
			_browser.selected = _path;
		}
		_browser.anchor = _path;
		return;
	}
	_browser.selection = { _path };
	_browser.selected = _browser.anchor = _path;
}

void ContentInternal::SelectAll(BrowserState& _browser)
{
	_browser.selection.clear();
	for (const AssetRecord* _record : ItemsOf(_browser)) _browser.selection.emplace_back(_record->path);
	_browser.selected = _browser.anchor = _browser.selection.empty() ? std::filesystem::path() : _browser.selection.front();
}

std::vector<std::filesystem::path> ContentInternal::Outermost(std::vector<std::filesystem::path> _paths)
{
	// A file inside a selected folder goes with the folder: moving or deleting it alone after would fail.
	std::erase_if(_paths, [&_paths](const std::filesystem::path& _path)
	{
		const std::string _key = AssetRegistry::Key(_path) + "/";
		return std::any_of(_paths.begin(), _paths.end(), [&_key](const std::filesystem::path& _other) { return _key.starts_with(AssetRegistry::Key(_other) + "/") && _key != AssetRegistry::Key(_other) + "/"; });
	});
	return _paths;
}

// ---- Collections and recent files

bool ContentInternal::CollectionItems(const std::string& _name, std::vector<std::string>& _out)
{
	Load();
	if (_name == RECENT_COLLECTION) { _out = state.recent; return true; }
	if (const Collection* _collection = Find(_name)) { _out = _collection->items; return true; }
	return false;
}

std::uint64_t ContentInternal::CollectionsVersion()
{
	return state.version;
}

void ContentInternal::NoteRecent(const std::filesystem::path& _file)
{
	Load();
	std::error_code _error;
	const std::filesystem::path _relative = _file.is_absolute() ? std::filesystem::relative(_file, std::filesystem::current_path(), _error) : _file;
	const std::string _key = AssetRegistry::Key(_relative);
	if (_error || !_key.starts_with(CONTENT_DIRECTORY.generic_string() + "/")) return;	// an engine file: not a project asset
	std::erase(state.recent, _key);
	state.recent.insert(state.recent.begin(), _key);
	if (state.recent.size() > RECENT_COUNT) state.recent.resize(RECENT_COUNT);
	SaveRecent();
}

void ContentInternal::CollectionsFollow(const std::filesystem::path& _from, const std::filesystem::path& _to)
{
	Load();
	const std::string _a = AssetRegistry::Key(_from), _b = AssetRegistry::Key(_to);
	bool _changed = false;
	for (Collection& _collection : state.collections) _changed |= FollowMove(_collection.items, _a, _b);
	if (_changed) SaveCollections();
	if (FollowMove(state.recent, _a, _b)) SaveRecent();
}

void ContentInternal::RemoveFromCollection(const std::string& _name, const std::vector<std::filesystem::path>& _paths)
{
	std::vector<std::string>* _items = _name == RECENT_COLLECTION ? &state.recent : nullptr;
	if (Collection* _collection = Find(_name)) _items = &_collection->items;
	if (!_items) return;
	for (const std::filesystem::path& _path : _paths) std::erase(*_items, AssetRegistry::Key(_path));
	if (_name == RECENT_COLLECTION) SaveRecent();
	else SaveCollections();
}

void ContentInternal::AddToCollectionMenu(const std::vector<std::filesystem::path>& _paths)
{
	Load();
	if (!ImGui::BeginMenu("Add to Collection")) return;
	for (Collection& _collection : state.collections)
		if (ImGui::MenuItem(_collection.name.c_str())) AddTo(_collection, _paths);
	if (!state.collections.empty()) ImGui::Separator();
	if (ImGui::MenuItem("New Collection"))
	{
		state.collections.push_back({ FreeCollectionName(), { } });
		AddTo(state.collections.back(), _paths);
	}
	EditorUI::Tooltip("A new collection with these files (rename it in the Collections list).");
	ImGui::EndMenu();
}

void ContentInternal::DrawCollections(BrowserState& _browser)
{
	Load();
	ImGui::SeparatorText("Collections");
	ImGui::SameLine(ImGui::GetContentRegionMax().x - ImGui::GetFrameHeight());
	if (ImGui::SmallButton(Icons::Get(Icons::Add, "+")))
	{
		std::snprintf(state.newName, sizeof(state.newName), "%s", FreeCollectionName().c_str());
		state.renaming.clear();
		state.error.clear();
		ImGui::OpenPopup("##newCollection");
	}
	EditorUI::Tooltip("A new collection: a list of assets from any folder, shared with the project. The files do not move.");
	if (NamePopup("##newCollection", "Collection name"))
	{
		state.collections.push_back({ state.newName, { } });
		SaveCollections();
	}

	if (ImGui::Selectable(Icons::Label(Icons::History, "Recent").c_str(), _browser.collection == RECENT_COLLECTION)) _browser.openCollection = RECENT_COLLECTION;
	EditorUI::Tooltip("The files opened lately, the last first (yours, not shared).");

	std::string _deleted;
	for (Collection& _collection : state.collections)
	{
		ImGui::PushID(_collection.name.c_str());
		if (ImGui::Selectable(Icons::Label(Icons::Collection, _collection.name).c_str(), _browser.collection == _collection.name)) _browser.openCollection = _collection.name;
		EditorUI::Tooltip((std::to_string(_collection.items.size()) + " asset(s). Drop files here to add them.").c_str());
		if (ImGui::BeginDragDropTarget())
		{
			if (const ImGuiPayload* _payload = ImGui::AcceptDragDropPayload(DRAG_CONTENT)) AddTo(_collection, Dropped(*_payload));
			ImGui::EndDragDropTarget();
		}
		bool _rename = false;
		if (ImGui::BeginPopupContextItem("##collectionMenu"))
		{
			if (ImGui::MenuItem("Rename")) _rename = true;
			EditorUI::Tooltip("Gives the collection another name (the files keep theirs).");
			if (ImGui::BeginMenu("Delete"))
			{
				if (ImGui::MenuItem(("Delete \"" + _collection.name + "\"").c_str())) _deleted = _collection.name;
				EditorUI::Tooltip("Forgets the list. The files stay in Content.");
				ImGui::EndMenu();
			}
			EditorUI::Tooltip("Forgets the list, after a confirmation. The files stay in Content.");
			ImGui::EndPopup();
		}
		if (_rename)
		{
			std::snprintf(state.newName, sizeof(state.newName), "%s", _collection.name.c_str());
			state.renaming = _collection.name;
			state.error.clear();
			ImGui::OpenPopup("##renameCollection");
		}
		if (NamePopup("##renameCollection", "Collection name"))
		{
			if (_browser.collection == _collection.name) _browser.collection = state.newName;
			_collection.name = state.newName;
			SaveCollections();
		}
		ImGui::PopID();
	}
	if (!_deleted.empty())
	{
		std::erase_if(state.collections, [&_deleted](const Collection& _c) { return _c.name == _deleted; });
		if (_browser.collection == _deleted) _browser.collection.clear();
		SaveCollections();
	}
}

// ---- Batch rename

void ContentInternal::StartBatchRename(BrowserState& _browser, const std::vector<std::filesystem::path>& _paths)
{
	BrowserDialogs& _d = _browser.dialogs;
	_d.batchTargets.clear();
	for (const std::filesystem::path& _path : _paths)
		if (CanDelete(_path) && !IsScriptFile(_path)) _d.batchTargets.push_back(_path);	// a script renames its class too: one at a time
	_d.batchSkipped = _paths.size() - _d.batchTargets.size();
	_d.batch = BatchRenameRule();
	_d.batchError.clear();
	_d.askBatch = !_d.batchTargets.empty();
}

void ContentInternal::DrawBatchRename(EditorContext& _context, BrowserState& _browser)
{
	BrowserDialogs& _d = _browser.dialogs;
	if (_d.askBatch)
	{
		ImGui::OpenPopup("Rename Files");
		_d.askBatch = false;
	}
	ImGui::SetNextWindowSize(ImVec2(560.f, 0.f), ImGuiCond_Appearing);
	if (!ImGui::BeginPopupModal("Rename Files", nullptr)) return;

	static constexpr std::size_t FIELD = 64;
	const auto _field = [](const char* _label, std::string& _value, const char* _tooltip)
	{
		char _buffer[FIELD];
		std::snprintf(_buffer, sizeof(_buffer), "%s", _value.c_str());
		if (ImGui::InputText(_label, _buffer, sizeof(_buffer))) _value = _buffer;
		EditorUI::Tooltip(_tooltip);
	};
	BatchRenameRule& _rule = _d.batch;
	_field("Find", _rule.find, "Text replaced in every name (empty: nothing replaced). Upper and lower case count.");
	_field("Replace with", _rule.replace, "What takes its place (empty: the text found is removed).");
	_field("Prefix", _rule.prefix, "Added at the start of every name (T_, SFX_...).");
	_field("Suffix", _rule.suffix, "Added at the end of every name, before the number.");
	ImGui::Checkbox("Number", &_rule.number);
	EditorUI::Tooltip("Adds _01, _02... after the names, in the order they were selected.");
	if (_rule.number)
	{
		ImGui::SameLine();
		ImGui::SetNextItemWidth(90.f);
		ImGui::InputInt("Start", &_rule.start);
		EditorUI::Tooltip("The number of the first file.");
		ImGui::SameLine();
		ImGui::SetNextItemWidth(90.f);
		ImGui::InputInt("Digits", &_rule.digits);
		_rule.digits = std::clamp(_rule.digits, 1, 6);
		EditorUI::Tooltip("At least this many digits: 2 gives 01, 3 gives 001.");
	}
	if (_d.batchSkipped > 0) ImGui::TextDisabled("%zu script(s) left out: rename a script alone (its class is renamed too).", _d.batchSkipped);

	// What each file becomes; a name that cannot be used stops the rename.
	std::vector<std::string> _stems;
	for (const std::filesystem::path& _path : _d.batchTargets) _stems.push_back((std::filesystem::is_directory(_path) ? _path.filename() : _path.stem()).string());
	const std::vector<std::string> _names = BatchRename(_stems, _rule);
	std::vector<std::string> _problems(_names.size());
	std::vector<std::filesystem::path> _targets;
	bool _valid = true;
	for (std::size_t _i = 0; _i < _names.size(); ++_i)
	{
		const std::filesystem::path& _path = _d.batchTargets[_i];
		const std::filesystem::path _target = _path.parent_path() / (_names[_i] + (std::filesystem::is_directory(_path) ? std::string() : _path.extension().string()));
		_targets.push_back(_target);
		_problems[_i] = NameError(_names[_i]);
		std::error_code _error;
		if (_problems[_i].empty() && _target != _path && std::filesystem::exists(_target, _error)) _problems[_i] = "a file already has this name";
		for (std::size_t _j = 0; _j < _i && _problems[_i].empty(); ++_j)
			if (AssetRegistry::Key(_targets[_j]) == AssetRegistry::Key(_target)) _problems[_i] = "two files would get this name";
		_valid &= _problems[_i].empty();
	}
	if (ImGui::BeginTable("##preview", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_BordersInnerV, ImVec2(0.f, std::min(300.f, ImGui::GetTextLineHeightWithSpacing() * (static_cast<float>(_names.size()) + 1.5f)))))
	{
		ImGui::TableSetupScrollFreeze(0, 1);
		ImGui::TableSetupColumn("Now");
		ImGui::TableSetupColumn("Becomes");
		ImGui::TableHeadersRow();
		for (std::size_t _i = 0; _i < _names.size(); ++_i)
		{
			ImGui::TableNextRow();
			ImGui::TableNextColumn();
			ImGui::TextUnformatted(_d.batchTargets[_i].filename().string().c_str());
			ImGui::TableNextColumn();
			if (!_problems[_i].empty()) EditorUI::Status(NotifyType::Error, "%s (%s)", _targets[_i].filename().string().c_str(), _problems[_i].c_str());
			else if (_targets[_i] == _d.batchTargets[_i]) ImGui::TextDisabled("%s (unchanged)", _targets[_i].filename().string().c_str());
			else ImGui::TextUnformatted(_targets[_i].filename().string().c_str());
		}
		ImGui::EndTable();
	}
	if (!_d.batchError.empty()) EditorUI::Status(NotifyType::Error, "%s", _d.batchError.c_str());

	ImGui::BeginDisabled(!_valid);
	if (ImGui::Button("Rename", ImVec2(110.f, 0.f)))
	{
		int _renamed = 0;
		_d.batchError.clear();
		std::vector<std::filesystem::path> _results;
		for (std::size_t _i = 0; _i < _targets.size(); ++_i)
		{
			const std::filesystem::path& _path = _d.batchTargets[_i];
			if (_targets[_i] == _path) { _results.push_back(_path); continue; }
			std::filesystem::path _result;
			const AssetReferences::Renames _renames = AssetReferences::NamesOf(_path, _targets[_i]);
			const std::string _error = RenameEntry(_path, _targets[_i].filename().string(), _result);
			if (!_error.empty())
			{
				_d.batchError += _path.filename().string() + ": " + _error + "\n";
				_results.push_back(_path);	// keeps _results in step with the targets
				continue;
			}
			FollowMove(_context, _renames, _path, _result);
			ContentIndex().Refresh(_path);
			ContentIndex().Refresh(_result);
			ForgetPreview(_path);
			_results.push_back(_result);
			++_renamed;
		}
		LOG_MSG("Content: " + std::to_string(_renamed) + " file(s) renamed");
		std::vector<std::pair<std::filesystem::path, std::filesystem::path>> _moves;
		for (std::size_t _i = 0; _i < _results.size() && _i < _d.batchTargets.size(); ++_i)
			if (_results[_i] != _d.batchTargets[_i]) _moves.emplace_back(_d.batchTargets[_i], _results[_i]);
		RecordMoves("Rename " + std::to_string(_moves.size()) + " files", _moves);
		_browser.selection = _results;
		_browser.selected = _browser.anchor = _results.empty() ? std::filesystem::path() : _results.front();
		if (_d.batchError.empty()) ImGui::CloseCurrentPopup();
	}
	ImGui::EndDisabled();
	EditorUI::Tooltip(_valid ? "Renames them; the scenes and assets that name them follow." : "A name in red cannot be used: change the fields.");
	ImGui::SameLine();
	if (ImGui::Button("Cancel", ImVec2(110.f, 0.f)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
	ImGui::EndPopup();
}
