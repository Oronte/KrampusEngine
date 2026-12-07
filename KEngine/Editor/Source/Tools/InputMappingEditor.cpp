#include "InputMappingEditorInternal.h"
#include "EditorTools.h"
#include "EditorWidgets.h"
#include "EditorTheme.h"
#include "Shortcuts.h"
#include "Input/InputAssets.h"
#include "Managers/InputManager.h"
#include "ContentInternal.h"

using namespace Krampus;
using namespace Krampus::InputMapping;

// Tools > Input Mapping Editor: the actions (Content/Input/*.kinputaction) and contexts (*.kinputcontext) of the game.
// Left the lists, middle the open context and its bindings, right the open action or the selected binding, bottom the test.
// The panels are in InputMappingEditorPanels.cpp, the shared widgets in InputEditorWidgets.cpp.

namespace
{
	constexpr size_t MAX_UNDO = 100;

	bool ValidName(const std::string& _name)
	{
		return !_name.empty() && _name.find_first_of("\\:*?\"<>|.,") == std::string::npos && _name.front() != '/' && _name.back() != '/'
			&& !_name.starts_with("__") && !_name.starts_with("_internal");
	}

	bool ActionExists(const std::string& _name)
	{
		const std::vector<std::string> _all = InputAssets::ListActions();
		return std::find(_all.begin(), _all.end(), _name) != _all.end();
	}

	bool ContextExists(const std::string& _name)
	{
		const std::vector<std::string> _all = InputAssets::ListContexts();
		return std::find(_all.begin(), _all.end(), _name) != _all.end();
	}

	// _base + "Copy", "Copy2"... a name not used yet.
	std::string FreeName(std::string _base, bool (*_exists)(const std::string&))
	{
		if (_base.starts_with("_internal/")) _base.erase(0, 10);	// a copy of an engine asset goes in the game's Content
		std::string _name = _base + "Copy";
		for (int _i = 2; _exists(_name); ++_i) _name = _base + "Copy" + std::to_string(_i);
		return _name;
	}

	void LoadAction(const std::string& _name)
	{
		State& _state = Get();
		_state.doc.actionName = _name;
		_state.doc.action = InputAction{ };
		_state.actionError.clear();
		if (!_name.empty())
		{
			if (const std::shared_ptr<const InputAction> _asset = InputAssets::GetAction(_name)) _state.doc.action = *_asset;
			else _state.actionError = "The file of \"" + _name + "\" is missing or cannot be read (see the Console). Saving writes it again.";
			_state.doc.focus = Focus::Action;
		}
		_state.doc.action.name = _name;
		Changed();
	}

	void LoadContext(const std::string& _name)
	{
		State& _state = Get();
		_state.doc.contextName = _name;
		_state.doc.context = InputContext{ };
		_state.doc.binding = -1;
		_state.contextError.clear();
		if (!_name.empty())
		{
			if (const std::shared_ptr<const InputContext> _asset = InputAssets::GetContext(_name)) _state.doc.context = *_asset;
			else _state.contextError = "The file of \"" + _name + "\" is missing or cannot be read (see the Console). Saving writes it again.";
		}
		_state.doc.context.name = _name;
		if (_state.doc.focus == Focus::Binding) _state.doc.focus = _state.doc.actionName.empty() ? Focus::None : Focus::Action;
		Changed();
	}

	bool Save()
	{
		State& _state = Get();
		if (IsEngineAsset(_state.doc.actionName) && _state.actionDirty || IsEngineAsset(_state.doc.contextName) && _state.contextDirty)
		{
			LOG_WARNING("Input Mapping Editor: engine assets (_internal) are read only; Duplicate one to make your own");
			return false;
		}
		bool _ok = true;
		if (_state.actionDirty)
		{
			_state.doc.action.name = _state.doc.actionName;
			_ok = InputAssets::SaveAction(_state.doc.action) && _ok;
		}
		if (_state.contextDirty)
		{
			_state.doc.context.name = _state.doc.contextName;
			_ok = InputAssets::SaveContext(_state.doc.context) && _ok;
		}
		if (_ok)
		{
			_state.actionError.clear();
			_state.contextError.clear();
		}
		else LOG_WARNING("Input Mapping Editor: a file could not be written (see above)");
		Changed();
		return _ok;
	}

