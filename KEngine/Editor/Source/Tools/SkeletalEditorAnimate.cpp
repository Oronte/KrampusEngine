#include "SkeletalEditorInternal.h"
#include "EditorWidgets.h"
#include "EditorTheme.h"
#include "Core/TextAssets.h"
#include <filesystem>
#include <cmath>

using namespace Krampus;
using namespace Krampus::SkeletalEditor;
using namespace Krampus::SkeletalEditing;

// Skeletal Editor, Animate mode: the animation bar (which animation, play, time), the pose inspector (keys at the time cursor), and
// the panels under the viewport: dope sheet (every key, by bone), curves (the Curve Editor's widget on the picked bone's tracks),
// events. Every change of the pose is keyed at once (auto key): what is seen is what is saved.

namespace
{
	// The curves shown together: a property of the bone and its channels (a Vector curve shows X and Y, red and green).
	struct CurveGroup { const char* name; CurveType type; BoneChannel channels[2]; };
	const CurveGroup CURVE_GROUPS[] =
	{
		{ "Position", CurveType::Vector, { BoneChannel::X, BoneChannel::Y } },
		{ "Rotation", CurveType::Float, { BoneChannel::Rotation, BoneChannel::Rotation } },
		{ "Scale", CurveType::Vector, { BoneChannel::ScaleX, BoneChannel::ScaleY } },
		{ "Shear", CurveType::Float, { BoneChannel::Shear, BoneChannel::Shear } },
	};

	constexpr float ROW_HEIGHT = 20.f, NAME_WIDTH = 170.f, RULER_HEIGHT = 22.f;

	float Snap(const Instance& _instance, float _time)
	{
		const float _fps = std::max(1.f, _instance.animation.fps);
		return std::round(_time * _fps) / _fps;
	}

	bool IsSelected(const Instance& _instance, const KeyRef& _key)
	{
		return std::find(_instance.keys.begin(), _instance.keys.end(), _key) != _instance.keys.end();
	}

	bool HasKeyAt(const Instance& _instance, std::uint32_t _bone, BoneChannel _channel, float _time)
	{
		const int _t = FindTrack(_instance.animation, _bone, _channel);
		if (_t < 0) return false;
		for (const CurveKey& _k : _instance.animation.boneTracks[_t].curve.keys) if (std::fabs(_k.time - _time) < TIME_EPS) return true;
		return false;
	}

	// One line of the dope sheet: a bone (all its tracks), one of its channels, a slot track, the draw order or the events.
	struct DopeRow
	{
		std::string					label;
		int							depth	= 0;
		std::uint32_t				bone	= 0;
		bool						group	= false;	// a bone: its keys are the times of all its tracks
		std::vector<KeyRef>			keys;
	};

	std::vector<DopeRow> BuildRows(const Instance& _instance)
	{
		const SkeletalAnimation& _a = _instance.animation;
		const SkeletonAsset& _s = _instance.skeleton;
		std::vector<DopeRow> _rows;
		const auto _slotName = [&](std::uint32_t _id) { for (const SlotData& _slot : _s.slots) if (_slot.id == _id) return _slot.name; return std::string("slot ") + std::to_string(_id); };

		// Bones in skeleton order, then bones the skeleton no longer has.
		std::vector<std::uint32_t> _bones;
		for (const BoneData& _bone : _s.bones) _bones.push_back(_bone.id);
		for (const BoneTrack& _track : _a.boneTracks) if (std::find(_bones.begin(), _bones.end(), _track.bone) == _bones.end()) _bones.push_back(_track.bone);
		for (const std::uint32_t _id : _bones)
		{
			DopeRow _group;
			const int _index = _s.FindBoneById(_id);
			_group.label = _index >= 0 ? _s.bones[_index].name : "(missing bone " + std::to_string(_id) + ")";
			_group.bone = _id;
			_group.group = true;
			std::vector<DopeRow> _children;
			for (int _t = 0; _t < static_cast<int>(_a.boneTracks.size()); ++_t)
			{
				if (_a.boneTracks[_t].bone != _id) continue;
				DopeRow _row;
				_row.label = ChannelName(_a.boneTracks[_t].channel);
				_row.depth = 1;
				_row.bone = _id;
				for (int _k = 0; _k < static_cast<int>(_a.boneTracks[_t].curve.keys.size()); ++_k)
				{
					_row.keys.push_back({ Row::Bone, _t, _k });
					_group.keys.push_back({ Row::Bone, _t, _k });
				}
				_children.push_back(std::move(_row));
			}
			if (_children.empty()) continue;
			_rows.push_back(std::move(_group));
			if (std::find(_instance.expanded.begin(), _instance.expanded.end(), _id) != _instance.expanded.end())
				for (DopeRow& _child : _children) _rows.push_back(std::move(_child));
		}
		for (int _t = 0; _t < static_cast<int>(_a.attachmentTracks.size()); ++_t)
		{
			DopeRow _row;
			_row.label = _slotName(_a.attachmentTracks[_t].slot) + ": picture";
			for (int _k = 0; _k < static_cast<int>(_a.attachmentTracks[_t].keys.size()); ++_k) _row.keys.push_back({ Row::Attachment, _t, _k });
			_rows.push_back(std::move(_row));
		}
		for (int _t = 0; _t < static_cast<int>(_a.colorTracks.size()); ++_t)
		{
			DopeRow _row;
			_row.label = _slotName(_a.colorTracks[_t].slot) + ": color";
			for (int _k = 0; _k < static_cast<int>(_a.colorTracks[_t].keys.size()); ++_k) _row.keys.push_back({ Row::Color, _t, _k });
			_rows.push_back(std::move(_row));
		}
		if (!_a.drawOrder.keys.empty())
		{
			DopeRow _row;
			_row.label = "Draw order";
			for (int _k = 0; _k < static_cast<int>(_a.drawOrder.keys.size()); ++_k) _row.keys.push_back({ Row::DrawOrder, 0, _k });
			_rows.push_back(std::move(_row));
		}
		if (!_a.events.empty())
		{
			DopeRow _row;
			_row.label = "Events";
			for (int _k = 0; _k < static_cast<int>(_a.events.size()); ++_k) _row.keys.push_back({ Row::Event, 0, _k });
			_rows.push_back(std::move(_row));
		}
		return _rows;
	}

