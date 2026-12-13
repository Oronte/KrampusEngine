#include "SkeletalEditorInternal.h"
#include "EditorAssets.h"
#include "EditorTheme.h"
#include <imgui-SFML.h>
#include <SFML/Graphics/RenderTexture.hpp>
#include <SFML/Graphics/Texture.hpp>
#include <SFML/Graphics/View.hpp>
#include <filesystem>
#include <cmath>

using namespace Krampus;
using namespace Krampus::SkeletalEditor;

// Skeletal Editor: the viewport. The skeleton is drawn by the same code as the game (DrawSkeletonBatches) into a render texture;
// bones, sockets and the picked picture are drawn over it with ImGui. Gizmo: Move / Rotate / Scale drag the picked bone (or socket,
// or slot picture in Setup); in Animate the change is keyed at the time cursor.

namespace
{
	constexpr float RAD = 3.14159265358979f / 180.f;
	constexpr float PICK_PIXELS = 7.f;

	struct View
	{
		ImVec2 min, size;
		FVector2 center;
		float zoom;
		ImVec2 ToScreen(const FVector2& _p) const { return ImVec2(min.x + size.x * 0.5f + (_p.x - center.x) * zoom, min.y + size.y * 0.5f + (_p.y - center.y) * zoom); }
		FVector2 ToWorld(const ImVec2& _p) const { return FVector2(center.x + (_p.x - min.x - size.x * 0.5f) / zoom, center.y + (_p.y - min.y - size.y * 0.5f) / zoom); }
	};

	float Length(const FVector2& _v) { return std::sqrt(_v.x * _v.x + _v.y * _v.y); }
	float Dot(const FVector2& _a, const FVector2& _b) { return _a.x * _b.x + _a.y * _b.y; }

	float DistanceToSegment(const ImVec2& _p, const ImVec2& _a, const ImVec2& _b)
	{
		const float _dx = _b.x - _a.x, _dy = _b.y - _a.y;
		const float _len = _dx * _dx + _dy * _dy;
		const float _t = _len > 0.f ? std::clamp(((_p.x - _a.x) * _dx + (_p.y - _a.y) * _dy) / _len, 0.f, 1.f) : 0.f;
		const float _x = _a.x + _t * _dx - _p.x, _y = _a.y + _t * _dy - _p.y;
		return std::sqrt(_x * _x + _y * _y);
	}

	bool InsideQuad(const FVector2& _p, const FVector2 _q[4])
	{
		bool _positive = false, _negative = false;
		for (int _i = 0; _i < 4; ++_i)
		{
			const FVector2 _a = _q[_i], _b = _q[(_i + 1) % 4];
			const float _cross = (_b.x - _a.x) * (_p.y - _a.y) - (_b.y - _a.y) * (_p.x - _a.x);
			(_cross >= 0.f ? _positive : _negative) = true;
		}
		return !(_positive && _negative);
	}

	bool InsideTriangle(const FVector2& _p, const FVector2& _a, const FVector2& _b, const FVector2& _c)
	{
		const float _d1 = (_b.x - _a.x) * (_p.y - _a.y) - (_b.y - _a.y) * (_p.x - _a.x);
		const float _d2 = (_c.x - _b.x) * (_p.y - _b.y) - (_c.y - _b.y) * (_p.x - _b.x);
		const float _d3 = (_a.x - _c.x) * (_p.y - _c.y) - (_a.y - _c.y) * (_p.x - _c.x);
		return !(((_d1 < 0.f) || (_d2 < 0.f) || (_d3 < 0.f)) && ((_d1 > 0.f) || (_d2 > 0.f) || (_d3 > 0.f)));
	}

	SkeletonInstance::TextureSize SizeFn(Instance& _instance)
	{
		return [&_instance](const std::string& _name)
		{
			const sf::Texture* _t = TextureOf(_instance, _name);
			return _t ? FVector2(static_cast<float>(_t->getSize().x), static_cast<float>(_t->getSize().y)) : FVector2(0.f, 0.f);
		};
	}