	void Undo()
	{
		State& _state = Get();
		if (_state.undo.empty()) return;
		_state.redo.push_back(_state.doc);
		_state.doc = std::move(_state.undo.back());
		_state.undo.pop_back();
		_state.lastKey.clear();
		Changed();
	}

	void Redo()
	{
		State& _state = Get();
		if (_state.redo.empty()) return;
		_state.undo.push_back(_state.doc);
		_state.doc = std::move(_state.redo.back());
		_state.redo.pop_back();
		_state.lastKey.clear();
		Changed();
	}

	void Revert()
	{
		State& _state = Get();
		PushUndo();
		const int _binding = _state.doc.binding;
		const Focus _focus = _state.doc.focus;
		LoadAction(_state.doc.actionName);
		LoadContext(_state.doc.contextName);
		_state.doc.binding = _binding < static_cast<int>(_state.doc.context.bindings.size()) ? _binding : -1;
		_state.doc.focus = _focus;
	}

	// Rename and delete change files at once: their undo steps would bring back names that no longer exist.
	void ForgetUndo()
	{
		Get().undo.clear();
		Get().redo.clear();
	}

	std::string WithShortcut(const std::string& _help, const char* _action)
	{
		const std::string _keys = Shortcuts::Text(_action);
		return _keys.empty() ? _help : _help + " (" + _keys + ")";
	}

	// ---- Left: the lists

	void ItemMenu(const std::string& _name, const bool _isAction)
	{
		State& _state = Get();
		if (!ImGui::BeginPopupContextItem()) return;
		if (ImGui::MenuItem("Duplicate"))
		{
			const bool _open = (_isAction ? _state.doc.actionName : _state.doc.contextName) == _name;
			if (_isAction)
			{
				InputAction _copy = _open ? _state.doc.action : (InputAssets::GetAction(_name) ? *InputAssets::GetAction(_name) : InputAction{ });
				_copy.name = FreeName(_name, ActionExists);
				if (InputAssets::SaveAction(_copy)) RequestOpenAction(_copy.name);
			}
			else
			{
				InputContext _copy = _open ? _state.doc.context : (InputAssets::GetContext(_name) ? *InputAssets::GetContext(_name) : InputContext{ });
				_copy.name = FreeName(_name, ContextExists);
				if (InputAssets::SaveContext(_copy)) RequestOpenContext(_copy.name);
			}
		}
		EditorUI::Tooltip(_isAction ? "Saves a copy of this action under a new name and opens it." : "Saves a copy of this context (with its bindings) under a new name and opens it.");
		if (ImGui::MenuItem("Rename..."))
		{
			_state.renaming = (_isAction ? "a:" : "c:") + _name;
			std::snprintf(_state.renameTo, sizeof(_state.renameTo), "%s", _name.c_str());
		}
		EditorUI::Tooltip(_isAction ? "Renames the action file; the bindings of every context follow (scenes and scripts that use the old name must be changed by hand)."
			: "Renames the context file (InputComponents and scripts that use the old name must be changed by hand).");
		if (ImGui::MenuItem("Delete...")) _state.deleting = (_isAction ? "a:" : "c:") + _name;
		EditorUI::Tooltip("Deletes the file (asks first).");
		ImGui::Separator();
		if (ImGui::MenuItem("Show in Explorer")) ContentInternal::ShowInExplorer(_isAction ? InputAssets::ActionPath(_name) : InputAssets::ContextPath(_name));
		EditorUI::Tooltip("Shows the file in the Windows Explorer.");
		ImGui::EndPopup();
	}