	// Keys of a row grouped by time (a bone row shows one diamond per time for all its channels).
	std::vector<std::pair<float, std::vector<KeyRef>>> ByTime(const Instance& _instance, const DopeRow& _row)
	{
		std::vector<std::pair<float, std::vector<KeyRef>>> _out;
		for (const KeyRef& _key : _row.keys)
		{
			const float _t = TimeOf(_instance.animation, _key);
			auto _it = std::find_if(_out.begin(), _out.end(), [&](const auto& _p) { return std::fabs(_p.first - _t) < TIME_EPS; });
			if (_it == _out.end()) _out.push_back({ _t, { _key } });
			else _it->second.push_back(_key);
		}
		return _out;
	}

	void DrawDopeTools(Instance& _instance)
	{
		const bool _any = !_instance.keys.empty();
		ImGui::BeginDisabled(!_any);
		if (ImGui::Button("Delete")) { ChangeAnimation(_instance); DeleteKeys(_instance.animation, _instance.keys); _instance.keys.clear(); }
		ImGui::SameLine();
		if (ImGui::Button("Copy")) _instance.clipboard = Copy(_instance.animation, _instance.keys);
		EditorUI::Tooltip("Copies the selected keys (Ctrl+C); Paste puts them at the time cursor.");
		ImGui::EndDisabled();
		ImGui::SameLine();
		ImGui::BeginDisabled(_instance.clipboard.empty);
		if (ImGui::Button("Paste")) { ChangeAnimation(_instance); _instance.keys = Paste(_instance.animation, _instance.clipboard, _instance.time); }
		ImGui::EndDisabled();
		ImGui::SameLine();
		ImGui::BeginDisabled(!_any);
		if (ImGui::Button("Duplicate")) { ChangeAnimation(_instance); _instance.keys = Duplicate(_instance.animation, _instance.keys); }
		EditorUI::Tooltip("Copies the selected keys one frame after the last of them (Ctrl+D).");
		ImGui::SameLine();
		if (ImGui::Button("Reverse")) { ChangeAnimation(_instance); _instance.keys = ReverseKeys(_instance.animation, _instance.keys); }
		EditorUI::Tooltip("Plays the selected keys backward, inside the time they cover.");
		ImGui::SameLine();
		if (ImGui::Button("Scale"))
		{
			float _start = TimeOf(_instance.animation, _instance.keys[0]);
			for (const KeyRef& _k : _instance.keys) _start = std::min(_start, TimeOf(_instance.animation, _k));
			ChangeAnimation(_instance);
			_instance.keys = ScaleKeys(_instance.animation, _instance.keys, _start, _instance.scaleFactor);
		}
		EditorUI::Tooltip("Stretches the time between the selected keys by the factor on the right, from the first of them.");
		ImGui::EndDisabled();
		ImGui::SameLine();
		ImGui::SetNextItemWidth(70.f);
		ImGui::DragFloat("##factor", &_instance.scaleFactor, 0.01f, 0.05f, 20.f, "x%.2f");
		ImGui::SameLine();
		if (ImGui::Button("Select all")) _instance.keys = AllKeys(_instance.animation);
		ImGui::SameLine();
		ImGui::TextDisabled("%d selected", static_cast<int>(_instance.keys.size()));
	}