	// The mouse over what a slot draws: its mesh's triangles, or its rectangle.
	bool InsideSlot(Instance& _instance, int _slot, const FVector2& _p, std::vector<FVector2>& _scratch)
	{
		if (_instance.preview.MeshPositions(_slot, _scratch))
		{
			const std::vector<int>& _t = _instance.preview.GetRegion(_slot)->mesh.triangles;
			for (size_t _i = 0; _i + 2 < _t.size(); _i += 3)
				if (InsideTriangle(_p, _scratch[_t[_i]], _scratch[_t[_i + 1]], _scratch[_t[_i + 2]])) return true;
			return false;
		}
		FVector2 _q[4];
		return _instance.preview.RegionQuad(_slot, SizeFn(_instance), _q) && InsideQuad(_p, _q);
	}

	// Weight paint: the vertices of the picked slot's mesh under the brush get more (or less) of the paint bone, less toward the edge.
	void PaintWeights(Instance& _instance, const View& _view, const ImVec2& _mouse, float _deltaTime)
	{
		RegionAttachment* _region = ShownRegion(_instance, _instance.picked);
		std::vector<FVector2> _points;
		if (!_region || !_instance.preview.MeshPositions(_instance.picked, _points)) return;
		const int _slotBone = _instance.skeleton.slots[_instance.picked].bone;
		ChangeSkeleton(_instance, "paint");		// one stroke = one undo step (the key is cleared on release)
		for (size_t _i = 0; _i < _points.size() && _i < _region->mesh.vertices.size(); ++_i)
		{
			const ImVec2 _p = _view.ToScreen(_points[_i]);
			const float _d = std::hypot(_p.x - _mouse.x, _p.y - _mouse.y);
			if (_d >= _instance.brushRadius) continue;
			const float _amount = _instance.brushStrength * _deltaTime * (1.f - _d / _instance.brushRadius) * (_instance.brushRemove ? -1.f : 1.f);
			MeshVertex& _vertex = _region->mesh.vertices[_i];
			SetVertexWeight(_vertex, _instance.paintBone, VertexWeight(_vertex, _instance.paintBone, _slotBone) + _amount, _slotBone);
		}
	}

	Affine2D BoneWorld(const Instance& _instance, int _bone)
	{
		const std::vector<Affine2D>& _world = _instance.preview.GetWorld();
		return _bone >= 0 && _bone < static_cast<int>(_world.size()) ? _world[_bone] : Affine2D();
	}

	// What the gizmo moves: the local transform and the matrix it lives in. Null when nothing can be moved.
	BoneTransform* Edited(Instance& _instance, Affine2D& _parent)
	{
		SkeletonAsset& _s = _instance.skeleton;
		const bool _animate = _instance.mode == Mode::Animate;
		switch (_instance.pick)
		{
		case Pick::Bone:
		{
			if (_instance.picked < 0 || _instance.picked >= static_cast<int>(_s.bones.size())) return nullptr;
			// The origin follows the whole parent matrix, whatever the inherit mode (see ComputeWorld).
			const int _parentBone = _s.bones[_instance.picked].parent;
			_parent = _parentBone >= 0 ? BoneWorld(_instance, _parentBone) : Affine2D();
			if (_animate) return _instance.animationName.empty() ? nullptr : &_instance.preview.GetPose()[_instance.picked];
			return &_s.bones[_instance.picked].rest;
		}
		case Pick::Socket:
			if (_animate || _instance.picked < 0 || _instance.picked >= static_cast<int>(_s.sockets.size())) return nullptr;
			_parent = BoneWorld(_instance, _s.sockets[_instance.picked].bone);
			return &_s.sockets[_instance.picked].local;
		case Pick::Slot:
		{
			if (_animate || _instance.picked < 0 || _instance.picked >= static_cast<int>(_s.slots.size())) return nullptr;
			RegionAttachment* _region = ShownRegion(_instance, _instance.picked);
			if (!_region || !_region->mesh.Empty()) return nullptr;		// a mesh has its own points (made again from local)
			_parent = BoneWorld(_instance, _s.slots[_instance.picked].bone);
			return &_region->local;
		}
		default: return nullptr;
		}
	}

