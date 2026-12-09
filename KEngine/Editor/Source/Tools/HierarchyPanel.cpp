#include "OutlinerPanel.h"
#include "EditorScene.h"
#include "EditorPanels.h"
#include "EditorWidgets.h"
#include "EditorNotifications.h"
#include "Reflection/Reflection.h"
#include "Shortcuts.h"
#include "EditorAssets.h"
#include "EditorTheme.h"
#include "Actors/Actor.h"
#include "UI/Widgets/Widget.h"
#include <imgui.h>
#include <imgui_internal.h>

// The World Outliner: the rows of OutlinerTree.cpp drawn with a clipper (only the visible ones cost), their clicks, drags and
// renames. The menus are in OutlinerMenus.cpp. Every change is applied after the rows are drawn (Panel::deferred).

using namespace Krampus;
using namespace Krampus::Outliner;

Outliner::Panel Outliner::panel;

const OutlinerSettings& Outliner::Prefs()
{
	static const OutlinerSettings DEFAULTS;	// only read: no resource behind it
	return panel.prefs ? *panel.prefs : DEFAULTS;
}

float Outliner::RowHeight() { return ImGui::GetTextLineHeight() + Prefs().rowPadding; }
float Outliner::IndentWidth() { return ImGui::GetTextLineHeight() * Prefs().indentation + 2.f; }

namespace
{
	Panel& state = Outliner::panel;


	// ---- Icons: symbols of the editor font (it only has 2190-21FF and 2500-26FF), the folder is drawn.

	void DrawFolderGlyph(ImDrawList* _draw, const ImVec2& _min, const float& _size, const ImU32& _color, const bool& _open)
	{
		const float _w = _size, _h = _size * 0.72f, _y = _min.y + (_size - _h) * 0.5f;
		_draw->AddRectFilled(ImVec2(_min.x, _y), ImVec2(_min.x + _w * 0.45f, _y + _h * 0.3f), _color, 1.5f);	// the tab
		if (_open) _draw->AddRect(ImVec2(_min.x, _y + _h * 0.18f), ImVec2(_min.x + _w, _y + _h), _color, 1.5f, 0, 1.5f);
		else _draw->AddRectFilled(ImVec2(_min.x, _y + _h * 0.18f), ImVec2(_min.x + _w, _y + _h), _color, 1.5f);
	}

	ImU32 FolderTint(Level& _level, const std::string& _path)
	{
		const Color _color = FolderColor(_level, _path);
		if (_color.a == 0 || !Prefs().showFolderColors) return EditorTheme::GetU32(EditorTheme::Custom::OutlinerFolder);
		return IM_COL32(_color.r, _color.g, _color.b, 255);
	}

	// What the actor is, from its components; the same hue for every actor of a class.
	void DrawActorIcon(Actor* _actor, const bool& _dim)
	{
		const char* _glyph = "\xE2\x97\x8F";	// a dot
		for (const auto& _component : _actor->GetComponents())
		{
			const std::string _class = _component->ClassName();
			if (_class.find("Camera") != std::string::npos)			{ _glyph = "\xE2\x97\x8E"; break; }	// a bullseye
			if (_class.find("Light") != std::string::npos)			{ _glyph = "\xE2\x98\x80"; break; }	// a sun
			if (_class.find("Sound") != std::string::npos)			{ _glyph = "\xE2\x99\xAA"; break; }	// a note
			if (_class.find("Particle") != std::string::npos)		{ _glyph = "\xE2\x98\x84"; break; }	// a comet
			if (_class.find("Sprite") != std::string::npos)			_glyph = "\xE2\x96\xA0";			// a square, unless something above follows
		}
		const float _hue = static_cast<float>(std::hash<std::string>{}(std::string(_actor->ClassName())) % 360) / 360.f;
		ImGui::TextColored(ImColor::HSV(_hue, 0.45f, 0.95f, _dim ? 0.4f : 1.f), "%s", EditorTheme::Symbol(_glyph, "-"));
	}