	void DrawDopeSheet(Instance& _instance)
	{
		DrawDopeTools(_instance);
		const std::vector<DopeRow> _rows = BuildRows(_instance);
		ImGui::BeginChild("DopeSheet", ImVec2(0.f, 0.f), ImGuiChildFlags_Borders, ImGuiWindowFlags_NoScrollWithMouse);
		const ImVec2 _origin = ImGui::GetCursorScreenPos();
		const float _width = ImGui::GetContentRegionAvail().x;
		const float _height = std::max(RULER_HEIGHT + ROW_HEIGHT * static_cast<float>(_rows.size()) + 4.f, ImGui::GetContentRegionAvail().y);
		ImGui::InvisibleButton("DopeArea", ImVec2(_width, _height), ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonMiddle);
		const bool _hovered = ImGui::IsItemHovered(), _active = ImGui::IsItemActive();
		ImGuiIO& _io = ImGui::GetIO();
		ImDrawList* _draw = ImGui::GetWindowDrawList();

		const float _left = _origin.x + NAME_WIDTH;
		const auto _toX = [&](float _t) { return _left + (_t - _instance.dopeScroll) * _instance.dopeZoom; };
		const auto _toTime = [&](float _x) { return _instance.dopeScroll + (_x - _left) / _instance.dopeZoom; };
		const float _mouseTime = _toTime(_io.MousePos.x);

		// View: wheel zooms around the mouse, middle drag pans.
		if (_hovered && _io.MouseWheel != 0.f && _io.MousePos.x > _left)
		{
			_instance.dopeZoom = std::clamp(_instance.dopeZoom * (_io.MouseWheel > 0.f ? 1.15f : 1.f / 1.15f), 10.f, 5000.f);
			_instance.dopeScroll = _mouseTime - (_io.MousePos.x - _left) / _instance.dopeZoom;
		}
		if (_active && ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 0.f)) _instance.dopeScroll -= _io.MouseDelta.x / _instance.dopeZoom;

		const float _right = _origin.x + _width;
		_draw->PushClipRect(_origin, ImVec2(_right, _origin.y + _height), true);
		_draw->AddRectFilled(ImVec2(_left, _origin.y), ImVec2(_right, _origin.y + _height), IM_COL32(30, 30, 34, 255));
		// The animation's span, and frame ticks on the ruler.
		_draw->AddRectFilled(ImVec2(std::max(_left, _toX(0.f)), _origin.y), ImVec2(std::min(_right, _toX(_instance.animation.duration)), _origin.y + _height), IM_COL32(40, 40, 46, 255));
		const float _fps = std::max(1.f, _instance.animation.fps);
		float _step = 1.f / _fps;
		while (_step * _instance.dopeZoom < 8.f) _step *= 2.f;
		for (float _t = std::floor(_instance.dopeScroll / _step) * _step; _toX(_t) < _right; _t += _step)
		{
			if (_toX(_t) < _left) continue;
			const int _frame = static_cast<int>(std::round(_t * _fps));
			const bool _major = _frame % static_cast<int>(std::max(1.f, std::round(_fps / 2.f))) == 0;
			_draw->AddLine(ImVec2(_toX(_t), _origin.y + (_major ? 6.f : 14.f)), ImVec2(_toX(_t), _origin.y + RULER_HEIGHT), IM_COL32(120, 120, 130, 255));
			if (_major) _draw->AddText(ImVec2(_toX(_t) + 2.f, _origin.y), IM_COL32(160, 160, 170, 255), std::to_string(_frame).c_str());
		}

		// Rows: name on the left, keys on the right.
		int _hoverRow = -1, _hoverKey = -1;
		std::vector<std::vector<std::pair<float, std::vector<KeyRef>>>> _rowKeys(_rows.size());
		for (int _r = 0; _r < static_cast<int>(_rows.size()); ++_r)
		{
			const float _y = _origin.y + RULER_HEIGHT + _r * ROW_HEIGHT;
			const DopeRow& _row = _rows[_r];
			if (_r % 2) _draw->AddRectFilled(ImVec2(_origin.x, _y), ImVec2(_right, _y + ROW_HEIGHT), IM_COL32(255, 255, 255, 8));
			const bool _expanded = _row.group && std::find(_instance.expanded.begin(), _instance.expanded.end(), _row.bone) != _instance.expanded.end();
			const std::string _label = (_row.group ? (_expanded ? "v " : "> ") : "    ") + _row.label;
			_draw->AddText(ImVec2(_origin.x + 4.f + _row.depth * 10.f, _y + 3.f), _row.group ? IM_COL32(230, 230, 230, 255) : IM_COL32(170, 170, 180, 255), _label.c_str());
			_rowKeys[_r] = ByTime(_instance, _row);
			for (int _k = 0; _k < static_cast<int>(_rowKeys[_r].size()); ++_k)
			{
				const auto& [_time, _refs] = _rowKeys[_r][_k];
				const float _x = _toX(_time), _cy = _y + ROW_HEIGHT * 0.5f;
				if (_x < _left - 6.f || _x > _right + 6.f) continue;
				bool _selected = true;
				for (const KeyRef& _ref : _refs) _selected &= IsSelected(_instance, _ref);
				const bool _over = _hovered && std::fabs(_io.MousePos.x - _x) < 6.f && std::fabs(_io.MousePos.y - _cy) < ROW_HEIGHT * 0.5f;
				if (_over) { _hoverRow = _r; _hoverKey = _k; }
				const float _s = _row.group ? 5.5f : 4.5f;
				const ImU32 _color = _selected ? IM_COL32(255, 200, 80, 255) : (_over ? IM_COL32(255, 255, 255, 255) : (_row.group ? IM_COL32(200, 200, 210, 255) : IM_COL32(150, 170, 200, 255)));
				_draw->AddQuadFilled(ImVec2(_x, _cy - _s), ImVec2(_x + _s, _cy), ImVec2(_x, _cy + _s), ImVec2(_x - _s, _cy), _color);
			}
		}

