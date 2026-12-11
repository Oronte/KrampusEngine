#include "EditorContext.h"
#include "EditorWidgets.h"
#include "EditorNotifications.h"
#include "Core/Engine.h"
#include "Core/TextAssets.h"
#include "Curves/CurveAssets.h"
#include "Graphics/Shapes/ShapeAssets.h"
#include "Input/InputAssets.h"
#include "Managers/TextureManager.h"
#include <future>
#include <optional>
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shobjidl.h>
#include "ContentBrowser.h"

using namespace Krampus;
using namespace Krampus::ContentInternal;

// Files that come from outside: dropped from the Explorer (a name already taken asks Replace / Keep Both / Skip), or picked to
// replace an asset (decision CB7: no reimport, the file is replaced under the same name so that what names it keeps working).
// Every one of them goes in the Content history (Ctrl+Z in a browser).

namespace
{
	struct ReplaceState
	{
		std::future<std::optional<std::filesystem::path>>	picked;
		std::filesystem::path								target;
	} state;

	/// <summary>The file picker of Windows, for one file of _extension. On its own thread (see PickFolder in Compile.cpp: COM needs STA).</summary>
	std::optional<std::filesystem::path> PickFile(HWND _owner, const std::wstring _extension, const std::wstring _title)
	{
		const HRESULT _init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
		std::optional<std::filesystem::path> _result;
		IFileOpenDialog* _dialog = nullptr;
		if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&_dialog))))
		{
			const std::wstring _pattern = L"*" + _extension;
			const COMDLG_FILTERSPEC _filter[] = { { _extension.c_str(), _pattern.c_str() } };
			_dialog->SetFileTypes(1, _filter);
			DWORD _options = 0;
			_dialog->GetOptions(&_options);
			_dialog->SetOptions(_options | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST);
			_dialog->SetTitle(_title.c_str());
			_dialog->SetOkButtonLabel(L"Replace");
			IShellItem* _item = nullptr;
			if (SUCCEEDED(_dialog->Show(_owner)) && SUCCEEDED(_dialog->GetResult(&_item)))
			{
				PWSTR _path = nullptr;
				if (SUCCEEDED(_item->GetDisplayName(SIGDN_FILESYSPATH, &_path)))
				{
					_result = std::filesystem::path(_path);
					CoTaskMemFree(_path);
				}
				_item->Release();
			}
			_dialog->Release();
		}
		if (SUCCEEDED(_init)) CoUninitialize();
		return _result;
	}

	void Import(BrowserState& _browser, const std::vector<std::filesystem::path>& _paths, const std::filesystem::path& _folder, const ImportConflict& _mode,
		const std::vector<std::filesystem::path>& _conflicts)
	{
		// The files replaced are copied by the history first; the new ones after.
		std::vector<std::filesystem::path> _replaced;
		if (_mode == ImportConflict::Replace)
			for (const std::filesystem::path& _source : _conflicts) _replaced.push_back(_folder / _source.filename());
		const std::string _label = "Import into " + PrintablePath(_folder);
		const bool _recorded = !_replaced.empty() && RecordBefore(_label, _replaced);
		if (!_replaced.empty() && !_recorded) Notify("A replaced file is too big for the history: Ctrl+Z will not bring it back (the Recycle Bin has it).", NotifyType::Warning);

		const std::vector<std::filesystem::path> _imported = ImportDropped(_paths, _folder, _mode);
		std::vector<std::filesystem::path> _created;
		for (const std::filesystem::path& _file : _imported)
		{
			ContentIndex().Refresh(_file);
			ForgetPreview(_file);
			ReloadFromDisk(_file);
			if (std::find(_replaced.begin(), _replaced.end(), _file) == _replaced.end()) _created.push_back(_file);
		}
		if (_recorded) RecordAfter(_created);
		else RecordCreated(_label, _created);
		if (_imported.empty()) return;

		LOG_MSG("Content: " + std::to_string(_imported.size()) + " item(s) imported into " + PrintablePath(_folder));
		Navigate(_browser, _folder);
		_browser.selection = _imported;
		_browser.selected = _browser.anchor = _imported.front();
		ImGui::SetWindowFocus(_browser.WindowName().c_str());	// show where they went
	}
}

void ContentInternal::ImportInto(BrowserState& _browser, const std::vector<std::filesystem::path>& _paths, const std::filesystem::path& _folder)
{
	std::vector<std::filesystem::path> _conflicts;
	std::error_code _error;
	for (const std::filesystem::path& _source : _paths)
		if (std::filesystem::exists(_folder / _source.filename(), _error) && !std::filesystem::equivalent(_source, _folder / _source.filename(), _error))
			_conflicts.push_back(_source);
	if (_conflicts.empty())
	{
		Import(_browser, _paths, _folder, ImportConflict::KeepBoth, { });
		return;
	}
	BrowserDialogs& _d = _browser.dialogs;
	_d.importPaths = _paths;
	_d.importFolder = _folder;
	_d.importConflicts = std::move(_conflicts);
	_d.askImport = true;
}

