#include "CurveEditorInternal.h"
#include "EditorTools.h"
#include "EditorWidgets.h"
#include "EditorTheme.h"
#include "Shortcuts.h"
#include "Curves/CurveAssets.h"

using namespace Krampus;
using namespace Krampus::CurveEditor;

// Tools > Curve Editor: makes the curves of Content/Curves, like Unreal's UCurveFloat, UCurveVector and UCurveLinearColor.
// A script reads one through a property (KPROPERTY(CurveFloat, name); then name.GetFloatValue(time)); a saved curve is used at once.
// The graph and its mouse are in CurveEditorGraph.cpp, the details in CurveEditorPanels.cpp, what is done to the keys in CurveEditorKeys.cpp.

namespace
{
	const char* const MODE_NAMES[]		= { "Auto", "User", "Break", "Linear", "Constant" };
	const char* const MODE_SHORTCUTS[]	= { "Curve: Cubic Auto", "Curve: Cubic User", "Curve: Cubic Break", "Curve: Linear", "Curve: Constant" };
	const char* const MODE_HELP[]		=
	{
		"Cubic, Auto tangents: smooth, and flat on peaks and valleys (no overshoot).",
		"Cubic, User tangents: smooth, the slope is set by dragging the tangent handles.",
		"Cubic, Break tangents: the slopes before and after the key are set apart (a sharp corner).",
		"Linear: a straight line to the next key.",
		"Constant: keeps the value until the next key (steps).",
	};
	const char* const PRESETS[]			= { "Linear", "Ease In", "Ease Out", "Ease In Out", "Bell", "Step", "Sine (loops)", "Bounce", "Constant 1" };

	bool ValidName(const std::string& _name)
	{
		return !_name.empty() && _name.find_first_of("\\:*?\"<>|.") == std::string::npos && _name.back() != '/' && _name.front() != '/';
	}

	CurveKey Key(const float _time, const float _value, const CurveTangentMode _mode = CurveTangentMode::Auto, const float _arrive = 0.f, const float _leaving = 0.f,
		const CurveInterp _interp = CurveInterp::Cubic)
	{
		return CurveKey{ _time, _value, _interp, _mode, _arrive, _leaving };
	}

	// Curves from 0 to 1 over 0 to 1 (Sine and Step aside), to start from.
	RichCurve Preset(const int _index)
	{
		RichCurve _curve;
		std::vector<CurveKey>& _keys = _curve.keys;
		const CurveTangentMode USER = CurveTangentMode::User;
		switch (_index)
		{
		case 0:	_keys = { Key(0.f, 0.f, USER, 0.f, 0.f, CurveInterp::Linear), Key(1.f, 1.f, USER, 0.f, 0.f, CurveInterp::Linear) }; break;
		case 1:	_keys = { Key(0.f, 0.f, USER, 0.f, 0.f), Key(1.f, 1.f, USER, 2.f, 2.f) }; break;
		case 2:	_keys = { Key(0.f, 0.f, USER, 2.f, 2.f), Key(1.f, 1.f, USER, 0.f, 0.f) }; break;
		case 3:	_keys = { Key(0.f, 0.f), Key(1.f, 1.f) }; break;
		case 4:	_keys = { Key(0.f, 0.f), Key(0.5f, 1.f), Key(1.f, 0.f) }; break;
		case 5:	_keys = { Key(0.f, 0.f, USER, 0.f, 0.f, CurveInterp::Constant), Key(0.5f, 1.f, USER, 0.f, 0.f, CurveInterp::Constant), Key(1.f, 1.f, USER, 0.f, 0.f, CurveInterp::Constant) }; break;
		case 6:
		{
			// One period of a sine over 0..1, repeated forever.
			const float SLOPE = 6.2831853f;
			_keys = { Key(0.f, 0.f, USER, SLOPE, SLOPE), Key(0.25f, 1.f, USER), Key(0.5f, 0.f, USER, -SLOPE, -SLOPE), Key(0.75f, -1.f, USER), Key(1.f, 0.f, USER, SLOPE, SLOPE) };
			_curve.preInfinity = _curve.postInfinity = CurveExtrapolation::Cycle;
			break;
		}
		case 7:
		{
			// A ball that falls and bounces: parabolas between the landings (Break tangents: 2 x height / half length).
			const float LANDINGS[] = { 0.3636f, 0.7273f, 0.9091f, 1.f };
			_keys.push_back(Key(0.f, 0.f, USER));
			float _previous = 0.f, _height = 1.f;
			for (int _i = 0; _i < 4; ++_i)
			{
				const float _arrive = 2.f * _height / (_i == 0 ? LANDINGS[0] : (LANDINGS[_i] - _previous) * 0.5f);
				_height = _i < 3 ? 0.25f / std::pow(4.f, static_cast<float>(_i)) : 0.f;
				const float _half = _i < 3 ? (LANDINGS[_i + 1] - LANDINGS[_i]) * 0.5f : 1.f;
				_keys.push_back(Key(LANDINGS[_i], 1.f, CurveTangentMode::Break, _arrive, -2.f * _height / _half));
				if (_i < 3) _keys.push_back(Key(LANDINGS[_i] + _half, 1.f - _height, USER));
				_previous = LANDINGS[_i];
			}
			break;
		}
		default: _keys = { Key(0.f, 1.f, USER), Key(1.f, 1.f, USER) }; break;
		}
		_curve.AutoSetTangents();
		return _curve;
	}