		// Mouse: ruler scrubs; a key picks (Ctrl toggles) and drags; a label opens a bone; empty space draws a box.
		const bool _onRuler = _io.MousePos.y < _origin.y + RULER_HEIGHT;
		if (_hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
		{
			const int _row = static_cast<int>((_io.MousePos.y - _origin.y - RULER_HEIGHT) / ROW_HEIGHT);
			if (_onRuler && _io.MousePos.x >= _left) _instance.time = std::max(0.f, Snap(_instance, _mouseTime));
			else if (_io.MousePos.x < _left && _row >= 0 && _row < static_cast<int>(_rows.size()))
			{
				if (_rows[_row].group)
				{
					auto& _list = _instance.expanded;
					const auto _it = std::find(_list.begin(), _list.end(), _rows[_row].bone);
					if (_it == _list.end()) _list.push_back(_rows[_row].bone); else _list.erase(_it);
				}
				const int _bone = _instance.skeleton.FindBoneById(_rows[_row].bone);
				if (_bone >= 0 && _rows[_row].keys.size() && _rows[_row].keys[0].row == Row::Bone) { _instance.pick = Pick::Bone; _instance.picked = _bone; }
			}
			else if (_hoverKey >= 0)
			{
				const std::vector<KeyRef>& _refs = _rowKeys[_hoverRow][_hoverKey].second;
				bool _selected = true;
				for (const KeyRef& _ref : _refs) _selected &= IsSelected(_instance, _ref);
				if (_io.KeyCtrl)
				{
					for (const KeyRef& _ref : _refs)
					{
						auto _it = std::find(_instance.keys.begin(), _instance.keys.end(), _ref);
						if (_selected) { if (_it != _instance.keys.end()) _instance.keys.erase(_it); }
						else if (_it == _instance.keys.end()) _instance.keys.push_back(_ref);
					}
				}
				else if (!_selected) _instance.keys = _refs;
				_instance.keyDragging = true;
				_instance.keyDragStart = _mouseTime;
				_instance.keyDragApplied = 0.f;
				_instance.time = _rowKeys[_hoverRow][_hoverKey].first;
			}
			else
			{
				_instance.boxSelecting = true;
				_instance.boxStart = _io.MousePos;
			}
		}
		if (_active && ImGui::IsMouseDown(ImGuiMouseButton_Left))
		{
			if (_onRuler && !_instance.keyDragging && !_instance.boxSelecting && _io.MousePos.x >= _left) _instance.time = std::max(0.f, Snap(_instance, _mouseTime));
			if (_instance.keyDragging && !_instance.keys.empty())
			{
				const float _delta = Snap(_instance, _mouseTime - _instance.keyDragStart);
				if (std::fabs(_delta - _instance.keyDragApplied) > TIME_EPS)
				{
					ChangeAnimation(_instance, "dopeMove");
					_instance.keys = MoveKeys(_instance.animation, _instance.keys, _delta - _instance.keyDragApplied);
					_instance.keyDragApplied = _delta;
				}
			}
			if (_instance.boxSelecting)
			{
				_draw->AddRectFilled(_instance.boxStart, _io.MousePos, IM_COL32(255, 200, 80, 30));
				_draw->AddRect(_instance.boxStart, _io.MousePos, IM_COL32(255, 200, 80, 160));
			}
		}
		if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
		{
			if (_instance.boxSelecting)
			{
				const ImVec2 _a(std::min(_instance.boxStart.x, _io.MousePos.x), std::min(_instance.boxStart.y, _io.MousePos.y));
				const ImVec2 _b(std::max(_instance.boxStart.x, _io.MousePos.x), std::max(_instance.boxStart.y, _io.MousePos.y));
				if (!_io.KeyCtrl) _instance.keys.clear();
				for (int _r = 0; _r < static_cast<int>(_rows.size()); ++_r)
				{
					const float _cy = _origin.y + RULER_HEIGHT + (_r + 0.5f) * ROW_HEIGHT;
					if (_cy < _a.y || _cy > _b.y) continue;
					for (const auto& [_time, _refs] : _rowKeys[_r])
						if (_toX(_time) >= _a.x && _toX(_time) <= _b.x)
							for (const KeyRef& _ref : _refs) if (!IsSelected(_instance, _ref)) _instance.keys.push_back(_ref);
				}
			}
			_instance.boxSelecting = false;
			_instance.keyDragging = false;
		}

		// The time cursor.
		const float _cursor = _toX(_instance.time);
		_draw->AddLine(ImVec2(_cursor, _origin.y), ImVec2(_cursor, _origin.y + _height), IM_COL32(255, 90, 90, 220), 1.5f);
		if (_rows.empty()) _draw->AddText(ImVec2(_left + 8.f, _origin.y + RULER_HEIGHT + 4.f), IM_COL32(170, 170, 170, 255), "No key yet: pick a bone and move it with the gizmo, or use Key in the inspector.");
		_draw->PopClipRect();
		ImGui::EndChild();
	}

