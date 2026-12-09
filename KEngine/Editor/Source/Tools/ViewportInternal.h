#pragma once
#include "EditorContext.h"
#include "Utilities/Math/Transform.h"
#include <imgui.h>
#include <array>
#include <optional>
#include <unordered_set>

// Shared by the Viewport files (EditorViewport, EditorCamera, EditorGizmo, ViewportItems, ViewportSnapping, ViewportTools, ViewportToolbar).
namespace Krampus
{
	class Actor;

	namespace Viewport
	{
		/// <summary>World units to ImGui screen pixels through the editor camera, for the picture drawn this frame.</summary>
		struct Mapping
		{
			ImVec2		min;
			ImVec2		max;
			FVector2	center;				// world point at the middle of the picture
			float		perUnit		= 1.f;	// screen pixels per world unit

			ImVec2 ToScreen(const FVector2& _world) const
			{
				return ImVec2((min.x + max.x) * 0.5f + (_world.x - center.x) * perUnit, (min.y + max.y) * 0.5f + (_world.y - center.y) * perUnit);
			}
			FVector2 ToWorld(const ImVec2& _screen) const
			{
				return FVector2(center.x + (_screen.x - (min.x + max.x) * 0.5f) / perUnit, center.y + (_screen.y - (min.y + max.y) * 0.5f) / perUnit);
			}
			bool Contains(const ImVec2& _screen) const { return _screen.x >= min.x && _screen.y >= min.y && _screen.x <= max.x && _screen.y <= max.y; }
			FVector2 WorldLow() const { return ToWorld(min); }
			FVector2 WorldHigh() const { return ToWorld(max); }
		};

		/// <summary>An actor that can be seen and picked this frame: its world bounds (sprite outline, else its position).</summary>
		struct Item
		{
			Actor*		actor	= nullptr;
			FVector2	low;
			FVector2	high;
			int			zOrder	= -1;
			bool		shaped	= false;	// has a sprite outline (else bounds = its position)
			bool		locked	= false;	// shown but not pickable (lock of the Hierarchy)
		};

		/// <summary>A camera place the user named (Ctrl+1..9 or the Bookmarks menu), saved per scene.</summary>
		struct Bookmark
		{
			std::string		name;
			FVector2		center;
			float			zoom	= 1.f;
		};

		/// <summary>A line of the measuring tool, in world units (never saved in the scene).</summary>
		struct Measure
		{
			FVector2	a;
			FVector2	b;
		};

		/// <summary>A smart guide drawn this frame (screen pixels) and its optional label.</summary>
		struct Guide
		{
			ImVec2		a;
			ImVec2		b;
			char		label[24]	= { };
			bool		gap			= false;	// an equal-gap mark (drawn with end ticks)
		};

		/// <summary>One snap axis remembered from the previous frame: hysteresis so the target does not flicker.</summary>
		struct SnapLock
		{
			bool	active	= false;
			float	value	= 0.f;	// world coordinate the moving edge sticks to
			int		edge	= 0;	// 0 low edge, 1 center, 2 high edge, 3 pivot of the dragged selection
			float	spanLow	= 0.f;	// the target's extent on the other axis (where the guide line goes)
			float	spanHigh	= 0.f;
		};

		/// <summary>Which single interaction owns the mouse in the Viewport now.</summary>
		enum class Interaction { None, CameraPan, Gizmo, BoxSelect, Measure, Placement };

		/// <summary>Everything the Viewport remembers between frames (EditorLayer::viewport). Editor only, never saved in a scene.</summary>
		struct State
		{
			Mapping					map;
			std::vector<Item>		items;			// visible actors this frame, in the level's order (reused: no allocation once grown)
			std::vector<FVector2>	scratch;		// reused buffer for outlines
			std::vector<ImVec2>		screenPoints;	// reused buffer for outlines on the screen
			bool					pictureHovered	= false;

			// Hover: the actor under the mouse, when it got there (name delay) and the fade of its outline.
			Actor*					hovered			= nullptr;
			double					hoveredSince	= 0.0;
			float					hoverFade		= 0.f;

			// Camera
			bool					spacePan		= false;	// this drag was started with Space + left button
			bool					rightDown		= false;	// the right button went down on the picture: a menu if let go without moving
			std::array<std::optional<Bookmark>, 9>	bookmarks;
			std::filesystem::path	bookmarksScene;
			bool					bookmarksLoaded	= false;
			int						lastBookmark	= -1;		// the one gone to last (Next / Previous)
			int						renaming		= -1;		// bookmark whose name is being typed
			char					renameText[64]	= { };

			// Box selection
			bool					boxRemove		= false;	// Alt: the rectangle takes out of the selection
			bool					boxAdd			= false;	// Ctrl or Shift: the rectangle adds to the selection