	// A new curve of a type: Float and Vector ease in out from 0 to 1, LinearColor white fading out (alpha 1 to 0).
	CurveAsset NewCurve(const CurveType _type)
	{
		CurveAsset _curve = CurveAsset::Make(_type);
		for (RichCurve& _channel : _curve.channels) _channel = Preset(_type == CurveType::LinearColor ? 8 : 3);
		if (_type == CurveType::LinearColor)
		{
			_curve.channels[3].keys = { Key(0.f, 1.f), Key(1.f, 0.f) };
			_curve.channels[3].AutoSetTangents();
		}
		return _curve;
	}

	void Load(const std::string& _name)
	{
		State& _state = Get();
		_state.current = _name;
		_state.channel = 0;
		_state.hidden.clear();
		Restore(CurveAssets::Get(_name));
		_state.dirty = false;
		_state.undo.clear();
		_state.redo.clear();
		_state.drag = Drag::None;
		_state.frameNext = true;
	}

	void RequestOpen(const std::string& _name)
	{
		State& _state = Get();
		if (_name == _state.current) return;
		if (_state.dirty)
		{
			_state.pendingOpen = _name;
			_state.askDiscard = true;
			return;
		}
		Load(_name);
	}

	bool Save()
	{
		State& _state = Get();
		if (_state.current.empty() || !CurveAssets::Save(_state.current, Snapshot())) return false;
		_state.dirty = false;
		return true;
	}

	void Undo()
	{
		State& _state = Get();
		if (_state.undo.empty()) return;
		_state.redo.push_back(Snapshot());
		Restore(_state.undo.back());
		_state.undo.pop_back();
		_state.dirty = true;
	}

	void Redo()
	{
		State& _state = Get();
		if (_state.redo.empty()) return;
		_state.undo.push_back(Snapshot());
		Restore(_state.redo.back());
		_state.redo.pop_back();
		_state.dirty = true;
	}

	// The mode the selected keys share, or Count when they differ (or none is selected).
	KeyMode SelectedMode()
	{
		State& _state = Get();
		KeyMode _shared = KeyMode::Count;
		for (size_t _i = 0; _i < _state.edit.keys.size(); ++_i)
		{
			if (!_state.selected[_i]) continue;
			const CurveKey& _key = _state.edit.keys[_i];
			const KeyMode _mode = _key.interp == CurveInterp::Linear ? KeyMode::Linear : _key.interp == CurveInterp::Constant ? KeyMode::Constant
				: static_cast<KeyMode>(static_cast<int>(_key.tangentMode));
			if (_shared != KeyMode::Count && _shared != _mode) return KeyMode::Count;
			_shared = _mode;
		}
		return _shared;
	}

	std::string WithShortcut(const std::string& _help, const char* _action)
	{
		const std::string _keys = Shortcuts::Text(_action);
		return _keys.empty() ? _help : _help + " (" + _keys + ")";
	}

	// ---- Panels