	// The picked bone's tracks of one group, as a curve for the widget (a channel without track is an empty curve).
	CurveAsset GroupCurve(const Instance& _instance, std::uint32_t _bone, const CurveGroup& _group)
	{
		CurveAsset _asset = CurveAsset::Make(_group.type);
		for (int _c = 0; _c < static_cast<int>(_asset.channels.size()); ++_c)
		{
			const int _t = FindTrack(_instance.animation, _bone, _group.channels[_c]);
			if (_t >= 0) _asset.channels[_c] = _instance.animation.boneTracks[_t].curve;
		}
		return _asset;
	}

	void DrawCurves(Instance& _instance)
	{
		const int _bone = PickedBone(_instance);
		if (_instance.pick != Pick::Bone || _bone < 0)
		{
			ImGui::TextDisabled("Pick a bone to see its curves.");
			return;
		}
		const std::uint32_t _id = _instance.skeleton.bones[_bone].id;
		ImGui::SetNextItemWidth(120.f);
		if (ImGui::BeginCombo("##group", CURVE_GROUPS[_instance.curveGroup].name))
		{
			for (int _g = 0; _g < static_cast<int>(std::size(CURVE_GROUPS)); ++_g)
				if (ImGui::Selectable(CURVE_GROUPS[_g].name, _g == _instance.curveGroup)) _instance.curveGroup = _g;
			ImGui::EndCombo();
		}
		EditorUI::Tooltip("The property of the bone shown: Position and Scale show X (red) and Y (green); pick the channel edited on the right.");
		ImGui::SameLine();

		const CurveGroup& _group = CURVE_GROUPS[_instance.curveGroup];
		CurveEditor::Scope _scope(_instance.curves);
		_instance.curves.onPushUndo = [&_instance]() { ChangeAnimation(_instance); };
		const CurveAsset _fromAnimation = GroupCurve(_instance, _id, _group);
		const bool _other = !_instance.curveReady || _instance.curveBone != _id || _instance.curveSynced.type != _group.type;
		if (_other || !(_fromAnimation == _instance.curveSynced))	// another bone, or the keys changed elsewhere (dope sheet, undo, gizmo)
		{
			CurveEditor::Restore(_fromAnimation);
			_instance.curveSynced = _fromAnimation;
			_instance.curveBone = _id;
			_instance.curveReady = true;
			if (_other) _instance.curves.frameNext = true;
		}
		_instance.curves.scrubTime = _instance.time;
		if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && _instance.curves.graphHovered && !ImGui::GetIO().WantTextInput)
			CurveEditor::HandleKeyShortcuts();
		CurveEditor::DrawKeyTools(false);
		ImGui::BeginChild("SkelCurveGraph", ImVec2(-280.f, 0.f));
		CurveEditor::DrawGraph();
		ImGui::EndChild();
		ImGui::SameLine();
		ImGui::BeginChild("SkelCurveDetails", ImVec2(0.f, 0.f));
		CurveEditor::DrawDetails();
		ImGui::EndChild();
		if (std::fabs(_instance.curves.scrubTime - _instance.time) > TIME_EPS) _instance.time = std::max(0.f, _instance.curves.scrubTime);

