#include "EditorContext.h"
#include "Core/ContentPath.h"
#include "EditorTools.h"
#include "EditorWidgets.h"
#include "EditorTheme.h"
#include "EditorThumbnails.h"
#include "SpriteTools.h"
#include "EditorScene.h"
#include "Actors/Actor.h"
#include "Components/SpriteComponent.h"
#include <imgui.h>

using namespace Krampus;

// Tools > Sprite Editor: the picture of the selected actor's SpriteComponent. Shows its transparent pixels and the rectangle of
// the opaque ones (Trim cuts the sprite to it), sets the pivot with the mouse, and traces a collider from the opaque pixels
// (a shape of Content/Shapes given to the PhysicsComponent). Everything is an undo step of the scene.

namespace
{
	struct SpriteEditorState
	{
		bool		open			= false;
		bool		showTransparent	= true;
		bool		showCollider	= true;
		int			threshold		= 10;		// alpha at or under it: transparent
		float		tolerance		= 2.f;		// pixels the collider may be away from the edge
		float		zoom			= 1.f;
		ImVec2		pan				= ImVec2(0.f, 0.f);
		std::string	fitted;						// texture the view was fitted to
		bool		draggingPivot	= false;
		Polygon2D	outline;					// the collider preview, traced again when something changes
		std::string	outlineKey;
	} state;

	const char* ExtensionOf(const TextureExtensionType& _type)
	{
		static const char* NAMES[] = { "png", "jpg", "gif", "bmp", "tga", "psd", "hdr", "pic", "pnm" };
		return NAMES[static_cast<int>(_type)];
	}

	// What the sprite shows of its picture: its texture rectangle, or the whole picture.
	IRect AreaOf(ShapeObject& _shape, const sf::Image& _image)
	{
		const IRect _rect = _shape.GetShape()->GetTextureRect();
		if (_rect.GetSize().x > 0 && _rect.GetSize().y > 0) return _rect;
		return IRect(IVector2(0, 0), IVector2(static_cast<int>(_image.getSize().x), static_cast<int>(_image.getSize().y)));
	}

	void Record(EditorContext& _context, const char* _what)
	{
		_context.history.Record(_context, std::string("Sprite: ") + _what, std::string("sprite.") + _what);
	}
}

void Krampus::OpenSpriteEditor()
{
	state.open = true;
	ImGui::SetWindowFocus("Sprite Editor");
}