	void DrawCurveList()
	{
		State& _state = Get();
		ImGui::TextUnformatted("Curves (Content/Curves)");
		ImGui::SetNextItemWidth(-FLT_MIN);
		ImGui::InputTextWithHint("##new", "New curve name", _state.newName, sizeof(_state.newName));
		EditorUI::Tooltip("Name of the new curve (letters, digits, _ ; a folder with /: Enemies/JumpHeight).");
		ImGui::SetNextItemWidth(-60.f);
		if (ImGui::BeginCombo("##newType", CurveAsset::NameOf(_state.newType)))
		{
			for (const CurveType _type : { CurveType::Float, CurveType::Vector, CurveType::LinearColor })
				if (ImGui::Selectable(CurveAsset::NameOf(_type), _state.newType == _type)) _state.newType = _type;
			ImGui::EndCombo();
		}
		EditorUI::Tooltip("Float: one value (CurveFloat). Vector: X and Y (CurveVector). LinearColor: R G B A from 0 to 1, a gradient (CurveLinearColor).");
		ImGui::SameLine();
		const std::string _newName = _state.newName;
		ImGui::BeginDisabled(!ValidName(_newName) || CurveAssets::Exists(_newName));
		if (ImGui::Button("Create", ImVec2(-FLT_MIN, 0.f)) && CurveAssets::Save(_newName, NewCurve(_state.newType)))
		{
			RequestOpen(_newName);
			_state.newName[0] = 0;
		}
		ImGui::EndDisabled();
		ImGui::SetItemTooltip("A new curve of the type on the left (ease in out from 0 to 1; a color: white fading out), to change with the keys or a preset");

		ImGui::BeginChild("CurveList", ImVec2(0.f, -ImGui::GetFrameHeightWithSpacing() * 2.f), ImGuiChildFlags_Borders);
		for (const std::string& _name : CurveAssets::List())
		{
			const bool _current = _name == _state.current;
			if (ImGui::Selectable((_name + (_current && _state.dirty ? " *" : "")).c_str(), _current)) RequestOpen(_name);
			const CurveType _type = CurveAssets::Get(_name).type;
			if (_type != CurveType::Float)
			{
				const char* _typeName = CurveAsset::NameOf(_type);
				ImGui::SameLine(ImGui::GetContentRegionMax().x - ImGui::CalcTextSize(_typeName).x);
				ImGui::TextDisabled("%s", _typeName);
			}
		}
		if (CurveAssets::List().empty()) ImGui::TextDisabled("No curve yet: type a name above, then Create.");
		ImGui::EndChild();

		ImGui::BeginDisabled(_state.current.empty());
		if (ImGui::Button("Duplicate"))
		{
			std::string _copy = _state.current + "Copy";
			for (int _i = 2; CurveAssets::Exists(_copy); ++_i) _copy = _state.current + "Copy" + std::to_string(_i);
			if (CurveAssets::Save(_copy, Snapshot())) Load(_copy);
		}
		EditorUI::Tooltip("Saves the curve as it is now under a new name, and opens the copy.");
		ImGui::SameLine();
		if (ImGui::Button("Rename"))
		{
			std::snprintf(_state.renameTo, sizeof(_state.renameTo), "%s", _state.current.c_str());
			ImGui::OpenPopup("RenameCurve");
		}
		EditorUI::Tooltip("Gives the curve file another name (properties that use the old name must be given the new one).");
		ImGui::SameLine();
		if (ImGui::Button("Delete")) ImGui::OpenPopup("DeleteCurve");
		EditorUI::Tooltip("Deletes the curve file.");
		ImGui::EndDisabled();

		if (ImGui::BeginPopup("RenameCurve"))
		{
			ImGui::SetNextItemWidth(200.f);
			ImGui::InputText("##rename", _state.renameTo, sizeof(_state.renameTo));
			EditorUI::Tooltip("The new name of the curve.");
			const std::string _to = _state.renameTo;
			ImGui::BeginDisabled(!ValidName(_to) || CurveAssets::Exists(_to));
			if (ImGui::Button("Rename") && (!_state.dirty || Save()) && CurveAssets::Rename(_state.current, _to))
			{
				_state.current = _to;
				ImGui::CloseCurrentPopup();
			}
			ImGui::EndDisabled();
			ImGui::TextDisabled("Properties that use the old name must be given the new one");
			ImGui::EndPopup();
		}
		if (ImGui::BeginPopup("DeleteCurve"))
		{
			ImGui::Text("Delete \"%s\"? Properties that use it will give 0.", _state.current.c_str());
			if (ImGui::Button("Delete"))
			{
				CurveAssets::Delete(_state.current);
				_state.current.clear();
				Restore(CurveAsset());
				_state.dirty = false;
				ImGui::CloseCurrentPopup();
			}
			ImGui::SameLine();
			if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
			ImGui::EndPopup();
		}
	}