		// Keys changed in the widget: written back to the bone's tracks (a channel left without key loses its track).
		if (_instance.curves.dirty)
		{
			_instance.curves.dirty = false;
			const CurveAsset _edited = CurveEditor::Snapshot();
			for (int _c = 0; _c < static_cast<int>(_edited.channels.size()); ++_c)
			{
				const BoneChannel _channel = _group.channels[_c];
				int _t = FindTrack(_instance.animation, _id, _channel);
				if (_edited.channels[_c].keys.empty())
				{
					if (_t >= 0) _instance.animation.boneTracks.erase(_instance.animation.boneTracks.begin() + _t);
					continue;
				}
				if (_t < 0)
				{
					_instance.animation.boneTracks.push_back({ _id, _channel, {} });
					_t = static_cast<int>(_instance.animation.boneTracks.size()) - 1;
				}
				_instance.animation.boneTracks[_t].curve = _edited.channels[_c];
			}
			_instance.curveSynced = _edited;
			_instance.keys.clear();		// track indices may have moved
		}
		_instance.curves.onPushUndo = nullptr;
	}

	void DrawEvents(Instance& _instance)
	{
		SkeletalAnimation& _a = _instance.animation;
		if (ImGui::Button("Add event at the time cursor"))
		{
			ChangeAnimation(_instance);
			AnimationEvent _event;
			_event.time = std::clamp(_instance.time, 0.f, _a.duration);
			_event.name = "Event";
			_a.events.push_back(_event);
		}
		EditorUI::Tooltip("The game hears it through onAnimationEvent. Duration 0: once (Notify); more: a Begin and an End (Notify State).");
		if (!ImGui::BeginTable("Events", 5, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable)) return;
		ImGui::TableSetupColumn("Time");
		ImGui::TableSetupColumn("Duration");
		ImGui::TableSetupColumn("Name");
		ImGui::TableSetupColumn("Payload");
		ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 24.f);
		ImGui::TableHeadersRow();
		int _remove = -1;
		for (int _i = 0; _i < static_cast<int>(_a.events.size()); ++_i)
		{
			AnimationEvent& _event = _a.events[_i];
			ImGui::PushID(_i);
			ImGui::TableNextRow();
			const std::string _key = "event" + std::to_string(_i);
			ImGui::TableNextColumn();
			ImGui::SetNextItemWidth(-FLT_MIN);
			float _time = _event.time;
			if (ImGui::DragFloat("##time", &_time, 0.01f, 0.f, _a.duration, "%.3f s") && std::isfinite(_time)) { ChangeAnimation(_instance, _key + "t"); _event.time = std::clamp(_time, 0.f, _a.duration); }
			ImGui::TableNextColumn();
			ImGui::SetNextItemWidth(-FLT_MIN);
			float _duration = _event.duration;
			if (ImGui::DragFloat("##duration", &_duration, 0.01f, 0.f, 1000.f, "%.3f s") && std::isfinite(_duration)) { ChangeAnimation(_instance, _key + "d"); _event.duration = std::max(0.f, _duration); }
			ImGui::TableNextColumn();
			char _name[128];
			std::snprintf(_name, sizeof(_name), "%s", _event.name.c_str());
			ImGui::SetNextItemWidth(-FLT_MIN);
			if (ImGui::InputText("##name", _name, sizeof(_name)) && _name[0]) { ChangeAnimation(_instance, _key + "n"); _event.name = _name; }
			ImGui::TableNextColumn();
			char _payload[256];
			std::snprintf(_payload, sizeof(_payload), "%s", _event.payload.c_str());
			ImGui::SetNextItemWidth(-FLT_MIN);
			if (ImGui::InputText("##payload", _payload, sizeof(_payload))) { ChangeAnimation(_instance, _key + "p"); _event.payload = _payload; }
			ImGui::TableNextColumn();
			if (ImGui::SmallButton("x")) _remove = _i;
			ImGui::PopID();
		}
		ImGui::EndTable();
		if (_remove >= 0)
		{
			ChangeAnimation(_instance);
			_a.events.erase(_a.events.begin() + _remove);
			_instance.keys.clear();
		}
	}
}

void SkeletalEditor::KeyPose(Instance& _instance, int _bone, unsigned _channels, const std::string& _undoKey)
{
	if (_instance.animationName.empty() || _bone < 0 || _bone >= static_cast<int>(_instance.skeleton.bones.size())) return;
	ChangeAnimation(_instance, _undoKey);
	KeyBone(_instance.animation, _instance.skeleton.bones[_bone].id, _instance.time, _instance.preview.GetPose()[_bone], _channels);
}

void SkeletalEditor::AdvancePlayback(Instance& _instance, float _deltaTime)
{
	if (!_instance.playing || _instance.animationName.empty()) return;
	const float _duration = std::max(1e-3f, _instance.animation.duration);
	_instance.time += _deltaTime;
	if (_instance.time > _duration)
	{
		if (_instance.loop) _instance.time = std::fmod(_instance.time, _duration);
		else { _instance.time = _duration; _instance.playing = false; }
	}
}

