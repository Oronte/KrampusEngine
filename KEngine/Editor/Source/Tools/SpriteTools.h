#pragma once
#include "EditorContext.h"
#include "Utilities/Math/Polygon2D.h"
#include <imgui.h>
#include <functional>

namespace Krampus { struct AnimationClip; class ShapeObject; }

// What the Sprite Editor and the Animation Editor share: transparent pixels, pivot buttons, colliders traced from the picture.
namespace Krampus::SpriteTools
{
	/// <summary>Pixels of a picture of Content/Textures ("Folder/Name.png"), read once and kept. nullptr if it cannot be read.</summary>
	const sf::Image* ImageOf(const std::string& _texture);

	/// <summary>
	/// A picture where the transparent pixels (alpha at or under _threshold) are a tint and the others are clear: drawn over the
	/// picture to show what is transparent. Made again when the threshold changes.
	/// </summary>
	const sf::Texture* TransparencyMask(const std::string& _texture, const int& _threshold);

	/// <returns>The smallest rectangle of _area holding every pixel whose alpha is over _threshold (size 0: all transparent).</returns>
	IRect OpaqueBounds(const sf::Image& _image, const IRect& _area, const int& _threshold);

	/// <summary>
	/// Outline of the biggest opaque part of _area (alpha over _threshold), in pixels of the picture, simplified so that no point
	/// is more than _tolerance pixels away from the real edge. Holes are ignored. Empty when nothing is opaque.
	/// </summary>
	Polygon2D TraceOutline(const sf::Image& _image, const IRect& _area, const int& _threshold, const float& _tolerance);

	/// <summary>
	/// The outline (pixels of the picture, inside _area) in the coordinates of a sprite _size big with this pivot, saved as the shape
	/// _name of Content/Shapes and given to the PhysicsComponent of _actor (added when missing). One undo step.
	/// </summary>
	bool MakeCollider(EditorContext& _context, Actor& _actor, const Polygon2D& _outline, const IRect& _area, const FVector2& _size, const FVector2& _pivot, const std::string& _name);

	/// <summary>Nine small buttons (corners, edges, middle) that set the pivot. Returns true when one was clicked.</summary>
	bool PivotButtons(FVector2& _pivot);

	/// <summary>Draws the pivot: a cross in a circle.</summary>
	void DrawPivot(ImDrawList* _draw, const ImVec2& _at);

	/// <summary>What the Animation Editor remembers of its sprite tools.</summary>
	struct FrameTools
	{
		bool	showTransparent	= false;
		int		threshold		= 10;
		float	tolerance		= 2.f;
	};

	/// <summary>
	/// The sprite tools of the Animation Editor for the frame shown: its opaque pixels, the pivot of the clip, a collider traced
	/// from the frame. _record makes the undo step (before a change), _apply gives the clips back to the component.
	/// </summary>
	void DrawFrameTools(EditorContext& _context, FrameTools& _tools, AnimationClip& _clip, const std::function<void(const char*)>& _record,
		const std::function<void()>& _apply, const std::string& _texture, const IRect& _frame, ShapeObject* _shape);

	/// <summary>Frees the pictures and masks. Called by EditorLayer::OnDetach (no GPU texture may outlive the module).</summary>
	void Clear();
}