	void Frame(Instance& _instance, const ImVec2& _size)
	{
		_instance.frameNext = false;
		float _minX = 1e9f, _minY = 1e9f, _maxX = -1e9f, _maxY = -1e9f;
		const auto _add = [&](const FVector2& _p) { _minX = std::min(_minX, _p.x); _minY = std::min(_minY, _p.y); _maxX = std::max(_maxX, _p.x); _maxY = std::max(_maxY, _p.y); };
		const std::vector<Affine2D>& _world = _instance.preview.GetWorld();
		for (size_t _i = 0; _i < _world.size() && _i < _instance.skeleton.bones.size(); ++_i)
		{
			_add(_world[_i].Origin());
			_add(_world[_i].Apply(FVector2(_instance.skeleton.bones[_i].length, 0.f)));
		}
		std::vector<FVector2> _points;
		for (size_t _slot = 0; _slot < _instance.skeleton.slots.size(); ++_slot)
		{
			FVector2 _q[4];
			if (_instance.preview.MeshPositions(static_cast<int>(_slot), _points)) for (const FVector2& _p : _points) _add(_p);
			else if (_instance.preview.RegionQuad(static_cast<int>(_slot), SizeFn(_instance), _q)) for (const FVector2& _p : _q) _add(_p);
		}
		if (_minX > _maxX) { _minX = -100.f; _maxX = 100.f; _minY = -100.f; _maxY = 100.f; }
		const float _w = std::max(_maxX - _minX, 200.f), _h = std::max(_maxY - _minY, 200.f);	// a lone root bone would otherwise open the view at x25
		_instance.center = FVector2((_minX + _maxX) * 0.5f, (_minY + _maxY) * 0.5f);
		_instance.zoom = std::clamp(std::min(_size.x / _w, _size.y / _h) * 0.8f, 0.05f, 50.f);
	}

	// A picture dropped from the Content browser: a new slot showing it on the bone under the mouse (or the picked bone, or a new root).
	void DropPicture(Instance& _instance, const std::string& _texture, const FVector2& _at, int _boneUnder)
	{
		SkeletonAsset& _s = _instance.skeleton;
		ChangeSkeleton(_instance);
		int _bone = _boneUnder >= 0 ? _boneUnder : PickedBone(_instance);
		if (_bone < 0 && !_s.bones.empty()) _bone = 0;
		if (_bone < 0) _bone = _s.AddBone("Root", -1, {});
		int _skin = _s.FindSkin(_instance.skin);
		if (_skin < 0) _skin = _s.AddSkin(SkeletonAsset::DEFAULT_SKIN);

		RegionAttachment _region;
		_region.name = std::filesystem::path(_texture).stem().string();
		_region.texture = _texture;
		// Upright and at its size where it was dropped, whatever the bone's rotation and scale.
		_region.local = LocalFromWorld(BoneWorld(_instance, _bone), BoneInherit::Full, Affine2D::Translation(_at));
		const int _slot = _s.AddSlot(_region.name, _bone, _region.name);
		if (_slot < 0) return;
		_s.SetRegion(_skin, _slot, _region);
		_instance.pick = Pick::Slot;
		_instance.picked = _slot;
	}
}

void SkeletalEditor::UpdatePreview(Instance& _instance)
{
	if (_instance.previewVersion != _instance.skeletonVersion)
	{
		// The preview reads the skeleton being edited (no copy): rebuilt after each change of it.
		_instance.preview.SetAsset(std::shared_ptr<const SkeletonAsset>(std::shared_ptr<void>(), &_instance.skeleton));
		_instance.preview.SetSkins({ _instance.skin });
		_instance.previewVersion = _instance.skeletonVersion;
	}
	_instance.preview.ResetPose();
	_instance.preview.ResetSlots();
	_instance.preview.ResetDrawOrder();
	if (_instance.mode == Mode::Animate && !_instance.animationName.empty())
	{
		AnimationBinding _binding;
		_binding.Bind(std::shared_ptr<const SkeletalAnimation>(std::shared_ptr<void>(), &_instance.animation), &_instance.skeleton);
		_binding.SampleBones(_instance.time, _instance.preview.GetPose());
		_binding.ApplySlots(_instance.time, _instance.preview);
	}
	_instance.preview.UpdateWorld(Affine2D());
}