void SkeletalEditor::DrawAnimationBar(Instance& _instance)
{
	// Which animation: the .kskanim files made for this skeleton.
	ImGui::SetNextItemWidth(200.f);
	if (ImGui::BeginCombo("##animation", _instance.animationName.empty() ? "(pick an animation)" : _instance.animationName.c_str()))
	{
		for (const std::string& _name : TextAssets::List(SkeletalAnimation::EXTENSION))
		{
			const std::shared_ptr<const SkeletalAnimation> _shared = SkeletalAnimation::Shared(_name);
			if (!_shared || _shared->skeleton != _instance.file) continue;
			if (ImGui::Selectable(_name.c_str(), _name == _instance.animationName)) OpenAnimation(_instance, _name);
		}
		ImGui::EndCombo();
	}
	EditorUI::Tooltip("The animations of this skeleton (their \"skeleton\" is this file).");
	ImGui::SameLine();
	ImGui::SetNextItemWidth(130.f);
	ImGui::InputTextWithHint("##newAnimation", "New animation name", _instance.newAnimation, sizeof(_instance.newAnimation));
	ImGui::SameLine();
	const std::filesystem::path _folder = std::filesystem::path(_instance.file).parent_path();
	const std::string _newName = _instance.newAnimation[0] ? (_folder.empty() ? std::string(_instance.newAnimation) : (_folder / _instance.newAnimation).generic_string()) : std::string();
	const bool _valid = !_newName.empty() && _newName.find_first_of("\\:*?\"<>|.") == std::string::npos && !TextAssets::Exists(_newName, SkeletalAnimation::EXTENSION);
	ImGui::BeginDisabled(!_valid);
	if (ImGui::Button("Create"))
	{
		SkeletalAnimation _new;
		_new.skeleton = _instance.file;
		if (SkeletalAnimation::Save(_newName, _new))
		{
			OpenAnimation(_instance, _newName);
			_instance.newAnimation[0] = 0;
		}
	}
	ImGui::EndDisabled();
	EditorUI::Tooltip("A new empty animation (1 s, 30 fps) next to the skeleton's file.");
	if (_instance.animationName.empty()) return;

	SkeletalAnimation& _a = _instance.animation;
	ImGui::SameLine();
	ImGui::TextDisabled("|");
	ImGui::SameLine();
	if (ImGui::Button(_instance.playing ? "Pause" : "Play")) _instance.playing = !_instance.playing;
	ImGui::SameLine();
	if (ImGui::Button("Stop")) { _instance.playing = false; _instance.time = 0.f; }
	ImGui::SameLine();
	ImGui::Checkbox("Loop", &_instance.loop);
	ImGui::SameLine();
	ImGui::SetNextItemWidth(90.f);
	float _time = _instance.time;
	if (ImGui::DragFloat("##time", &_time, 0.005f, 0.f, _a.duration, "%.3f s") && std::isfinite(_time)) _instance.time = std::clamp(_time, 0.f, _a.duration);
	ImGui::SameLine();
	ImGui::TextDisabled("frame %d", static_cast<int>(std::round(_instance.time * std::max(1.f, _a.fps))));
	ImGui::SameLine();
	ImGui::SetNextItemWidth(80.f);
	float _duration = _a.duration;
	if (ImGui::DragFloat("Duration", &_duration, 0.01f, 0.01f, 3600.f, "%.2f s") && std::isfinite(_duration) && _duration > 0.f)
	{
		ChangeAnimation(_instance, "duration");
		_a.duration = _duration;
		for (AnimationEvent& _event : _a.events) _event.time = std::min(_event.time, _duration);	// events stay inside
	}
	ImGui::SameLine();
	ImGui::SetNextItemWidth(60.f);
	float _fps = _a.fps;
	if (ImGui::DragFloat("FPS", &_fps, 0.5f, 1.f, 240.f, "%.0f") && std::isfinite(_fps) && _fps >= 1.f)
	{
		ChangeAnimation(_instance, "fps");
		_a.fps = _fps;
	}
	EditorUI::Tooltip("The frames keys snap to in the dope sheet. Keys are kept in seconds: changing it moves no key.");
}