	// ---- Rows

	std::string RowName(EditorContext& _context, const Row& _row)
	{
		switch (_row.kind)
		{
		case RowKind::Scene:
		{
			const std::string _name = _context.scenePath.empty() ? std::string("Untitled scene") : _context.scenePath.stem().string();
			return _context.SceneDirty() ? _name + " *" : _name;
		}
		case RowKind::Folder:	return FolderLeaf(_row.folder);
		case RowKind::Actor:	return _row.actor->GetName();
		case RowKind::Hud:		return "HUD";
		case RowKind::Widget:	return _row.widget->GetName();
		}
		return "";
	}

	bool RowSelected(EditorContext& _context, const Row& _row)
	{
		switch (_row.kind)
		{
		case RowKind::Folder:	return state.selectedFolder == _row.folder;
		case RowKind::Actor:	return _context.IsSelected(_row.actor);
		case RowKind::Widget:	return _context.selectedWidget == _row.widget;
		default:				return false;
		}
	}

	// The name, the letters the search found in the theme's match color.
	void DrawName(const std::string& _name, const ImVec4& _color, const bool& _highlight)
	{
		const std::vector<bool> _mask = _highlight ? NameHighlight(state.view.query, _name) : std::vector<bool>();
		if (std::find(_mask.begin(), _mask.end(), true) == _mask.end())
		{
			ImGui::TextColored(_color, "%s", _name.c_str());
			return;
		}
		const ImVec4 _match = EditorTheme::Get(EditorTheme::Custom::OutlinerMatch);
		for (size_t _start = 0; _start < _name.size(); )
		{
			size_t _end = _start;
			while (_end < _name.size() && _mask[_end] == _mask[_start]) ++_end;
			if (_start > 0) ImGui::SameLine(0.f, 0.f);
			const std::string _part = _name.substr(_start, _end - _start);
			ImGui::TextColored(_mask[_start] ? _match : _color, "%s", _part.c_str());
			_start = _end;
		}
	}

	// A click: Ctrl adds or removes an actor, Shift selects the actors listed between the one the Inspector shows and it.
	void ClickRow(EditorContext& _context, const Row& _row)
	{
		state.clickedHere = true;
		if (_row.kind != RowKind::Folder) state.selectedFolder.clear();
		switch (_row.kind)
		{
		case RowKind::Actor:
		{
			const ImGuiIO& _io = ImGui::GetIO();
			if (_io.KeyCtrl) { _context.ToggleSelected(_row.actor); return; }
			if (_io.KeyShift && _context.selected)
			{
				const auto _index = [&](const Actor* _actor) -> int
				{
					for (size_t _i = 0; _i < state.tree.rows.size(); ++_i)
						if (state.tree.rows[_i].actor == _actor) return static_cast<int>(_i);
					return -1;
				};
				const int _from = _index(_context.selected), _to = _index(_row.actor);
				if (_from >= 0 && _to >= 0)
				{
					for (int _i = std::min(_from, _to); _i <= std::max(_from, _to); ++_i)
						if (Actor* _actor = state.tree.rows[_i].actor) _context.AddToSelection(_actor);
					_context.AddToSelection(_row.actor);	// the clicked one is shown in the Inspector
					return;
				}
			}
			_context.Select(_row.actor);
			LOG(VerbosityType::Verbose, "Outliner: selected actor " + _row.actor->GetName());
			return;
		}
		case RowKind::Widget:
			_context.Select(nullptr);
			_context.selectedWidget = _row.widget;
			LOG(VerbosityType::Verbose, "Outliner: selected widget " + _row.widget->GetName());
			return;
		case RowKind::Folder:
			_context.Select(nullptr);
			_context.selectedWidget = nullptr;
			state.selectedFolder = _row.folder;
			return;
		default:	// the scene and the HUD are not objects: a click there only clears the selection
			_context.Select(nullptr);
			_context.selectedWidget = nullptr;
			return;
		}
	}