void SkeletalEditor::DrawViewport(EditorContext&, Instance& _instance)
{
	const ImVec2 _size = ImGui::GetContentRegionAvail();
	if (_size.x < 8.f || _size.y < 8.f) return;
	const ImVec2 _min = ImGui::GetCursorScreenPos();
	if (_instance.frameNext) Frame(_instance, _size);
	const unsigned _w = static_cast<unsigned>(_size.x), _h = static_cast<unsigned>(_size.y);
	if (!_instance.target || _instance.target->getSize() != sf::Vector2u(_w, _h))
	{
		_instance.target = std::make_unique<sf::RenderTexture>();
		if (!_instance.target->resize({ _w, _h })) { _instance.target.reset(); return; }
	}

	// The picture: the same drawing as the game.
	sf::RenderTexture& _target = *_instance.target;
	_target.setView(sf::View(sf::Vector2f(_instance.center.x, _instance.center.y), sf::Vector2f(_size.x / _instance.zoom, _size.y / _instance.zoom)));
	_target.clear(sf::Color(34, 34, 38));
	_instance.preview.BuildVertices(_instance.vertices, _instance.batches, SizeFn(_instance));
	DrawSkeletonBatches(_target, _instance.vertices, _instance.batches, [&](const std::string& _name) { return TextureOf(_instance, _name); });
	if (PaintingWeights(_instance))
	{
		// Weight of the paint bone on the picked mesh, as colors over the picture.
		std::vector<FVector2> _points;
		const RegionAttachment* _region = _instance.preview.GetRegion(_instance.picked);
		if (_region && _instance.preview.MeshPositions(_instance.picked, _points))
		{
			const int _slotBone = _instance.skeleton.slots[_instance.picked].bone;
			std::vector<sf::Vertex> _heat;
			for (const int _index : _region->mesh.triangles)
				_heat.push_back(sf::Vertex{ sf::Vector2f(_points[_index].x, _points[_index].y),
					sf::Color(WeightColor(VertexWeight(_region->mesh.vertices[_index], _instance.paintBone, _slotBone), 170)) });
			_target.draw(_heat.data(), _heat.size(), sf::PrimitiveType::Triangles);
		}
	}
	_target.display();
	ImGui::Image(_target, sf::Vector2f(_size.x, _size.y));

	ImGui::SetCursorScreenPos(_min);
	ImGui::InvisibleButton("SkeletonView", _size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonMiddle | ImGuiButtonFlags_MouseButtonRight);
	const bool _hovered = ImGui::IsItemHovered();
	const bool _active = ImGui::IsItemActive();
	const bool _released = ImGui::IsItemDeactivated();
	std::string _dropped;
	const bool _drop = _instance.mode == Mode::Setup && AcceptAssetDrop(_dropped, { ".png", ".jpg", ".jpeg", ".bmp", ".tga", ".gif", ".psd", ".hdr" });
	View _view{ _min, _size, _instance.center, _instance.zoom };
	ImGuiIO& _io = ImGui::GetIO();
	const FVector2 _mouse = _view.ToWorld(_io.MousePos);
	SkeletonAsset& _s = _instance.skeleton;
	const std::vector<Affine2D>& _world = _instance.preview.GetWorld();
	const int _bones = static_cast<int>(std::min(_s.bones.size(), _world.size()));

	// Under the mouse: socket, then bone, then the front-most picture. Nothing while painting weights (the left button paints).
	const bool _painting = PaintingWeights(_instance);
	Pick _hoverKind = Pick::None;
	int _hover = -1;
	std::vector<FVector2> _scratch;
	if (_hovered && !_painting)
	{
		for (int _i = 0; _i < static_cast<int>(_s.sockets.size()) && _hover < 0; ++_i)
		{
			const ImVec2 _p = _view.ToScreen(SocketWorld(_s, _i, _world).Origin());
			if (std::hypot(_p.x - _io.MousePos.x, _p.y - _io.MousePos.y) < PICK_PIXELS) { _hoverKind = Pick::Socket; _hover = _i; }
		}
		for (int _i = _bones - 1; _i >= 0 && _hover < 0 && _instance.showBones; --_i)
		{
			const ImVec2 _a = _view.ToScreen(_world[_i].Origin()), _b = _view.ToScreen(_world[_i].Apply(FVector2(_s.bones[_i].length, 0.f)));
			if (DistanceToSegment(_io.MousePos, _a, _b) < PICK_PIXELS) { _hoverKind = Pick::Bone; _hover = _i; }
		}
		const std::vector<int>& _order = _instance.preview.GetDrawOrder();
		for (auto _it = _order.rbegin(); _it != _order.rend() && _hover < 0; ++_it)
		{
			if (InsideSlot(_instance, *_it, _mouse, _scratch)) { _hoverKind = Pick::Slot; _hover = *_it; }
		}
	}

	// View: wheel zooms around the mouse, middle or right drag pans.
	if (_hovered && _io.MouseWheel != 0.f)
	{
		const FVector2 _before = _mouse;
		_instance.zoom = std::clamp(_instance.zoom * (_io.MouseWheel > 0.f ? 1.15f : 1.f / 1.15f), 0.05f, 50.f);
		_view.zoom = _instance.zoom;
		const FVector2 _after = _view.ToWorld(_io.MousePos);
		_instance.center = FVector2(_instance.center.x + _before.x - _after.x, _instance.center.y + _before.y - _after.y);
	}
	if (_active && (ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 0.f) || ImGui::IsMouseDragging(ImGuiMouseButton_Right, 0.f)))
		_instance.center = FVector2(_instance.center.x - _io.MouseDelta.x / _instance.zoom, _instance.center.y - _io.MouseDelta.y / _instance.zoom);
	_view.center = _instance.center;

	if (_painting && _active && ImGui::IsMouseDown(ImGuiMouseButton_Left)) PaintWeights(_instance, _view, _io.MousePos, _io.DeltaTime);

	// Left button: pick, then drag with the tool.
	if (!_painting && _hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
	{
		_instance.dragStart = _mouse;
		_instance.dragging = false;
		if (_instance.tool == Tool::Create)
		{
			if (_hoverKind == Pick::Bone) { _instance.pick = Pick::Bone; _instance.picked = _hover; }	// the parent of the bone drawn
		}
		else if (_hoverKind == Pick::Slot && _instance.mode == Mode::Animate && _instance.tool != Tool::Select)
		{
			// Pictures have no animated transform: the tool moves the bone carrying the picture.
			_instance.pick = Pick::Bone;
			_instance.picked = _s.slots[_hover].bone;
		}
		else if (_hoverKind != Pick::None || _instance.tool == Tool::Select) { _instance.pick = _hoverKind; _instance.picked = _hover; }
		Affine2D _parent;
		if (BoneTransform* _local = Edited(_instance, _parent))
		{
			_instance.dragOrigin = *_local;
			const FVector2 _origin = _parent.Apply(_local->position);
			_instance.dragAngle = std::atan2(_mouse.y - _origin.y, _mouse.x - _origin.x) / RAD;
		}
	}
	if (!_painting && _active && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 2.f) && _instance.tool != Tool::Select && _instance.tool != Tool::Create)
	{
		Affine2D _parent;
		BoneTransform* _local = Edited(_instance, _parent);
		Affine2D _inverse;
		if (_local && _parent.Inverse(_inverse))
		{
			const bool _animate = _instance.mode == Mode::Animate;
			const std::string _key = std::string("gizmo") + std::to_string(static_cast<int>(_instance.pick)) + "." + std::to_string(_instance.picked);
			if (!_animate) ChangeSkeleton(_instance, _key);
			const FVector2 _originStart = _parent.Apply(_instance.dragOrigin.position);
			BoneTransform _next = *_local;
			unsigned _channels = 0;
			if (_instance.tool == Tool::Move)
			{
				_next.position = _inverse.Apply(FVector2(_originStart.x + _mouse.x - _instance.dragStart.x, _originStart.y + _mouse.y - _instance.dragStart.y));
				_channels = SkeletalEditing::Bit(BoneChannel::X) | SkeletalEditing::Bit(BoneChannel::Y);
			}
			else if (_instance.tool == Tool::Rotate)
			{
				const float _angle = std::atan2(_mouse.y - _originStart.y, _mouse.x - _originStart.x) / RAD;
				float _delta = _angle - _instance.dragAngle;
				_delta -= 360.f * std::round(_delta / 360.f);				// the turn since last frame: whole turns add up
				_instance.dragAngle = _angle;
				// A mirrored basis turns the other way (a bone that does not inherit reflection uses its own basis).
				const Affine2D _basis = _instance.pick == Pick::Bone ? InheritedBasis(_parent, _s.bones[_instance.picked].inherit) : _parent;
				_next.rotation = _local->rotation + (_basis.Determinant() < 0.f ? -_delta : _delta);
				_channels = SkeletalEditing::Bit(BoneChannel::Rotation);
			}
			else if (_instance.tool == Tool::Scale)
			{
				const Affine2D _self = _parent * Affine2D::FromBone(_instance.dragOrigin);
				FVector2 _axis = _self.ApplyVector(FVector2(1.f, 0.f));
				const float _len = Length(_axis);
				if (_len > 1e-6f) _axis = FVector2(_axis.x / _len, _axis.y / _len);
				const float _d0 = Dot(FVector2(_instance.dragStart.x - _originStart.x, _instance.dragStart.y - _originStart.y), _axis);
				const float _d1 = Dot(FVector2(_mouse.x - _originStart.x, _mouse.y - _originStart.y), _axis);
				if (std::fabs(_d0) > 1e-3f)
				{
					const float _factor = _d1 / _d0;
					_next.scale.x = _instance.dragOrigin.scale.x * _factor;
					_channels = SkeletalEditing::Bit(BoneChannel::ScaleX);
					if (_io.KeyShift)
					{
						_next.scale.y = _instance.dragOrigin.scale.y * _factor;
						_channels |= SkeletalEditing::Bit(BoneChannel::ScaleY);
					}
				}
			}
			if (_next.IsFinite() && _channels)
			{
				*_local = _next;
				if (_animate && _instance.pick == Pick::Bone) KeyPose(_instance, _instance.picked, _channels, _key);
			}
		}
	}

	// Create bone: a line from the press to the mouse, made a bone on release.
	ImDrawList* _draw = ImGui::GetWindowDrawList();
	_draw->PushClipRect(_min, ImVec2(_min.x + _size.x, _min.y + _size.y), true);
	if (_instance.tool == Tool::Create && _instance.mode == Mode::Setup)
	{
		const float _pixels = Length(FVector2(_mouse.x - _instance.dragStart.x, _mouse.y - _instance.dragStart.y)) * _instance.zoom;
		if (_active && ImGui::IsMouseDown(ImGuiMouseButton_Left) && _pixels > 4.f)
			_draw->AddLine(_view.ToScreen(_instance.dragStart), _io.MousePos, IM_COL32(255, 220, 120, 255), 2.f);
		if (_released && ImGui::IsMouseReleased(ImGuiMouseButton_Left) && _pixels > 4.f)
		{
			const int _parent = _instance.pick == Pick::Bone ? _instance.picked : -1;
			const FVector2 _d(_mouse.x - _instance.dragStart.x, _mouse.y - _instance.dragStart.y);
			BoneTransform _desired;
			_desired.position = _instance.dragStart;
			_desired.rotation = std::atan2(_d.y, _d.x) / RAD;
			const BoneTransform _local = LocalFromWorld(_parent >= 0 ? BoneWorld(_instance, _parent) : Affine2D(), BoneInherit::Full, Affine2D::FromBone(_desired));
			ChangeSkeleton(_instance);
			const int _bone = _s.AddBone("bone", _parent, _local, Length(_d));
			if (_bone >= 0) { _instance.pick = Pick::Bone; _instance.picked = _bone; }
			UpdatePreview(_instance);	// the overlay below reads the preview: it must not see the old bone list
		}
	}

	// Pictures dropped from the Content browser.
	if (_drop)
	{
		DropPicture(_instance, _dropped, _mouse, _hoverKind == Pick::Bone ? _hover : -1);
		UpdatePreview(_instance);	// the preview pointed into the old region list, which the new picture may have moved
	}

	// Overlay: axes, the picked picture's outline, bones, sockets.
	const ImVec2 _o = _view.ToScreen(FVector2(0.f, 0.f));
	_draw->AddLine(ImVec2(_min.x, _o.y), ImVec2(_min.x + _size.x, _o.y), IM_COL32(150, 70, 70, 90));
	_draw->AddLine(ImVec2(_o.x, _min.y), ImVec2(_o.x, _min.y + _size.y), IM_COL32(70, 150, 70, 90));
	const auto _outline = [&](int _slot, ImU32 _color)
	{
		if (_instance.preview.MeshPositions(_slot, _scratch))
		{
			// A mesh: its triangles and points.
			const std::vector<int>& _t = _instance.preview.GetRegion(_slot)->mesh.triangles;
			for (size_t _i = 0; _i + 2 < _t.size(); _i += 3)
			{
				const ImVec2 _p[3] = { _view.ToScreen(_scratch[_t[_i]]), _view.ToScreen(_scratch[_t[_i + 1]]), _view.ToScreen(_scratch[_t[_i + 2]]) };
				_draw->AddPolyline(_p, 3, (_color & 0x00FFFFFF) | 0x90000000, ImDrawFlags_Closed, 1.f);
			}
			for (const FVector2& _p : _scratch) _draw->AddCircleFilled(_view.ToScreen(_p), 2.5f, _color);
			return;
		}
		FVector2 _q[4];
		if (!_instance.preview.RegionQuad(_slot, SizeFn(_instance), _q)) return;
		const ImVec2 _p[4] = { _view.ToScreen(_q[0]), _view.ToScreen(_q[1]), _view.ToScreen(_q[2]), _view.ToScreen(_q[3]) };
		_draw->AddPolyline(_p, 4, _color, ImDrawFlags_Closed, 1.5f);
	};
	if (_hoverKind == Pick::Slot) _outline(_hover, IM_COL32(255, 255, 255, 90));
	if (_instance.pick == Pick::Slot) _outline(_instance.picked, IM_COL32(255, 210, 90, 220));
	if (_instance.showBones)
		for (int _i = 0; _i < _bones; ++_i)
		{
			const BoneData& _bone = _s.bones[_i];
			const ImVec2 _a = _view.ToScreen(_world[_i].Origin());
			const ImVec2 _b = _view.ToScreen(_world[_i].Apply(FVector2(_bone.length, 0.f)));
			const bool _picked = _instance.pick == Pick::Bone && _instance.picked == _i;
			const ImU32 _color = _picked ? IM_COL32(255, 210, 90, 255) : (_hoverKind == Pick::Bone && _hover == _i ? IM_COL32(255, 255, 255, 230) : Rgba(_bone.color, 0.9f));
			if (_bone.parent >= 0 && _bone.parent < _bones) _draw->AddLine(_view.ToScreen(_world[_bone.parent].Origin()), _a, IM_COL32(120, 120, 120, 120), 1.f);
			// A thin diamond from origin to tip, like the usual bone shape.
			const float _dx = _b.x - _a.x, _dy = _b.y - _a.y;
			const float _len = std::sqrt(_dx * _dx + _dy * _dy);
			if (_len > 2.f)
			{
				const float _wdt = std::min(6.f, _len * 0.15f);
				const ImVec2 _n(-_dy / _len * _wdt, _dx / _len * _wdt);
				const ImVec2 _mid(_a.x + _dx * 0.2f, _a.y + _dy * 0.2f);
				const ImVec2 _shape[4] = { _a, ImVec2(_mid.x + _n.x, _mid.y + _n.y), _b, ImVec2(_mid.x - _n.x, _mid.y - _n.y) };
				_draw->AddConvexPolyFilled(_shape, 4, (_color & 0x00FFFFFF) | 0x50000000);
				_draw->AddPolyline(_shape, 4, _color, ImDrawFlags_Closed, _picked ? 2.f : 1.f);
			}
			_draw->AddCircleFilled(_a, _picked ? 4.5f : 3.5f, _color);
		}
	// Joint limit of the picked bone: an arc of the allowed rotations at its origin, a tick at the current one.
	if (_instance.pick == Pick::Bone && _instance.picked >= 0 && _instance.picked < _bones && _s.bones[_instance.picked].limited)
	{
		const BoneData& _bone = _s.bones[_instance.picked];
		const Affine2D _basis = _bone.parent >= 0 && _bone.parent < _bones ? InheritedBasis(_world[_bone.parent], _bone.inherit) : Affine2D();
		const float _base = std::atan2(_basis.b, _basis.a), _sign = _basis.Determinant() < 0.f ? -1.f : 1.f;		// a mirrored parent turns the other way
		const ImVec2 _o = _view.ToScreen(_world[_instance.picked].Origin());
		const float _r = 34.f;
		const float _from = _base + _sign * _bone.minRotation * RAD, _to = _base + _sign * _bone.maxRotation * RAD;
		_draw->PathArcTo(_o, _r, std::min(_from, _to), std::max(_from, _to), 32);
		_draw->PathStroke(IM_COL32(120, 230, 140, 220), ImDrawFlags_None, 3.f);
		for (const float _a : { _from, _to }) _draw->AddLine(_o, ImVec2(_o.x + std::cos(_a) * _r, _o.y + std::sin(_a) * _r), IM_COL32(120, 230, 140, 160), 1.f);
		const BoneTransform& _now = _instance.preview.GetSolvedPose()[_instance.picked];
		const float _at = _base + _sign * _now.rotation * RAD;
		_draw->AddLine(_o, ImVec2(_o.x + std::cos(_at) * (_r + 8.f), _o.y + std::sin(_at) * (_r + 8.f)), IM_COL32(255, 255, 255, 220), 2.f);
	}
	// IK: a dashed line from the chain's tip to its target, the target as a ring (orange when the constraint cannot be solved).
	for (int _i = 0; _i < static_cast<int>(_s.iks.size()) && _instance.showBones; ++_i)
	{
		const IkConstraintData& _ik = _s.iks[_i];
		const int _end = _ik.bones[1] >= 0 ? _ik.bones[1] : _ik.bones[0];
		if (_end < 0 || _end >= _bones || _ik.target < 0 || _ik.target >= _bones) continue;
		const bool _picked = (_instance.pick == Pick::Ik && _instance.picked == _i) || (_instance.pick == Pick::Bone && _instance.picked == _ik.target);
		const ImU32 _color = !_s.IkProblem(_i).empty() ? IM_COL32(255, 140, 90, 230) : _picked ? IM_COL32(255, 210, 90, 255) : IM_COL32(90, 200, 255, 220);
		const ImVec2 _tip = _view.ToScreen(_world[_end].Apply(FVector2(_s.bones[_end].length, 0.f)));
		const ImVec2 _target = _view.ToScreen(_world[_ik.target].Origin());
		const float _dx = _target.x - _tip.x, _dy = _target.y - _tip.y, _len = std::sqrt(_dx * _dx + _dy * _dy);
		for (float _at = 0.f; _at < _len; _at += 8.f)
		{
			const float _to = std::min(_at + 4.f, _len);
			_draw->AddLine(ImVec2(_tip.x + _dx * _at / _len, _tip.y + _dy * _at / _len), ImVec2(_tip.x + _dx * _to / _len, _tip.y + _dy * _to / _len), _color, 1.f);
		}
		_draw->AddCircle(_target, 8.f, _color, 0, _picked ? 2.5f : 1.5f);
		_draw->AddLine(ImVec2(_target.x - 11.f, _target.y), ImVec2(_target.x + 11.f, _target.y), _color, 1.f);
		_draw->AddLine(ImVec2(_target.x, _target.y - 11.f), ImVec2(_target.x, _target.y + 11.f), _color, 1.f);
	}
	for (int _i = 0; _i < static_cast<int>(_s.sockets.size()); ++_i)
	{
		const Affine2D _m = SocketWorld(_s, _i, _world);
		const ImVec2 _p = _view.ToScreen(_m.Origin());
		const ImVec2 _x = _view.ToScreen(_m.Apply(FVector2(12.f / _instance.zoom, 0.f)));
		const bool _picked = _instance.pick == Pick::Socket && _instance.picked == _i;
		const ImU32 _color = _picked ? IM_COL32(255, 210, 90, 255) : IM_COL32(240, 220, 60, 220);
		_draw->AddQuad(ImVec2(_p.x, _p.y - 5.f), ImVec2(_p.x + 5.f, _p.y), ImVec2(_p.x, _p.y + 5.f), ImVec2(_p.x - 5.f, _p.y), _color, 1.5f);
		_draw->AddLine(_p, _x, _color, 1.f);
	}
	if (_painting && _hovered)
		_draw->AddCircle(_io.MousePos, _instance.brushRadius, _instance.brushRemove ? IM_COL32(120, 170, 255, 230) : IM_COL32(255, 120, 90, 230), 0, 1.5f);
	if (_hovered && _hoverKind != Pick::None)
	{
		const std::string _name = _hoverKind == Pick::Bone ? _s.bones[_hover].name : _hoverKind == Pick::Slot ? "slot " + _s.slots[_hover].name : "socket " + _s.sockets[_hover].name;
		ImGui::SetTooltip("%s", _name.c_str());
	}
	if (_s.bones.empty())
		_draw->AddText(ImVec2(_min.x + 10.f, _min.y + 10.f), IM_COL32(200, 200, 200, 200), "No bone: pick \"Create bone\" and drag here, or drop a picture from the Content browser.");
	else if (_instance.mode == Mode::Animate && _instance.animationName.empty())
		_draw->AddText(ImVec2(_min.x + 10.f, _min.y + 10.f), IM_COL32(200, 200, 200, 200), "No animation open: pick or create one above.");
	_draw->PopClipRect();
}