void SkeletalEditor::DrawPoseInspector(Instance& _instance)
{
	if (_instance.animationName.empty()) { ImGui::TextWrapped("Pick or create an animation above."); return; }
	SkeletonAsset& _s = _instance.skeleton;
	ImGui::PushItemWidth(-110.f);
	if (_instance.pick == Pick::Bone && _instance.picked >= 0 && _instance.picked < static_cast<int>(_s.bones.size()))
	{
		const int _b = _instance.picked;
		const std::uint32_t _id = _s.bones[_b].id;
		ImGui::Text("%s at %.3f s", _s.bones[_b].name.c_str(), _instance.time);
		ImGui::TextDisabled("Every change is keyed here (auto key).");
		BoneTransform& _pose = _instance.preview.GetPose()[_b];
		for (int _c = 0; _c < 6; ++_c)
		{
			const BoneChannel _channel = static_cast<BoneChannel>(_c);
			ImGui::PushID(_c);
			const bool _keyed = HasKeyAt(_instance, _id, _channel, _instance.time);
			const bool _tracked = FindTrack(_instance.animation, _id, _channel) >= 0;
			ImGui::TextColored(_keyed ? ImVec4(1.f, 0.8f, 0.3f, 1.f) : (_tracked ? ImVec4(0.6f, 0.7f, 0.9f, 1.f) : ImVec4(0.4f, 0.4f, 0.4f, 1.f)), _keyed ? "<>" : "--");
			EditorUI::Tooltip(_keyed ? "A key at this time." : (_tracked ? "Animated, no key at this time." : "Not animated: the rest value."));
			ImGui::SameLine();
			float _value = ChannelValue(_pose, _channel);
			const float _speed = _channel == BoneChannel::ScaleX || _channel == BoneChannel::ScaleY ? 0.01f : 0.5f;
			if (ImGui::DragFloat(ChannelName(_channel), &_value, _speed) && std::isfinite(_value))
			{
				ChangeAnimation(_instance, "pose" + std::to_string(_id) + "." + std::to_string(_c));
				SetKey(_instance.animation, _id, _channel, _instance.time, _value, false);
			}
			ImGui::PopID();
		}
		if (ImGui::Button("Key all")) KeyPose(_instance, _b, ALL_CHANNELS, "");
		EditorUI::Tooltip("Keys the 6 channels of the bone at this time, as they are.");
		ImGui::SameLine();
		if (ImGui::Button("Remove keys here"))
		{
			ChangeAnimation(_instance);
			RemoveBoneKeys(_instance.animation, _id, _instance.time);
			_instance.keys.clear();
		}
	}
	else if (_instance.pick == Pick::Slot && _instance.picked >= 0 && _instance.picked < static_cast<int>(_s.slots.size()))
	{
		const int _i = _instance.picked;
		const SlotData& _slot = _s.slots[_i];
		ImGui::Text("Slot %s at %.3f s", _slot.name.c_str(), _instance.time);
		std::vector<std::string> _names;
		for (const SkinData& _skin : _s.skins)
			for (const SkinData::Entry& _entry : _skin.entries)
				if (_entry.slot == _i && std::find(_names.begin(), _names.end(), _entry.region.name) == _names.end()) _names.push_back(_entry.region.name);
		const std::string& _shown = _instance.preview.GetAttachment(_i);
		if (ImGui::BeginCombo("Shows", _shown.empty() ? "(nothing)" : _shown.c_str()))
		{
			if (ImGui::Selectable("(nothing)", _shown.empty())) { ChangeAnimation(_instance); SetAttachmentKey(_instance.animation, _slot.id, _instance.time, ""); }
			for (const std::string& _n : _names)
				if (ImGui::Selectable(_n.c_str(), _n == _shown)) { ChangeAnimation(_instance); SetAttachmentKey(_instance.animation, _slot.id, _instance.time, _n); }
			ImGui::EndCombo();
		}
		EditorUI::Tooltip("Keys the picture the slot shows from this time on (a step: pictures never blend).");
		float _color[4] = { 1.f, 1.f, 1.f, 1.f };
		bool _linear = true;
		for (const ColorTrack& _track : _instance.animation.colorTracks)
			if (_track.slot == _slot.id)
				for (const ColorTrack::Key& _key : _track.keys)
					if (_key.time <= _instance.time + TIME_EPS) { UnpackColor(_key.rgba, _color); _linear = _key.linear; }
		if (ImGui::ColorEdit4("Tint", _color, ImGuiColorEditFlags_NoInputs))
		{
			ChangeAnimation(_instance, "slotColor" + std::to_string(_slot.id));
			SetColorKey(_instance.animation, _slot.id, _instance.time, PackColor(_color), _linear);
		}
		EditorUI::Tooltip("Keys the slot's tint at this time (shows the last key before the cursor).");
		ImGui::SameLine();
		if (ImGui::Checkbox("Blend to next", &_linear))
		{
			ChangeAnimation(_instance);
			SetColorKey(_instance.animation, _slot.id, _instance.time, PackColor(_color), _linear);
		}
		ImGui::Separator();
		if (ImGui::Button("Key draw order"))
		{
			std::vector<std::uint32_t> _ids;
			for (const int _index : _instance.preview.GetDrawOrder()) _ids.push_back(_s.slots[_index].id);
			const auto _it = std::find(_ids.begin(), _ids.end(), _slot.id);
			if (_it != _ids.end() && _it + 1 != _ids.end()) std::iter_swap(_it, _it + 1);	// this slot one step to the front
			ChangeAnimation(_instance);
			SetDrawOrderKey(_instance.animation, _instance.time, _ids);
		}
		EditorUI::Tooltip("Keys the draw order at this time with this slot one step further to the front.");
	}
	else ImGui::TextWrapped("Pick a bone (or a slot) to key it. Move, Rotate and Scale in the viewport key the picked bone.");
	ImGui::PopItemWidth();
}

void SkeletalEditor::DrawAnimationPanels(Instance& _instance)
{
	if (!ImGui::BeginTabBar("SkelPanels")) return;
	if (ImGui::BeginTabItem("Dope sheet")) { DrawDopeSheet(_instance); ImGui::EndTabItem(); }
	if (ImGui::BeginTabItem("Curves")) { DrawCurves(_instance); ImGui::EndTabItem(); }
	if (ImGui::BeginTabItem("Events")) { DrawEvents(_instance); ImGui::EndTabItem(); }
	ImGui::EndTabBar();
}