	void DrawToolbar()
	{
		State& _state = Get();
		ImGui::BeginDisabled(!_state.dirty);
		if (ImGui::Button("Save")) Save();
		EditorUI::Tooltip(WithShortcut("Writes the curve to its file; everything that uses it changes at once", "Save Scene").c_str());
		ImGui::SameLine();
		if (ImGui::Button("Revert")) Load(_state.current);
		EditorUI::Tooltip("Drops the changes since the last save.");
		ImGui::EndDisabled();
		ImGui::SameLine();
		ImGui::BeginDisabled(_state.undo.empty());
		if (ImGui::Button("Undo")) Undo();
		EditorUI::Tooltip(WithShortcut("Undoes the last change of the keys", "Undo").c_str());
		ImGui::EndDisabled();
		ImGui::SameLine();
		ImGui::BeginDisabled(_state.redo.empty());
		if (ImGui::Button("Redo")) Redo();
		EditorUI::Tooltip(WithShortcut("Does again what Undo undid", "Redo").c_str());
		ImGui::EndDisabled();

		ImGui::SameLine();
		ImGui::TextDisabled("|");
		ImGui::SameLine();
		DrawKeyTools(true);
	}

	void HandleShortcuts()
	{
		State& _state = Get();
		if (Shortcuts::Pressed("Save Scene") && _state.dirty) Save();
		if (Shortcuts::Pressed("Undo")) Undo();
		if (Shortcuts::Pressed("Redo") || Shortcuts::Pressed("Redo (second key)")) Redo();
		HandleKeyShortcuts();
	}
}

void CurveEditor::DrawKeyTools(const bool _presets)
{
	State& _state = Get();
	if (ImGui::Button("Frame")) Frame();
	EditorUI::Tooltip(WithShortcut("Fits the selected keys (or the whole curve) in the graph", "Focus Selection").c_str());
	ImGui::SameLine();
	ImGui::Checkbox("Snap", &_state.snap);
	EditorUI::Tooltip("Keys, new keys and the time cursor snap to the thin lines of the grid (zoom in for finer steps).");

	// The modes of the selected keys: the one they share is lit.
	ImGui::SameLine();
	ImGui::TextDisabled("|");
	const KeyMode _shared = SelectedMode();
	ImGui::BeginDisabled(SelectedCount() == 0);
	for (int _i = 0; _i < static_cast<int>(KeyMode::Count); ++_i)
	{
		ImGui::SameLine();
		const bool _lit = static_cast<int>(_shared) == _i;
		if (_lit) ImGui::PushStyleColor(ImGuiCol_Button, EditorTheme::Get(EditorTheme::Custom::Selection));
		if (ImGui::Button(MODE_NAMES[_i])) SetMode(static_cast<KeyMode>(_i));
		if (_lit) ImGui::PopStyleColor();
		EditorUI::Tooltip(WithShortcut(MODE_HELP[_i], MODE_SHORTCUTS[_i]).c_str());
	}
	ImGui::SameLine();
	if (ImGui::Button("Flatten")) FlattenTangents();
	EditorUI::Tooltip("Makes the tangents of the selected keys flat (slope 0).");
	ImGui::SameLine();
	if (ImGui::Button("Straighten")) StraightenTangents();
	EditorUI::Tooltip("Gives both sides of the selected keys the same slope (their average): no more corner.");
	ImGui::EndDisabled();

	if (_presets)
	{
		ImGui::SameLine();
		ImGui::TextDisabled("|");
		ImGui::SameLine();
		ImGui::SetNextItemWidth(120.f);
		if (ImGui::BeginCombo("##preset", "Preset...", ImGuiComboFlags_HeightLarge))
		{
			for (int _i = 0; _i < static_cast<int>(std::size(PRESETS)); ++_i)
				if (ImGui::Selectable(PRESETS[_i]))
				{
					PushUndo();
					_state.edit = Preset(_i);
					ClearSelection();
					_state.frameNext = true;
				}
			ImGui::EndCombo();
		}
		EditorUI::Tooltip("Replaces the keys of the channel being edited with ready-made ones (Undo brings them back).");
	}
	ImGui::SameLine();
	ImGui::Checkbox("Extrapolation", &_state.showExtrapolation);
	EditorUI::Tooltip("Shows the curve before its first key and after its last one (fainter), as the game reads it.");
	ImGui::SameLine();
	ImGui::Checkbox("All tangents", &_state.showAllTangents);
	EditorUI::Tooltip("Shows the tangent handles of every key, not only of the selected ones.");
}