void ContentInternal::DrawImportConflicts(BrowserState& _browser)
{
	BrowserDialogs& _d = _browser.dialogs;
	if (_d.askImport)
	{
		ImGui::OpenPopup("Files Already There");
		_d.askImport = false;
	}
	if (!ImGui::BeginPopupModal("Files Already There", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;

	ImGui::Text("%s already has %zu of these names:", PrintablePath(_d.importFolder).c_str(), _d.importConflicts.size());
	for (std::size_t _i = 0; _i < _d.importConflicts.size(); ++_i)
	{
		if (_i == 12) { ImGui::BulletText("and %zu more", _d.importConflicts.size() - _i); break; }
		ImGui::BulletText("%s", _d.importConflicts[_i].filename().string().c_str());
	}
	if (_d.importPaths.size() > _d.importConflicts.size())
		ImGui::TextDisabled("The %zu other file(s) are imported in any case.", _d.importPaths.size() - _d.importConflicts.size());
	ImGui::Spacing();

	std::optional<ImportConflict> _choice;
	if (ImGui::Button("Replace", ImVec2(110.f, 0.f))) _choice = ImportConflict::Replace;
	EditorUI::Tooltip("The files of the folder are replaced (sent to the Recycle Bin, Ctrl+Z brings them back). What names them keeps working.");
	ImGui::SameLine();
	if (ImGui::Button("Keep Both", ImVec2(110.f, 0.f))) _choice = ImportConflict::KeepBoth;
	EditorUI::Tooltip("The new files get a free name (Name 2.png...).");
	ImGui::SameLine();
	if (ImGui::Button("Skip", ImVec2(110.f, 0.f))) _choice = ImportConflict::Skip;
	EditorUI::Tooltip("These files are not imported; the others are.");
	ImGui::SameLine();
	const bool _cancel = ImGui::Button("Cancel", ImVec2(110.f, 0.f)) || ImGui::IsKeyPressed(ImGuiKey_Escape);
	EditorUI::Tooltip("Nothing is imported.");

	if (_choice) Import(_browser, _d.importPaths, _d.importFolder, *_choice, _d.importConflicts);
	if (_choice || _cancel)
	{
		_d.importPaths.clear();
		_d.importConflicts.clear();
		ImGui::CloseCurrentPopup();
	}
	ImGui::EndPopup();
}

void ContentInternal::ReloadFromDisk(const std::filesystem::path& _path)
{
	ForgetPreview(_path);
	const AssetType* _type = AssetTypes::Of(_path);
	if (_type && _type->id == "Texture") M_TEXTURE.Reload(_path);	// the sprites of the scene show the new picture
	if (LowerExtension(_path).starts_with(".k"))	// shapes, curves, inputs, text assets: read again when asked
	{
		ShapeAssets::ClearCache();
		CurveAssets::ClearCache();
		InputAssets::ClearCache();
		TextAssets::ClearCache();
	}
}

void ContentInternal::StartReplace(EditorContext& _context, const std::filesystem::path& _path)
{
	if (state.picked.valid()) return;	// a picker is already open
	state.target = _path;
	const HWND _owner = static_cast<HWND>(_context.engine->GetWindowRef().GetRenderWindow().getNativeHandle());
	const std::wstring _extension = _path.extension().wstring();
	const std::wstring _title = L"Replace " + _path.filename().wstring() + L" with (same type, the name stays)";
	state.picked = std::async(std::launch::async, [_owner, _extension, _title]() { return PickFile(_owner, _extension, _title); });
}

void ContentInternal::PumpReplace()
{
	if (!state.picked.valid() || state.picked.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
	const std::optional<std::filesystem::path> _source = state.picked.get();
	if (!_source) return;	// cancelled
	const std::filesystem::path _target = state.target;
	std::error_code _error;
	if (LowerExtension(*_source) != LowerExtension(_target))
	{
		Notify("Replace with File: pick a " + _target.extension().string() + " file (the asset keeps its name and its type).", NotifyType::Warning);
		return;
	}
	if (std::filesystem::equivalent(*_source, _target, _error)) return;
	const bool _recorded = RecordBefore("Replace " + _target.filename().string(), { _target });
	std::filesystem::copy_file(*_source, _target, std::filesystem::copy_options::overwrite_existing, _error);
	if (_error)
	{
		if (_recorded) DropLastRecord();
		Notify("Cannot replace " + _target.filename().string() + ": " + _error.message(), NotifyType::Error);
		return;
	}
	if (_recorded) RecordAfter();
	ContentIndex().Refresh(_target);
	ReloadFromDisk(_target);
	Notify(_target.filename().string() + " replaced by " + _source->filename().string() + (_recorded ? "" : " (too big for Ctrl+Z)"), NotifyType::Success);
	LOG_MSG("Content: " + _target.generic_string() + " replaced by " + _source->generic_string());
}