	// The eye and the lock at the right of a line. Bright: set on this line. Dim: set on a parent or a folder above (the line's own
	// state is kept and comes back when that one is cleared). Faint: off.
	enum class ToggleState { Off, On, Inherited };

	bool ToggleButton(const char* _id, const float& _x, const ImVec2& _rowMin, const char* _glyph, const char* _fallback, const ToggleState& _state, const std::string& _tip)
	{
		const float _size = ImGui::GetTextLineHeight() + 4.f;
		ImGui::SetCursorScreenPos(ImVec2(_x, _rowMin.y + (RowHeight() - ImGui::GetTextLineHeight()) * 0.5f));
		ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.f, 0.f));
		ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.f, 0.f, 0.f, 0.f));
		ImVec4 _off = ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled);
		if (_state == ToggleState::Off) _off.w *= 0.45f;
		ImGui::PushStyleColor(ImGuiCol_Text, ToggleColor(_id, _state == ToggleState::On, ImGui::GetStyleColorVec4(ImGuiCol_Text), _off));
		const bool _clicked = ImGui::Button((std::string(EditorTheme::Symbol(_glyph, _fallback)) + _id).c_str(), ImVec2(_size, ImGui::GetTextLineHeight()));
		ImGui::PopStyleColor(2);
		ImGui::PopStyleVar();
		EditorUI::Tooltip(_tip.c_str());
		return _clicked;
	}

	float ToggleSize() { return ImGui::GetTextLineHeight() + 4.f; }
	float TogglesRight(const ImVec2& _rowMin, const float& _rowWidth) { return _rowMin.x + _rowWidth - ImGui::GetStyle().FramePadding.x; }

	const char* const EYE_OPEN		= "\xE2\x97\x89";	// a fisheye
	const char* const EYE_CLOSED	= "\xE2\x97\x8B";	// a circle
	const char* const LOCK			= "\xE2\x9A\xBF";

	const std::string HIDE_TIP = "Eye: hidden in the editor (not drawn nor picked in the Viewport, with what is below). The game still shows it: "
		"no component, physics or event changes. Saved in the scene.";
	const std::string LOCK_TIP = "Lock: not picked in the Viewport, no gizmo, arrows do not move it, and it cannot be dragged here. "
		"The Outliner still selects it; the Inspector and the menus still change it. The game ignores it. Saved in the scene.";
	const std::string INHERITED_TIP = "\n(Dim: set by a parent or a folder above; this line keeps its own setting.)";

	template <typename T>
	bool HiddenAbove(const T* _object)		// by a parent or, for an actor, by its folders
	{
		for (const T* _up = _object; _up; _up = _up->GetParent())
			if ((_up != _object && _up->editorHidden) || _up->editorFolderHidden) return true;
		return false;
	}

	template <typename T>
	bool LockedAbove(const T* _object)
	{
		for (const T* _up = _object; _up; _up = _up->GetParent())
			if ((_up != _object && _up->editorLocked) || _up->editorFolderLocked) return true;
		return false;
	}

	ToggleState StateOf(const bool& _own, const bool& _above) { return _own ? ToggleState::On : _above ? ToggleState::Inherited : ToggleState::Off; }

	template <typename T>
	void DrawToggles(EditorContext& _context, T* _object, const ImVec2& _rowMin, const float& _rowWidth)
	{
		const auto _flip = [&_context, _object](Bool& _value, const std::string& _label)
			{
				state.deferred.push_back([&_context, _label, &_value]()
					{
						_context.history.Record(_context, _label);
						_value = !_value;
						LOG(VerbosityType::Log, "Outliner: " + _label);
					});
			};
		const float _right = TogglesRight(_rowMin, _rowWidth), _size = ToggleSize();
		const bool _hiddenAbove = HiddenAbove(_object), _lockedAbove = LockedAbove(_object);
		if (ToggleButton("##hidden", _right - _size * 2.f, _rowMin, _object->editorHidden || _hiddenAbove ? EYE_CLOSED : EYE_OPEN, "H",
			StateOf(_object->editorHidden, _hiddenAbove), HIDE_TIP + (_hiddenAbove ? INHERITED_TIP : "")))
			_flip(_object->editorHidden, (_object->editorHidden ? "Show " : "Hide ") + _object->GetName());
		if (ToggleButton("##locked", _right - _size, _rowMin, LOCK, "L", StateOf(_object->editorLocked, _lockedAbove), LOCK_TIP + (_lockedAbove ? INHERITED_TIP : "")))
			_flip(_object->editorLocked, (_object->editorLocked ? "Unlock " : "Lock ") + _object->GetName());
	}

	void DrawFolderToggles(EditorContext& _context, Level& _level, const std::string& _path, const ImVec2& _rowMin, const float& _rowWidth)
	{
		const Level::EditorFolder* _entry = FindFolder(_level, _path, false);
		const bool _hidden = _entry && _entry->hidden, _locked = _entry && _entry->locked;
		const std::string _parent = FolderParent(_path);
		const bool _hiddenAbove = FolderHidden(_level, _parent), _lockedAbove = FolderLocked(_level, _parent);
		const float _right = TogglesRight(_rowMin, _rowWidth), _size = ToggleSize();
		if (ToggleButton("##hidden", _right - _size * 2.f, _rowMin, _hidden || _hiddenAbove ? EYE_CLOSED : EYE_OPEN, "H", StateOf(_hidden, _hiddenAbove),
			"Hides every actor of this folder and of its subfolders in the editor. Their own eyes are kept: opening this one brings each back as it was."
			+ (_hiddenAbove ? INHERITED_TIP : "")))
			state.deferred.push_back([&_context, &_level, _path, _hidden]() { SetFolderFlag(_context, _level, _path, true, !_hidden); });
		if (ToggleButton("##locked", _right - _size, _rowMin, LOCK, "L", StateOf(_locked, _lockedAbove),
			"Locks every actor of this folder and of its subfolders (see the lock of an actor). Their own locks are kept." + (_lockedAbove ? INHERITED_TIP : "")))
			state.deferred.push_back([&_context, &_level, _path, _locked]() { SetFolderFlag(_context, _level, _path, false, !_locked); });
	}

	void DrawRow(EditorContext& _context, Level& _level, const int& _index)
	{
		const Row _row = state.tree.rows[_index];	// a copy: a menu may start a rename that keeps it
		const std::string _name = RowName(_context, _row);
		const bool _selected = RowSelected(_context, _row);
		const ImVec2 _rowMin = ImGui::GetCursorScreenPos();
		const float _rowWidth = ImGui::GetContentRegionAvail().x;
		const float _rowH = RowHeight();

		ImGui::PushID(_index);
		// The backgrounds are drawn here, fading (OutlinerMotion.cpp); the Selectable only takes the clicks.
		DrawRowBackground(_row, _rowMin, ImVec2(_rowMin.x + _rowWidth, _rowMin.y + _rowH), _selected);
		ImGui::PushStyleVar(ImGuiStyleVar_SelectableTextAlign, ImVec2(0.f, 0.5f));
		ImGui::PushStyleColor(ImGuiCol_Header, ImVec4(0.f, 0.f, 0.f, 0.f));
		ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ImVec4(0.f, 0.f, 0.f, 0.f));
		ImVec4 _pressed = ImGui::GetStyleColorVec4(ImGuiCol_HeaderActive);
		_pressed.w *= 0.5f;
		ImGui::PushStyleColor(ImGuiCol_HeaderActive, _pressed);
		ImGui::Selectable("##row", _selected, ImGuiSelectableFlags_SpanAvailWidth | ImGuiSelectableFlags_AllowOverlap | ImGuiSelectableFlags_AllowDoubleClick, ImVec2(0.f, _rowH));
		ImGui::PopStyleColor(3);
		ImGui::PopStyleVar();

		const float _indentX = _rowMin.x + ImGui::GetStyle().FramePadding.x + _row.depth * IndentWidth();
		const float _arrowW = ImGui::GetFontSize();
		const float _mouseX = ImGui::GetIO().MousePos.x;
		const bool _onArrow = _row.hasChildren && _mouseX >= _indentX - 2.f && _mouseX < _indentX + _arrowW + 2.f;
		if (ImGui::IsItemClicked(ImGuiMouseButton_Left))
		{
			if (_onArrow) ToggleOpen(_row, !_row.open);
			else if (!ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
			{
				// A press on one of several selected actors may start dragging them all: it selects it alone only on release.
				const ImGuiIO& _io = ImGui::GetIO();
				if (_row.kind == RowKind::Actor && _selected && _context.selection.size() > 1 && !_io.KeyCtrl && !_io.KeyShift) state.pendingClick = _row.actor;
				else ClickRow(_context, _row);
			}
		}
		if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && !_onArrow)
		{
			if (_row.kind == RowKind::Actor) { if (Prefs().focusOnDoubleClick) _context.focusRequested = true; }	// the Viewport frames the selection
			else if (_row.hasChildren && _row.kind != RowKind::Widget) ToggleOpen(_row, !_row.open);
		}
		const float _nameRight = ColumnsLeft(_context, _rowMin, _rowWidth);
		if ((_row.kind == RowKind::Actor || _row.kind == RowKind::Widget) && _mouseX < _nameRight)
			if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) EditorUI::ShowTooltip(_row.actor ? ("Class " + std::string(_row.actor->ClassName())).c_str() : ("Widget class " + std::string(ClassNameOf(*_row.widget))).c_str());

		DragAndDrop(_context, _level, _row, _rowMin, _rowWidth);
		if (_row.actor && state.pendingClick == _row.actor && ImGui::IsMouseReleased(ImGuiMouseButton_Left))
		{
			if (ImGui::IsItemHovered()) ClickRow(_context, _row);
			state.pendingClick = nullptr;
		}
		// Resting on a closed row while dragging opens it, to drop inside.
		if (_row.hasChildren && !_row.open && ImGui::GetDragDropPayload() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem))
		{
			const std::string _key = std::to_string(static_cast<int>(_row.kind)) + ":" + (_row.actor ? std::to_string(_row.actor->GetId()) : _row.widget ? std::to_string(_row.widget->GetId()) : _row.folder);
			if (_key != state.dragHoverKey || ImGui::GetFrameCount() - state.dragHoverFrame > 1) { state.dragHoverKey = _key; state.dragHoverStart = ImGui::GetTime(); }
			else if (Prefs().autoExpandDelay > 0.f && ImGui::GetTime() - state.dragHoverStart > Prefs().autoExpandDelay) { ToggleOpen(_row, true); state.dragHoverKey.clear(); }
			state.dragHoverFrame = ImGui::GetFrameCount();
		}
		RowMenu(_context, _level, _row);

		// The primary selection (the one the Inspector and the gizmo show): an accent bar at its left.
		ImDrawList* _draw = ImGui::GetWindowDrawList();
		if (_row.kind == RowKind::Actor && _row.actor == _context.selected)
			_draw->AddRectFilled(_rowMin, ImVec2(_rowMin.x + 2.f, _rowMin.y + _rowH), EditorTheme::GetU32(EditorTheme::Custom::Selection));

		const float _textY = _rowMin.y + (_rowH - ImGui::GetTextLineHeight()) * 0.5f;
		const bool _dim = (_row.actor && _row.actor->IsHiddenInEditor()) || (_row.widget && _row.widget->IsHiddenInEditor());
		if (_row.hasChildren)
			DrawOpenArrow(_row, ImVec2(_indentX, _textY), ImGui::GetColorU32(_onArrow && ImGui::IsItemHovered() ? ImGuiCol_Text : ImGuiCol_TextDisabled));

		float _x = _indentX + _arrowW;
		ImGui::SetCursorScreenPos(ImVec2(_x, _textY));
		switch (_row.kind)
		{
		case RowKind::Folder:	DrawFolderGlyph(_draw, ImVec2(_x, _textY), ImGui::GetTextLineHeight(), FolderTint(_level, _row.folder), _row.open); break;
		case RowKind::Actor:	if (Prefs().showActorIcons) DrawActorIcon(_row.actor, _dim); break;
		case RowKind::Scene:	ImGui::TextDisabled("%s", EditorTheme::Symbol("\xE2\x97\x86", "*")); break;	// a diamond
		case RowKind::Hud:		ImGui::TextDisabled("%s", EditorTheme::Symbol("\xE2\x96\xA3", "#")); break;	// a framed square
		case RowKind::Widget:	ImGui::TextColored(ImVec4(0.65f, 0.55f, 0.95f, _dim ? 0.4f : 1.f), "%s", EditorTheme::Symbol("\xE2\x96\xAD", "-")); break;	// a rectangle
		}
		if (_row.kind != RowKind::Actor || Prefs().showActorIcons) _x += ImGui::GetTextLineHeight() + ImGui::GetStyle().ItemSpacing.x;

		if (IsRenaming(_row))
			DrawRenameField(_context, _level, ImVec2(_x, _rowMin.y), std::max(_nameRight - _x, 40.f));
		else
		{
			ImGui::SetCursorScreenPos(ImVec2(_x, _textY));
			// Dimmed: hidden in the editor, or only there to show where a search match is.
			const ImVec4 _color = ImGui::GetStyleColorVec4(_dim || _row.context ? ImGuiCol_TextDisabled : ImGuiCol_Text);
			ImGui::PushClipRect(ImVec2(_x, _rowMin.y), ImVec2(std::max(_nameRight, _x), _rowMin.y + _rowH), true);	// the columns start there
			DrawName(_name, _color, !_row.context && (_row.kind == RowKind::Actor || _row.kind == RowKind::Widget));
			ImGui::PopClipRect();
			if (_row.kind == RowKind::Scene && _context.playing) { ImGui::SameLine(); ImGui::TextDisabled("(playing)"); }
		}

		DrawColumnCells(_context, _row, _rowMin, _rowWidth);
		if (_row.kind == RowKind::Actor) DrawToggles(_context, _row.actor, _rowMin, _rowWidth);
		else if (_row.kind == RowKind::Widget) DrawToggles(_context, _row.widget, _rowMin, _rowWidth);
		else if (_row.kind == RowKind::Folder) DrawFolderToggles(_context, _level, _row.folder, _rowMin, _rowWidth);

		ImGui::SetCursorScreenPos(ImVec2(_rowMin.x, _rowMin.y + _rowH));	// the next row
		ImGui::PopID();
	}

	// Selected elsewhere (the Viewport): opens what holds it and scrolls to it. A click here selects without moving the list.
	int RevealTarget(EditorContext& _context, Level& _level)
	{
		if (_context.selected != state.lastSelected)
		{
			if (!state.clickedHere && _context.selected && Prefs().revealSelection) state.revealId = _context.selected->GetId();
			state.lastSelected = _context.selected;
		}
		state.clickedHere = false;
		if (state.revealId == 0) return -1;

		Actor* _target = nullptr;
		for (const std::unique_ptr<Actor>& _actor : _level.GetActorManager().GetActors())
			if (_actor->GetId() == state.revealId) _target = _actor.get();
		if (!_target) { state.revealId = 0; return -1; }
		if (state.view.Filtering() && !Matches(state.view, *_target))
		{
			// Said once, the search is left as it is: the user decides whether to clear it.
			if (state.hiddenRevealId != _target->GetId())
			{
				const std::uint64_t _id = _target->GetId();
				Notify("\"" + _target->GetName() + "\" is selected but the search or the filters hide it in the Outliner", NotifyType::Info,
					{ { "Show It", "Clears the search and the filters, then shows the selection.", [_id]()
						{
							SetSearch("");
							state.view.filters = Filters();
							state.revealId = _id;
						} } });
			}
			state.hiddenRevealId = _target->GetId();
			state.revealId = 0;
			return -1;
		}

		Actor* _root = _target;
		for (Actor* _parent = _target->GetParent(); _parent; _parent = _parent->GetParent())
		{
			state.tree.closed.erase(_parent->GetId());
			_root = _parent;
		}
		for (std::string _folder = _root->editorFolder; !_folder.empty(); _folder = FolderParent(_folder))
			state.tree.closedFolders.erase(_folder);
		state.tree.sceneClosed = false;
		return 0;
	}
}