	void DrawActionList()
	{
		State& _state = Get();
		const std::string _search = _state.search;
		const auto _matches = [&](const std::string& _text)
		{
			if (_search.empty()) return true;
			std::string _a = _text, _b = _search;
			for (char& _c : _a) _c = static_cast<char>(std::tolower(static_cast<unsigned char>(_c)));
			for (char& _c : _b) _c = static_cast<char>(std::tolower(static_cast<unsigned char>(_c)));
			return _a.find(_b) != std::string::npos;
		};

		// By category, sorted; the open action shows its unsaved category at once.
		std::map<std::string, std::vector<std::string>> _byCategory;
		for (const std::string& _name : InputAssets::ListActions())
		{
			if (!_matches(_name)) continue;
			std::string _category;
			if (_name == _state.doc.actionName) _category = _state.doc.action.category;
			else if (const auto _asset = InputAssets::GetAction(_name)) _category = _asset->category;
			_byCategory[_category].push_back(_name);
		}

		ImGui::SeparatorText("Actions");
		EditorUI::Tooltip("What the game does (Jump, Move, Fire), whatever the keys: Content/Input/*.kinputaction. Drag one onto the bindings to bind it.");
		for (const auto& [_category, _names] : _byCategory)
		{
			const bool _openNode = _category.empty() || ImGui::TreeNodeEx(_category.c_str(), ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAvailWidth);
			if (!_category.empty()) EditorUI::Tooltip("A category (set in the action's Inspector): only sorts the actions.");
			if (!_openNode) continue;
			for (const std::string& _name : _names)
			{
				const bool _current = _name == _state.doc.actionName;
				if (ImGui::Selectable((_name + (_current && _state.actionDirty ? " *" : "") + "##a").c_str(), _current && _state.doc.focus == Focus::Action))
					RequestOpenAction(_name);
				if (ImGui::BeginDragDropSource())
				{
					ImGui::SetDragDropPayload(DRAG_ACTION, _name.c_str(), _name.size() + 1);
					ImGui::Text("Bind %s", _name.c_str());
					ImGui::EndDragDropSource();
				}
				ItemMenu(_name, true);
			}
			if (!_category.empty()) ImGui::TreePop();
		}
		if (_byCategory.empty()) ImGui::TextDisabled(_search.empty() ? "No action yet: type a name above, then + Action." : "No action matches.");
	}

	void DrawContextList()
	{
		State& _state = Get();
		ImGui::SeparatorText("Contexts");
		EditorUI::Tooltip("Sets of bindings a player has or not (Gameplay, Menu, Vehicle): Content/Input/*.kinputcontext.");
		const std::string _search = _state.search;
		int _shown = 0;
		for (const std::string& _name : InputAssets::ListContexts())
		{
			if (!_search.empty() && _name.find(_search) == std::string::npos) continue;
			++_shown;
			const bool _current = _name == _state.doc.contextName;
			if (ImGui::Selectable((_name + (_current && _state.contextDirty ? " *" : "") + "##c").c_str(), _current)) RequestOpenContext(_name);
			ItemMenu(_name, false);
		}
		if (_shown == 0) ImGui::TextDisabled(_search.empty() ? "No context yet: type a name above, then + Context." : "No context matches.");
	}