void CurveEditor::HandleKeyShortcuts()
{
	State& _state = Get();
	if (Shortcuts::Pressed("Copy")) CopySelected();
	if (Shortcuts::Pressed("Paste")) PasteAt(_state.graphHovered ? _state.mouseTime : _state.scrubTime);
	if (Shortcuts::Pressed("Delete Selection")) DeleteSelected();
	if (Shortcuts::Pressed("Focus Selection")) Frame();
	if (Shortcuts::Pressed("Curve: Select All")) SelectAll();
	for (int _i = 0; _i < static_cast<int>(KeyMode::Count); ++_i)
		if (Shortcuts::Pressed(MODE_SHORTCUTS[_i])) SetMode(static_cast<KeyMode>(_i));
}

namespace Krampus
{
	CurveAsset DefaultCurve(CurveType _type)
	{
		return NewCurve(_type);
	}

	bool CurveEditorFocused()
	{
		return Get().open && Get().focused;
	}

	void SaveCurveEditorChanges()
	{
		State& _state = Get();
		if (!_state.dirty || _state.current.empty()) return;
		if (Save()) LOG_MSG("Curve Editor: unsaved changes of \"" + _state.current + "\" saved before the reload");
		else LOG_WARNING("Curve Editor: the changes of \"" + _state.current + "\" could not be saved");
	}

	void OpenCurveEditor(const std::string& _curve)
	{
		Get().open = true;
		ImGui::SetWindowFocus("###Curve Editor");	// the title shows the curve: the window is known by what follows ###
		if (!_curve.empty()) RequestOpen(_curve);
	}

	void DrawCurveEditor(EditorContext& _context)
	{
		State& _state = Get();
		_state.focused = false;
		if (!_state.open) return;

		ImGui::SetNextWindowSize(ImVec2(1150.f, 650.f), ImGuiCond_FirstUseEver);
		const std::string _title = std::string("Curve Editor") + (_state.current.empty() ? "" : " - " + _state.current + (_state.dirty ? " *" : "")) + "###Curve Editor";
		if (!ImGui::Begin(_title.c_str(), &_state.open))
		{
			ImGui::End();
			return;
		}
		_state.focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
		if (_state.focused && !_state.current.empty()) HandleShortcuts();

		ImGui::BeginChild("CurveLeft", ImVec2(220.f, 0.f), ImGuiChildFlags_ResizeX);
		DrawCurveList();
		ImGui::EndChild();
		ImGui::SameLine();

		ImGui::BeginChild("CurveMain", ImVec2(0.f, 0.f));
		if (_state.current.empty())
		{
			ImGui::TextDisabled("Pick a curve on the left, or create one.");
			ImGui::TextDisabled("A script uses it through a property:  KPROPERTY(CurveFloat, speedOverTime);");
			ImGui::TextDisabled("then reads it:  speedOverTime.GetFloatValue(time)");
			ImGui::TextDisabled("Vector curves:  KPROPERTY(CurveVector, path);  path.GetVectorValue(time)");
			ImGui::TextDisabled("Color curves:  KPROPERTY(CurveLinearColor, fade);  fade.GetColorValue(time)");
		}
		else
		{
			DrawToolbar();
			ImGui::BeginChild("CurveGraphArea", ImVec2(-290.f, 0.f));
			DrawGraph();
			ImGui::EndChild();
			ImGui::SameLine();
			ImGui::BeginChild("CurveDetails", ImVec2(0.f, 0.f));
			DrawDetails();
			ImGui::EndChild();
		}
		ImGui::EndChild();

		// Unsaved changes when another curve is opened.
		if (_state.askDiscard)
		{
			ImGui::OpenPopup("Unsaved curve");
			_state.askDiscard = false;
		}
		if (ImGui::BeginPopupModal("Unsaved curve", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
		{
			ImGui::Text("\"%s\" has changes that are not saved.", _state.current.c_str());
			if (ImGui::Button("Save"))
			{
				Save();
				Load(_state.pendingOpen);
				ImGui::CloseCurrentPopup();
			}
			ImGui::SameLine();
			if (ImGui::Button("Discard"))
			{
				Load(_state.pendingOpen);
				ImGui::CloseCurrentPopup();
			}
			ImGui::SameLine();
			if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
			ImGui::EndPopup();
		}

		(void)_context;
		ImGui::End();
	}
}