void Krampus::DrawHierarchyPanel(EditorContext& _context)
{
	if (!ImGui::Begin("Hierarchy")) { ImGui::End(); return; }

	Level* _level = _context.GetLevel();
	if (!_level) { ImGui::End(); return; }
	Level& _levelRef = *_level;
	state.prefs = _context.outlinerSettings;
	SyncViewMemory(_context);

	const bool _focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
	if (_focused && !ImGui::GetIO().WantTextInput)
	{
		if (Shortcuts::Pressed("Delete Selection"))
		{
			if (!state.selectedFolder.empty()) state.askDeleteFolder = state.selectedFolder;
			else DeleteSelection(_context);
		}
		if (Shortcuts::Pressed("Rename Actor"))
		{
			if (!state.selectedFolder.empty()) StartRenameFolder(state.selectedFolder);
			else if (_context.selected) StartRename(RowKind::Actor, _context.selected->GetId(), _context.selected->GetName());
			else if (_context.selectedWidget) StartRename(RowKind::Widget, _context.selectedWidget->GetId(), _context.selectedWidget->GetName());
		}
	}
	if (!state.selectedFolder.empty() && !FolderExists(_levelRef, state.selectedFolder)) state.selectedFolder.clear();	// undone

	if (!ImGui::IsMouseDown(ImGuiMouseButton_Left) && !ImGui::IsMouseReleased(ImGuiMouseButton_Left)) state.pendingClick = nullptr;	// released elsewhere

	// Esc while dragging: the drag stops, nothing is dropped.
	if (ImGui::GetDragDropPayload() && ImGui::IsKeyPressed(ImGuiKey_Escape, false))
	{
		ImGui::ClearDragDrop();
		ImGui::ClearActiveID();
		LOG(VerbosityType::Verbose, "Outliner: drag cancelled");
	}

	DrawHeader(_context, _levelRef);

	const bool _reveal = RevealTarget(_context, _levelRef) == 0;
	state.view.isSelected = [&_context](const IGameObject* _object)
		{
			return _object == _context.selectedWidget || _context.IsSelected(dynamic_cast<const Actor*>(_object));
		};
	BuildRows(state.tree, _levelRef, state.view);
	if (_focused) HandleKeyboard(_context, _levelRef);

	// The rows, in a child: the header and the status bar stay in place.
	const float _statusH = ImGui::GetTextLineHeightWithSpacing() + ImGui::GetStyle().ItemSpacing.y;
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(ImGui::GetStyle().ItemSpacing.x, 0.f));
	if (ImGui::BeginChild("##rows", ImVec2(0.f, -_statusH), ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollWithMouse))	// the wheel: UpdateScrolling
	{
		const float _rowH = RowHeight();
		UpdateScrolling(_rowH);
		if (_reveal)
		{
			for (size_t _i = 0; _i < state.tree.rows.size(); ++_i)
				if (const Actor* _actor = state.tree.rows[_i].actor; _actor && _actor->GetId() == state.revealId)
				{
					const float _y = static_cast<float>(_i) * _rowH, _top = ImGui::GetScrollY(), _height = ImGui::GetWindowHeight();
					if (_y < _top || _y + _rowH > _top + _height) ScrollTo(_y - (_height - _rowH) * 0.5f, true);
					break;
				}
			state.revealId = 0;	// shown, or not in the rows (a search is on): forgotten
		}
		if (state.scrollToRow >= 0)	// moved to from the keyboard: just enough scroll to see it
		{
			const float _y = static_cast<float>(state.scrollToRow) * _rowH, _top = ImGui::GetScrollY(), _height = ImGui::GetWindowHeight();
			if (_y < _top) ScrollTo(_y, false);	// at once: a held arrow must not lag behind
			else if (_y + _rowH > _top + _height) ScrollTo(_y + _rowH - _height, false);
			state.scrollToRow = -1;
		}
		if (state.restoreFrames > 0) { ScrollTo(state.restoreScroll, false); --state.restoreFrames; }	// the rows are laid out after a frame or two
		state.scroll = ImGui::GetScrollY();

		// Dragging near the top or the bottom scrolls, faster closer to the edge.
		if (ImGui::GetDragDropPayload() && ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem))
		{
			const float _edge = _rowH * 1.5f, _top = ImGui::GetWindowPos().y, _bottom = _top + ImGui::GetWindowHeight(), _y = ImGui::GetIO().MousePos.y;
			const float _speed = Prefs().autoScrollSpeed * ImGui::GetIO().DeltaTime;
			if (_y < _top + _edge) ImGui::SetScrollY(ImGui::GetScrollY() - _speed * (1.f - (_y - _top) / _edge));
			else if (_y > _bottom - _edge) ImGui::SetScrollY(ImGui::GetScrollY() + _speed * (1.f - (_bottom - _y) / _edge));
		}

		ImGuiListClipper _clipper;
		_clipper.Begin(static_cast<int>(state.tree.rows.size()), _rowH);
		while (_clipper.Step())
			for (int _i = _clipper.DisplayStart; _i < _clipper.DisplayEnd; ++_i)
				DrawRow(_context, _levelRef, _i);
		_clipper.End();

		if (state.view.Filtering() && state.tree.matches == 0)
		{
			ImGui::TextDisabled("Nothing matches the search and filters.");
			if (!state.search.empty())
			{
				if (ImGui::SmallButton("Clear Search")) SetSearch("");
				EditorUI::Tooltip("Empties the search field (the filters stay).");
				ImGui::SameLine();
			}
			if (state.view.filters.Any())
			{
				if (ImGui::SmallButton("Reset Filters")) state.view.filters = Filters();
				EditorUI::Tooltip("Removes every filter (the search stays).");
			}
		}

		// The space below the rows: drop here to move to the scene root, right click for the scene menu.
		const ImVec2 _rest = ImGui::GetContentRegionAvail();
		ImGui::InvisibleButton("##empty", ImVec2(std::max(_rest.x, 1.f), std::max(_rest.y, _rowH)));
		if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) { _context.Select(nullptr); _context.selectedWidget = nullptr; state.selectedFolder.clear(); state.clickedHere = true; }
		EmptyAreaDrop(_context, _levelRef);
		if (ImGui::BeginPopupContextItem("##emptyMenu")) { SceneMenuItems(_context, _levelRef, ""); ImGui::EndPopup(); }
	}
	ImGui::EndChild();
	ImGui::PopStyleVar();

	Outliner::DrawStatusBar(_context, _levelRef);
	DrawPopups(_context, _levelRef);
	DrawBatchRename(_context, _levelRef);
	DrawGroupPopup(_context, _levelRef);
	ImGui::End();

	// The changes asked while the rows were drawn.
	std::vector<std::function<void()>> _deferred;
	_deferred.swap(state.deferred);
	for (const std::function<void()>& _apply : _deferred) _apply();
}