	void DrawLists()
	{
		State& _state = Get();
		ImGui::SetNextItemWidth(-FLT_MIN);
		ImGui::InputTextWithHint("##search", "Search", _state.search, sizeof(_state.search));
		EditorUI::Tooltip("Shows only the actions and contexts whose name has this text.");

		ImGui::SetNextItemWidth(-FLT_MIN);
		ImGui::InputTextWithHint("##new", "New name", _state.newName, sizeof(_state.newName));
		EditorUI::Tooltip("Name of a new action or context (letters, digits, _ ; a folder with /: Vehicle/Throttle).");
		const std::string _new = _state.newName;
		const float _half = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
		ImGui::BeginDisabled(!ValidName(_new) || ActionExists(_new));
		if (ImGui::Button("+ Action", ImVec2(_half, 0.f)))
		{
			InputAction _action;
			_action.name = _new;
			if (InputAssets::SaveAction(_action))
			{
				RequestOpenAction(_new);
				_state.newName[0] = 0;
			}
		}
		EditorUI::Tooltip("Creates the action (a Bool button; change its type in the Inspector) and opens it.");
		ImGui::EndDisabled();
		ImGui::SameLine();
		ImGui::BeginDisabled(!ValidName(_new) || ContextExists(_new));
		if (ImGui::Button("+ Context", ImVec2(-FLT_MIN, 0.f)))
		{
			InputContext _context;
			_context.name = _new;
			if (InputAssets::SaveContext(_context))
			{
				RequestOpenContext(_new);
				_state.newName[0] = 0;
			}
		}
		EditorUI::Tooltip("Creates an empty context and opens it: add bindings in the middle.");
		ImGui::EndDisabled();

		ImGui::BeginChild("InputLists", ImVec2(0.f, 0.f), ImGuiChildFlags_Borders);
		DrawActionList();
		ImGui::Spacing();
		DrawContextList();
		ImGui::EndChild();
	}

	// ---- Popups