			// Gizmo: the transforms when the drag started, for Escape and for the pivot modes
			std::vector<std::pair<Actor*, Transform>>	dragStart;
			FVector2				pivotStart;
			const char*				dragLabel		= nullptr;	// the undo step recorded for this drag ("Move"...)
			bool					dragDuplicated	= false;	// Alt+drag: the copies were made by this drag
			class Level*			dragLevel		= nullptr;	// an undo swaps the level: the drag is dropped
			float					dragAxisAngle	= 0.f;		// radians: the gizmo axes when the drag started (Local space)
			FVector2				dragLow;	// bounds of the dragged selection when the drag started (snapping, guides)
			FVector2				dragHigh;
			bool					frameShown		= false;	// the resolution preview frame drawn last frame (a snap target)
			FVector2				frameLow;
			FVector2				frameHigh;
			bool					gizmoCanceled	= false;
			SnapLock				lockX;
			SnapLock				lockY;
			std::vector<Guide>		guides;
			float					guideFade		= 0.f;

			// Context menu (opened by a right click that did not move the view)
			bool					openMenu		= false;
			std::vector<Actor*>		menuUnder;		// actors under the mouse when it opened, front first
			FVector2				menuWorld;
			Actor*					menuActor		= nullptr;

			// Tools and modes
			bool					measureTool		= false;
			std::vector<Measure>	measures;
			int						measureDrag		= -1;	// measure whose end is being dragged
			int						measureEnd		= 0;	// 0 = a, 1 = b
			std::unordered_set<std::uint64_t>	isolated;	// actor ids shown in Isolation mode (empty: off)
			bool					immersive		= false;
			int						previewCamera	= 0;	// index among the CameraComponents of the level
			char					zoomText[16]	= { };
			ImGuiTextFilter			showFilter;		// search of the Show menu

			// Placement preview (a picture dragged from the Content browser)
			bool					placing			= false;
			std::filesystem::path	placingFile;

			float					gridStep		= 0.f;	// world units between the grid lines drawn this frame
			// Measures of the frame (Show > Stats)
			float					frameMs			= 0.f;
		};

		// ---- ViewportItems.cpp

		/// <summary>The outline of the actor's sprite in world units, in _out. False when it has no sprite.</summary>
		bool Outline(Actor* _actor, std::vector<FVector2>& _out);

		/// <summary>World bounds of the actor (sprite outline, else its position), using _scratch for the outline.</summary>
		void Bounds(Actor* _actor, FVector2& _low, FVector2& _high, std::vector<FVector2>& _scratch);

		/// <summary>True when the point is inside the actor: the shapes of its PhysicsComponent or the outline of its sprite.</summary>
		bool Hit(Actor* _actor, const FVector2& _point, std::vector<FVector2>& _scratch);

		/// <summary>Union of the bounds of these actors and of all their children. False when empty.</summary>
		bool BoundsOf(const std::vector<Actor*>& _actors, FVector2& _low, FVector2& _high, std::vector<FVector2>& _scratch, const bool& _children);

		/// <summary>Ease from 0 to 1 (cubic out), for the small fades.</summary>
		inline float EaseOut(const float& _t) { const float _u = 1.f - std::clamp(_t, 0.f, 1.f); return 1.f - _u * _u * _u; }

		/// <summary>Moves _value toward _goal in about _seconds, whatever the frame rate (0 seconds: at once).</summary>
		inline float Approach(const float& _value, const float& _goal, const float& _seconds, const float& _deltaTime)
		{
			if (_seconds <= 0.f) return _goal;
			const float _step = _deltaTime / _seconds;
			return _value < _goal ? std::min(_goal, _value + _step) : std::max(_goal, _value - _step);
		}

		/// <summary>The same color with its alpha multiplied.</summary>
		inline ImU32 Fade(const ImU32& _color, const float& _alpha)
		{
			const ImU32 _a = static_cast<ImU32>(((_color >> IM_COL32_A_SHIFT) & 0xFF) * std::clamp(_alpha, 0.f, 1.f));
			return (_color & ~IM_COL32_A_MASK) | (_a << IM_COL32_A_SHIFT);
		}

		/// <summary>Text with a dark rounded box behind it, at _at (top left).</summary>
		/// <returns>The header of a script class (Content/Scripts/**/<_className>.h), empty for an engine class.</returns>
		std::filesystem::path ScriptOf(const std::string& _className);

		/// <summary>In one of the Viewport popups: Escape closes it (ImGui only does it with keyboard navigation on).</summary>
		void CloseOnEscape();
		void Label(ImDrawList* _draw, const ImVec2& _at, const char* _text, const ImU32& _color = IM_COL32(255, 255, 255, 255), const float& _alpha = 1.f);

		/// <summary>Bookmarks of a scene, read from and written to Settings/Editor/CameraBookmarks.cfg.</summary>
		void LoadBookmarks(State& _state, const std::filesystem::path& _scene);
		void SaveBookmarks(const State& _state);
	}
}