void Krampus::DrawSpriteEditor(EditorContext& _context)
{
	if (!state.open) return;
	ImGui::SetNextWindowSize(ImVec2(980.f, 600.f), ImGuiCond_FirstUseEver);
	if (!ImGui::Begin("Sprite Editor", &state.open))
	{
		ImGui::End();
		return;
	}

	Actor* _actor = _context.selected;
	SpriteComponent* _sprite = _actor ? _actor->GetComponent<SpriteComponent>() : nullptr;
	ShapeObject* _shape = _sprite ? _sprite->GetShapeObject() : nullptr;
	if (!_shape || _shape->GetTexturePath().empty() || _context.playing)
	{
		ImGui::TextWrapped(_context.playing ? "Stop the game to edit the sprite." : "Select an actor whose SpriteComponent has a texture.");
		ImGui::End();
		return;
	}
	const std::string _texture = _shape->GetTexturePath() + "." + ExtensionOf(_shape->GetTextureType());
	const sf::Image* _image = SpriteTools::ImageOf(_texture);
	const sf::Texture* _picture = ThumbnailOf(ContentPath::Resolve("Textures", _texture));
	if (!_image || !_picture)
	{
		EditorUI::Status(NotifyType::Error, "Could not read the picture %s", _texture.c_str());
		ImGui::End();
		return;
	}

	const IRect _area = AreaOf(*_shape, *_image);
	const IRect _opaque = SpriteTools::OpaqueBounds(*_image, _area, state.threshold);
	const bool _rectangle = _shape->GetShapeType() == ShapeType::Rectangle;
	const FVector2 _size = _rectangle ? _shape->GetSize() : FVector2(static_cast<float>(_area.GetSize().x), static_cast<float>(_area.GetSize().y));
	const std::string _key = _texture + "|" + std::to_string(_area.GetPosition().x) + "," + std::to_string(_area.GetPosition().y) + "," + std::to_string(_area.GetSize().x) + ","
		+ std::to_string(_area.GetSize().y) + "|" + std::to_string(state.threshold) + "|" + std::to_string(state.tolerance);
	if (_key != state.outlineKey)
	{
		state.outlineKey = _key;
		state.outline = SpriteTools::TraceOutline(*_image, _area, state.threshold, state.tolerance);
	}

	// ---- Left: the picture.
	const float _panelWidth = 300.f;
	ImGui::BeginChild("##picture", ImVec2(std::max(100.f, ImGui::GetContentRegionAvail().x - _panelWidth - ImGui::GetStyle().ItemSpacing.x), 0.f), ImGuiChildFlags_Borders, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
	{
		const ImVec2 _min = ImGui::GetCursorScreenPos();
		const ImVec2 _avail = ImGui::GetContentRegionAvail();
		const ImVec2 _max(_min.x + _avail.x, _min.y + _avail.y);
		const ImVec2 _pictureSize(static_cast<float>(_image->getSize().x), static_cast<float>(_image->getSize().y));
		if (state.fitted != _texture)
		{
			state.fitted = _texture;
			state.zoom = std::max(0.05f, std::min((_avail.x - 40.f) / _pictureSize.x, (_avail.y - 40.f) / _pictureSize.y));
			state.pan = ImVec2((_avail.x - _pictureSize.x * state.zoom) * 0.5f, (_avail.y - _pictureSize.y * state.zoom) * 0.5f);
		}
		ImGui::InvisibleButton("##canvas", _avail, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
		const bool _hovered = ImGui::IsItemHovered();
		ImGuiIO& _io = ImGui::GetIO();
		const auto _toScreen = [&](const float _x, const float _y) { return ImVec2(_min.x + state.pan.x + _x * state.zoom, _min.y + state.pan.y + _y * state.zoom); };
		const auto _toPicture = [&](const ImVec2& _p) { return ImVec2((_p.x - _min.x - state.pan.x) / state.zoom, (_p.y - _min.y - state.pan.y) / state.zoom); };

		if (_hovered && _io.MouseWheel != 0.f)
		{
			const ImVec2 _before = _toPicture(_io.MousePos);
			state.zoom = std::clamp(state.zoom * (_io.MouseWheel > 0.f ? 1.15f : 1.f / 1.15f), 0.05f, 64.f);
			state.pan = ImVec2(_io.MousePos.x - _min.x - _before.x * state.zoom, _io.MousePos.y - _min.y - _before.y * state.zoom);
		}
		if (ImGui::IsItemActive() && (ImGui::IsMouseDragging(ImGuiMouseButton_Right, 0.f) || ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 0.f)))
			state.pan = ImVec2(state.pan.x + _io.MouseDelta.x, state.pan.y + _io.MouseDelta.y);

		ImDrawList* _draw = ImGui::GetWindowDrawList();
		_draw->PushClipRect(_min, _max, true);
		_draw->AddRectFilled(_min, _max, IM_COL32(28, 28, 30, 255));
		const ImVec2 _p0 = _toScreen(0.f, 0.f), _p1 = _toScreen(_pictureSize.x, _pictureSize.y);
		_draw->AddRectFilled(_p0, _p1, IM_COL32(52, 52, 56, 255));
		_draw->AddImage(TextureId(*_picture), _p0, _p1);
		if (state.showTransparent)
			if (const sf::Texture* _mask = SpriteTools::TransparencyMask(_texture, state.threshold))
				_draw->AddImage(TextureId(*_mask), _p0, _p1);

		// The part the sprite shows, the opaque pixels in it, the collider, the pivot.
		const float _ax = static_cast<float>(_area.GetPosition().x), _ay = static_cast<float>(_area.GetPosition().y);
		const float _aw = static_cast<float>(_area.GetSize().x), _ah = static_cast<float>(_area.GetSize().y);
		_draw->AddRect(_toScreen(_ax, _ay), _toScreen(_ax + _aw, _ay + _ah), IM_COL32(120, 160, 255, 255), 0.f, 0, 1.5f);
		if (_opaque.GetSize().x > 0)
			_draw->AddRect(_toScreen(static_cast<float>(_opaque.GetPosition().x), static_cast<float>(_opaque.GetPosition().y)),
				_toScreen(static_cast<float>(_opaque.GetPosition().x + _opaque.GetSize().x), static_cast<float>(_opaque.GetPosition().y + _opaque.GetSize().y)), IM_COL32(80, 220, 120, 255), 0.f, 0, 1.5f);
		if (state.showCollider && state.outline.points.size() >= 3)
		{
			std::vector<ImVec2> _line;
			for (const FVector2& _point : state.outline.points) _line.push_back(_toScreen(_point.x, _point.y));
			_draw->AddPolyline(_line.data(), static_cast<int>(_line.size()), IM_COL32(255, 210, 60, 255), ImDrawFlags_Closed, 2.f);
		}

		const FVector2 _pivot = _shape->GetPivot();
		const ImVec2 _pivotAt = _toScreen(_ax + _aw * _pivot.x, _ay + _ah * _pivot.y);
		if (_rectangle) SpriteTools::DrawPivot(_draw, _pivotAt);

		// Left click (or drag) in the sprite's part: the pivot goes there.
		if (_rectangle && ImGui::IsItemClicked(ImGuiMouseButton_Left)) state.draggingPivot = true;
		if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) state.draggingPivot = false;
		if (state.draggingPivot && _aw > 0.f && _ah > 0.f)
		{
			const ImVec2 _mouse = _toPicture(_io.MousePos);
			FVector2 _new(std::clamp((_mouse.x - _ax) / _aw, 0.f, 1.f), std::clamp((_mouse.y - _ay) / _ah, 0.f, 1.f));
			if (_io.KeyShift) _new = FVector2(std::round(_new.x * 4.f) / 4.f, std::round(_new.y * 4.f) / 4.f);	// quarters
			if (_new != _pivot) { Record(_context, "pivot"); _shape->SetPivot(_new); }
		}
		_draw->PopClipRect();

		const ImVec2 _mouse = _toPicture(_io.MousePos);
		ImGui::SetCursorScreenPos(ImVec2(_min.x + 6.f, _max.y - ImGui::GetTextLineHeightWithSpacing() - 2.f));
		ImGui::TextDisabled("Click: pivot (Shift: quarters)   Wheel: zoom   Right drag: move   Pixel %d, %d", static_cast<int>(std::floor(_mouse.x)), static_cast<int>(std::floor(_mouse.y)));
		ImGui::SetCursorScreenPos(ImVec2(_max.x - 44.f, _min.y + 6.f));
		if (ImGui::Button("Fit")) state.fitted.clear();
		EditorUI::Tooltip("Shows the whole picture.");
	}
	ImGui::EndChild();
	ImGui::SameLine();

	// ---- Right: the settings.
	ImGui::BeginChild("##spriteSettings", ImVec2(0.f, 0.f), ImGuiChildFlags_Borders);
	ImGui::TextDisabled("%s", _actor->GetName().c_str());
	ImGui::TextWrapped("%s  (%u x %u)", _texture.c_str(), _image->getSize().x, _image->getSize().y);
	ImGui::PushItemWidth(-110.f);

	ImGui::SeparatorText("Transparency");
	ImGui::Checkbox("Show transparent", &state.showTransparent);
	EditorUI::Tooltip("Tints the transparent pixels of the picture.");
	EditorUI::SliderInt("Alpha threshold", &state.threshold, 0, 254);
	EditorUI::Tooltip("A pixel whose alpha (0-255) is at or under this value counts as transparent, for the trim and the collider.");
	if (_opaque.GetSize().x > 0)
		ImGui::Text("Opaque: %d, %d  %d x %d", _opaque.GetPosition().x, _opaque.GetPosition().y, _opaque.GetSize().x, _opaque.GetSize().y);
	else
		ImGui::TextDisabled("No opaque pixel in the sprite");
	ImGui::BeginDisabled(!_rectangle || _opaque.GetSize().x <= 0 || (_opaque.GetPosition() == _area.GetPosition() && _opaque.GetSize() == _area.GetSize()));
	if (ImGui::Button("Trim to opaque pixels", ImVec2(-1.f, 0.f)))
	{
		Record(_context, "trim");
		// The sprite keeps its pixel size: it gets smaller by as much as the picture part does.
		const FVector2 _newSize(_size.x * _opaque.GetSize().x / static_cast<float>(_area.GetSize().x), _size.y * _opaque.GetSize().y / static_cast<float>(_area.GetSize().y));
		_shape->GetShape()->SetTextureRect(_opaque);
		_shape->SetSize(_newSize);
		LOG_MSG("Sprite Editor: " + _actor->GetName() + " trimmed to its opaque pixels");
	}
	ImGui::EndDisabled();
	EditorUI::Tooltip("Cuts the transparent border off: the sprite shows only the green rectangle (its texture rectangle), and gets smaller by as much. Rectangle sprites only.");

	ImGui::SeparatorText("Pivot");
	if (_rectangle)
	{
		FVector2 _pivot = _shape->GetPivot();
		if (SpriteTools::PivotButtons(_pivot)) { Record(_context, "pivot"); _shape->SetPivot(_pivot); }
		float _values[2] = { _pivot.x, _pivot.y };
		if (ImGui::DragFloat2("Pivot", _values, 0.005f, 0.f, 1.f, "%.3f"))
		{
			Record(_context, "pivot");
			_shape->SetPivot(FVector2(std::clamp(_values[0], 0.f, 1.f), std::clamp(_values[1], 0.f, 1.f)));
		}
		EditorUI::Tooltip("Point of the sprite put on the actor's position and that it turns around: 0,0 top left, 0.5,0.5 middle, 0.5,1 bottom middle. Or click on the picture.");
	}
	else
		ImGui::TextDisabled("Rectangle sprites only (a circle is centered, a polygon has its own (0, 0))");

	ImGui::SeparatorText("Collider");
	ImGui::Checkbox("Show collider", &state.showCollider);
	EditorUI::Tooltip("Draws the outline the collider would have (yellow).");
	EditorUI::SliderFloat("Tolerance", &state.tolerance, 0.5f, 20.f, "%.1f px");
	EditorUI::Tooltip("How far (in pixels of the picture) the collider may be from the real edge: higher, fewer points.");
	ImGui::Text("%d points", static_cast<int>(state.outline.points.size()));
	ImGui::BeginDisabled(state.outline.points.size() < 3);
	if (ImGui::Button("Generate collider", ImVec2(-1.f, 0.f)))
	{
		const std::string _name = "Colliders/" + std::filesystem::path(_texture).stem().string();
		const FVector2 _pivot = _rectangle ? _shape->GetPivot() : FVector2(0.5f, 0.5f);
		if (SpriteTools::MakeCollider(_context, *_actor, state.outline, _area, _size, _pivot, _name)) Notify("Collider " + _name + " made", NotifyType::Success);
		else Notify("Could not make the collider", NotifyType::Error);
	}
	ImGui::EndDisabled();
	EditorUI::Tooltip("Saves the yellow outline as Content/Shapes/Colliders/<texture>.kshape and gives it to the actor's PhysicsComponent (added if missing, shape Polygon). Only the biggest opaque part, without its holes.");

	ImGui::PopItemWidth();
	ImGui::EndChild();
	ImGui::End();
}