	void DrawFilePopups()
	{
		State& _state = Get();
		if (!_state.renaming.empty()) ImGui::OpenPopup("Rename input asset");
		if (ImGui::BeginPopupModal("Rename input asset", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
		{
			const bool _isAction = _state.renaming[0] == 'a';
			const std::string _from = _state.renaming.substr(2);
			ImGui::Text("Rename the %s \"%s\" to:", _isAction ? "action" : "context", _from.c_str());
			ImGui::SetNextItemWidth(260.f);
			ImGui::InputText("##to", _state.renameTo, sizeof(_state.renameTo));
			EditorUI::Tooltip("The new name.");
			const std::string _to = _state.renameTo;
			const bool _taken = _isAction ? ActionExists(_to) : ContextExists(_to);
			if (_taken && _to != _from) ImGui::TextColored(EditorTheme::Get(EditorTheme::Custom::ConsoleWarning), "That name is taken.");
			ImGui::TextDisabled(_isAction ? "The bindings of every context follow. Scenes and scripts that use the old name do not."
				: "InputComponents, settings and scripts that use the old name must be changed by hand.");
			ImGui::BeginDisabled(!ValidName(_to) || _taken);
			if (ImGui::Button("Rename"))
			{
				if (Save() && (_isAction ? InputAssets::RenameAction(_from, _to) : InputAssets::RenameContext(_from, _to)))
				{
					if (_isAction)
					{
						if (_state.doc.actionName == _from) LoadAction(_to);
						// The open context's bindings were renamed in its file: read it again.
						if (!_state.doc.contextName.empty())
						{
							const int _binding = _state.doc.binding;
							LoadContext(_state.doc.contextName);
							_state.doc.binding = _binding;
						}
					}
					else if (_state.doc.contextName == _from) LoadContext(_to);
					ForgetUndo();
				}
				_state.renaming.clear();
				ImGui::CloseCurrentPopup();
			}
			ImGui::EndDisabled();
			ImGui::SameLine();
			if (ImGui::Button("Cancel"))
			{
				_state.renaming.clear();
				ImGui::CloseCurrentPopup();
			}
			ImGui::EndPopup();
		}

		if (!_state.deleting.empty()) ImGui::OpenPopup("Delete input asset");
		if (ImGui::BeginPopupModal("Delete input asset", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
		{
			const bool _isAction = _state.deleting[0] == 'a';
			const std::string _name = _state.deleting.substr(2);
			ImGui::Text("Delete the %s \"%s\"?", _isAction ? "action" : "context", _name.c_str());
			if (_isAction)
			{
				int _uses = 0;
				for (const std::string& _context : InputAssets::ListContexts())
					if (const auto _asset = InputAssets::GetContext(_context))
						for (const InputBinding& _binding : _asset->bindings) _uses += _binding.action == _name ? 1 : 0;
				if (_uses > 0) ImGui::TextColored(EditorTheme::Get(EditorTheme::Custom::ConsoleWarning), "%d binding(s) use it: they will do nothing (shown in red).", _uses);
			}
			ImGui::TextDisabled("The file is deleted: Undo cannot bring it back.");
			if (ImGui::Button("Delete"))
			{
				if (_isAction ? InputAssets::DeleteAction(_name) : InputAssets::DeleteContext(_name))
				{
					if (_isAction && _state.doc.actionName == _name) LoadAction("");
					if (!_isAction && _state.doc.contextName == _name) LoadContext("");
					ForgetUndo();
				}
				_state.deleting.clear();
				ImGui::CloseCurrentPopup();
			}
			ImGui::SameLine();
			if (ImGui::Button("Cancel"))
			{
				_state.deleting.clear();
				ImGui::CloseCurrentPopup();
			}
			ImGui::EndPopup();
		}
	}

	void OpenPending()
	{
		State& _state = Get();
		if (!_state.pendingAction.empty()) LoadAction(_state.pendingAction);
		if (!_state.pendingContext.empty()) LoadContext(_state.pendingContext);
		_state.pendingAction.clear();
		_state.pendingContext.clear();
	}

	void DrawUnsavedPopup()
	{
		State& _state = Get();
		if (_state.askDiscard || _state.askClose) ImGui::OpenPopup("Unsaved input changes");
		_state.askDiscard = false;
		if (!ImGui::BeginPopupModal("Unsaved input changes", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;

		const bool _closing = _state.pendingAction.empty() && _state.pendingContext.empty();
		if (_state.actionDirty) ImGui::Text("The action \"%s\" has unsaved changes.", _state.doc.actionName.c_str());
		if (_state.contextDirty) ImGui::Text("The context \"%s\" has unsaved changes.", _state.doc.contextName.c_str());
		const auto _done = [&]()
		{
			if (_closing) _state.open = false;
			else OpenPending();
			_state.askClose = false;
			ImGui::CloseCurrentPopup();
		};
		if (ImGui::Button("Save")) { if (Save()) _done(); }
		EditorUI::Tooltip("Writes the changes to the files, then goes on.");
		ImGui::SameLine();
		if (ImGui::Button("Discard"))
		{
			// Back to the files, then on.
			if (_closing || !_state.pendingAction.empty()) LoadAction(_closing ? "" : _state.doc.actionName);
			if (_closing || !_state.pendingContext.empty()) LoadContext(_closing ? "" : _state.doc.contextName);
			_done();
		}
		EditorUI::Tooltip("Drops the changes (Undo can still bring them back while the editor is open).");
		ImGui::SameLine();
		if (ImGui::Button("Cancel"))
		{
			_state.pendingAction.clear();
			_state.pendingContext.clear();
			_state.askClose = false;
			ImGui::CloseCurrentPopup();
		}
		EditorUI::Tooltip("Stays on what is open.");
		ImGui::EndPopup();
	}

	void DrawToolbar()
	{
		State& _state = Get();
		ImGui::BeginDisabled(!_state.actionDirty && !_state.contextDirty);
		if (ImGui::Button("Save")) Save();
		EditorUI::Tooltip(WithShortcut("Writes the open action and context to their files; the game uses them at once (even while it plays)", "Save Scene").c_str());
		ImGui::SameLine();
		if (ImGui::Button("Revert")) Revert();
		EditorUI::Tooltip("Back to the files (Undo brings the changes back).");
		ImGui::EndDisabled();
		ImGui::SameLine();
		ImGui::BeginDisabled(_state.undo.empty());
		if (ImGui::Button("Undo")) Undo();
		EditorUI::Tooltip(WithShortcut("Undoes the last change", "Undo").c_str());
		ImGui::EndDisabled();
		ImGui::SameLine();
		ImGui::BeginDisabled(_state.redo.empty());
		if (ImGui::Button("Redo")) Redo();
		EditorUI::Tooltip(WithShortcut("Does again what Undo undid", "Redo").c_str());
		ImGui::EndDisabled();
		ImGui::SameLine();
		ImGui::TextDisabled("|");
		ImGui::SameLine();
		bool _test = _state.test;
		if (ImGui::Checkbox("Test", &_test))
		{
			_state.test = _test;
			_state.previewDirty = true;
		}
		EditorUI::Tooltip(WithShortcut("Reads the real keyboard, mouse and pads through the open context as edited (saved or not) and shows the actions below. "
			"Only a test player: the game is not affected", "Input: Test").c_str());
		ImGui::SameLine();
		if (ImGui::Button("Debugger")) OpenInputDebugger();
		EditorUI::Tooltip("Opens the Input Debugger: devices, players, contexts and actions of the game while it plays.");
	}

	void HandleShortcuts()
	{
		State& _state = Get();
		if (_state.capturing) return;
		if (Shortcuts::Pressed("Save Scene") && (_state.actionDirty || _state.contextDirty)) Save();
		if (Shortcuts::Pressed("Undo")) Undo();
		if (Shortcuts::Pressed("Redo") || Shortcuts::Pressed("Redo (second key)")) Redo();
		if (Shortcuts::Pressed("Input: Test"))
		{
			_state.test = !_state.test;
			_state.previewDirty = true;
		}
		if (_state.doc.contextName.empty()) return;
		const int _binding = _state.doc.binding;
		const bool _hasBinding = _binding >= 0 && _binding < static_cast<int>(_state.doc.context.bindings.size());
		if (Shortcuts::Pressed("Input: Add Binding")) AddBinding(_state.doc.actionName);
		if (_hasBinding && Shortcuts::Pressed("Input: Capture")) StartCapture(_binding);
		if (_hasBinding && Shortcuts::Pressed("Delete Selection")) DeleteBinding(_binding);
		if (_hasBinding && Shortcuts::Pressed("Duplicate")) DuplicateBinding(_binding);
	}
}

namespace Krampus::InputMapping
{
	State& Get()
	{
		static State _state;
		return _state;
	}

	void PushUndo(const std::string& _key)
	{
		State& _state = Get();
		const double _now = ImGui::GetTime();
		if (!_key.empty() && _key == _state.lastKey && _now - _state.lastKeyTime < 1.0)
		{
			_state.lastKeyTime = _now;
			return;
		}
		_state.lastKey = _key;
		_state.lastKeyTime = _now;
		_state.undo.push_back(_state.doc);
		if (_state.undo.size() > MAX_UNDO) _state.undo.erase(_state.undo.begin());
		_state.redo.clear();
	}

	void Changed()
	{
		State& _state = Get();
		const Document& _doc = _state.doc;
		// Unsaved: differs from the file (so an undo back to the file is clean again).
		_state.actionDirty = false;
		if (!_doc.actionName.empty())
		{
			const std::shared_ptr<const InputAction> _file = InputAssets::GetAction(_doc.actionName);
			_state.actionDirty = !_file || _file->Encode() != _doc.action.Encode();
		}
		_state.contextDirty = false;
		if (!_doc.contextName.empty())
		{
			const std::shared_ptr<const InputContext> _file = InputAssets::GetContext(_doc.contextName);
			_state.contextDirty = !_file || _file->Encode() != _doc.context.Encode();
		}
		_state.previewDirty = true;
	}

	void RequestOpenAction(const std::string& _name)
	{
		State& _state = Get();
		if (_name == _state.doc.actionName)
		{
			_state.doc.focus = Focus::Action;
			return;
		}
		if (_state.actionDirty)
		{
			_state.pendingAction = _name;
			_state.askDiscard = true;
			return;
		}
		LoadAction(_name);
	}

	void RequestOpenContext(const std::string& _name)
	{
		State& _state = Get();
		if (_name == _state.doc.contextName) return;
		if (_state.contextDirty)
		{
			_state.pendingContext = _name;
			_state.askDiscard = true;
			return;
		}
		LoadContext(_name);
	}

	void DuplicateOpen(const bool _action)
	{
		State& _state = Get();
		if (_action && !_state.doc.actionName.empty())
		{
			InputAction _copy = _state.doc.action;
			_copy.name = FreeName(_state.doc.actionName, ActionExists);
			if (InputAssets::SaveAction(_copy)) LoadAction(_copy.name);	// the original's changes stay in Undo
		}
		else if (!_action && !_state.doc.contextName.empty())
		{
			InputContext _copy = _state.doc.context;
			_copy.name = FreeName(_state.doc.contextName, ContextExists);
			if (InputAssets::SaveContext(_copy)) LoadContext(_copy.name);
		}
	}

	InputManager* GetInputManager(EditorContext& _context)
	{
		return _context.engine ? _context.engine->GetInputManager() : nullptr;
	}
}

namespace Krampus
{
	bool InputMappingEditorFocused()
	{
		return InputMapping::Get().open && InputMapping::Get().focused;
	}

	void SaveInputMappingChanges()
	{
		State& _state = Get();
		if (!_state.actionDirty && !_state.contextDirty) return;
		if (Save()) LOG_MSG("Input Mapping Editor: unsaved changes saved before the reload");
		else LOG_WARNING("Input Mapping Editor: the changes could not be saved");
	}

	void OpenInputMappingEditor(const std::string& _action, const std::string& _context)
	{
		Get().open = true;
		ImGui::SetWindowFocus("###Input Mapping Editor");
		if (!_action.empty()) RequestOpenAction(_action);
		if (!_context.empty()) RequestOpenContext(_context);
	}

	void DrawInputMappingEditor(EditorContext& _context)
	{
		State& _state = Get();
		_state.focused = false;
		if (!_state.open)
		{
			_state.test = false;
			_state.capturing = false;
			_state.preview.reset();
			return;
		}

		ImGui::SetNextWindowSize(ImVec2(1250.f, 720.f), ImGuiCond_FirstUseEver);
		const bool _dirty = _state.actionDirty || _state.contextDirty;
		const std::string _title = std::string("Input Mapping Editor") + (_dirty ? " *" : "") + "###Input Mapping Editor";
		bool _open = true;
		if (!ImGui::Begin(_title.c_str(), &_open))
		{
			ImGui::End();
			return;
		}
		if (!_open)
		{
			// Closing with unsaved changes: asked first.
			if (_dirty)
			{
				_state.askClose = true;
				_state.pendingAction.clear();
				_state.pendingContext.clear();
			}
			else _state.open = false;
		}
		_state.focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
		if (_state.focused) HandleShortcuts();

		DrawToolbar();
		const float _previewHeight = _state.test ? 230.f : 0.f;
		ImGui::BeginChild("InputTop", ImVec2(0.f, -_previewHeight));
		ImGui::BeginChild("InputLeft", ImVec2(230.f, 0.f), ImGuiChildFlags_ResizeX);
		DrawLists();
		ImGui::EndChild();
		ImGui::SameLine();
		ImGui::BeginChild("InputMiddle", ImVec2(-360.f, 0.f), ImGuiChildFlags_Borders);
		DrawContextPanel(_context);
		ImGui::EndChild();
		ImGui::SameLine();
		ImGui::BeginChild("InputRight", ImVec2(0.f, 0.f), ImGuiChildFlags_Borders);
		DrawInspector(_context);
		ImGui::EndChild();
		ImGui::EndChild();
		if (_state.test)
		{
			ImGui::BeginChild("InputPreview", ImVec2(0.f, 0.f), ImGuiChildFlags_Borders);
			DrawPreview(_context);
			ImGui::EndChild();
		}
		else _state.preview.reset();

		DrawFilePopups();
		DrawUnsavedPopup();
		DrawCapturePopup(_context);
		ImGui::End();
	}
}
