#pragma once
#include "EditorContext.h"
#include "Curves/RichCurve.h"
#include <imgui.h>
#include <functional>

// Shared by CurveEditor.cpp (window, list, toolbar), CurveEditorPanels.cpp (details, previews) and CurveEditorGraph.cpp (the graph).
// A curve has 1 channel (Float), 2 (Vector: X Y) or 4 (LinearColor: R G B A). The keys of one channel are edited at a time:
// the current channel lives in State::edit, the others in State::asset (Snapshot() puts them together).
namespace Krampus::CurveEditor
{
	enum class Drag { None, Keys, Arrive, Leave, Box, Scrub };

	// The buttons and shortcuts 1 to 5, like Unreal: Cubic Auto, Cubic User, Cubic Break, Linear, Constant.
	enum class KeyMode { Auto, User, Break, Linear, Constant, Count };

	struct State
	{
		bool						open			= false;
		bool						focused			= false;	// last frame: the window or one of its children had the focus
		std::string					current;							// name of the curve being edited (empty: none)
		CurveAsset					asset;								// the curve as edited; its current channel is in edit
		int							channel			= 0;			// the channel being edited
		RichCurve					edit;								// the keys of that channel, as edited (saved with Save)
		std::vector<char>			hidden;								// one per channel: not drawn in the graph
		std::vector<char>			selected;							// one per key of edit
		bool						dirty			= false;
		std::vector<CurveAsset>		undo, redo;

		// View: the time and value ranges shown by the graph.
		float						timeMin			= -0.1f, timeMax = 1.1f;
		float						valueMin		= -0.1f, valueMax = 1.1f;
		bool						frameNext		= true;			// frame the curve on the next draw
		bool						snap			= true;			// keys snap to the grid lines
		bool						showExtrapolation = true;
		bool						showAllTangents	= false;		// tangent handles on every key, not only the selected ones
		float						scrubTime		= 0.f;			// the time cursor: the value of the curve there is shown
		ImVec2						graphSize		= ImVec2(600.f, 300.f);	// pixels of the plot, last frame (grid steps, snapping)

		// Mouse.
		Drag						drag			= Drag::None;
		int							dragKey			= -1;			// the key (index in dragOrigin) or the tangent being dragged
		ImVec2						dragStart;
		RichCurve					dragOrigin;						// the curve when the drag started
		std::vector<char>			dragOriginSelected;
		bool						dragUndoPushed	= false;		// the undo step of the drag is taken
		bool						colorUndoPushed	= false;		// the undo step of the color being picked is taken
		int							menuKey			= -1;			// the key the right click menu is for (-1: the graph)
		float						menuTime		= 0.f, menuValue = 0.f;	// where the right click was
		bool						graphHovered	= false;
		float						mouseTime		= 0.f;			// where the mouse is in the graph (for Paste)

		std::string					pendingOpen;					// a curve to open once the unsaved changes are saved or dropped
		bool						askDiscard		= false;
		char						newName[64]		= "";
		CurveType					newType			= CurveType::Float;
		char						renameTo[64]	= "";

		// Set by an editor that embeds the graph (DrawWidget): PushUndo calls it instead of keeping its own steps.
		std::function<void()>		onPushUndo;
	};

	/// <returns>The state the functions work on: the Curve Editor window's, or the one a Scope gave.</returns>
	State& Get();

	/// <summary>While it lives, every function of CurveEditor works on _state (an editor that embeds the curve widget).</summary>
	class Scope
	{
	public:
		explicit Scope(State& _state);
		~Scope();
		Scope(const Scope&) = delete;
		Scope& operator=(const Scope&) = delete;
	private:
		State* previous;
	};

	/// <summary>The key tools of the toolbar: Frame, Snap, the 5 modes, Flatten, Straighten, (Presets), Extrapolation, All tangents.</summary>
	void DrawKeyTools(bool _presets);

	/// <summary>The shortcuts of the keys (copy, paste, delete, frame, select all, modes): call while the graph's window has the focus.</summary>
	void HandleKeyShortcuts();

	/// <returns>The whole curve, with the current channel as edited.</returns>
	CurveAsset Snapshot();

	/// <summary>Replaces the whole curve (Load, Undo, Redo, Preset of a type): the channel stays if it still exists.</summary>
	void Restore(const CurveAsset& _asset);

	/// <summary>Edits another channel (the selection is cleared).</summary>
	void SetChannel(int _channel);

	/// <returns>The keys of a channel (the edited ones for the current channel).</returns>
	const RichCurve& Channel(int _channel);

	bool IsVisible(int _channel);

	/// <returns>The color a channel is drawn with: the curve color for Float, red green (blue, white) for X Y (B, A).</returns>
	ImU32 ChannelColor(CurveType _type, int _channel);

	/// <summary>Before any change of the keys: one undo step.</summary>
	void PushUndo();

	bool IsSelected(int _index);
	int SelectedCount();
	void SelectOnly(int _index);
	void ClearSelection();

	/// <summary>Sorts the keys by time and sets the Auto tangents, the selection follows its keys.</summary>
	void SortKeepSelection();

	/// <summary>Adds a key (Cubic Auto, or the interpolation of the key before it), selected alone. Returns its index.</summary>
	int AddKey(float _time, float _value);

	/// <summary>
	/// LinearColor curve: the color at _time becomes _rgba (a key on R, G, B and A there: an existing key at that time
	/// is changed, else one is added). The undo step is not taken.
	/// </summary>
	void SetColorAt(float _time, const float _rgba[4]);

	void SetMode(KeyMode _mode);
	void FlattenTangents();
	void StraightenTangents();
	void DeleteSelected();
	void CopySelected();
	void PasteAt(float _time);
	void SelectAll();

	/// <summary>Shows the selected keys (or all of them when none is selected) in the graph.</summary>
	void Frame();

	/// <summary>The graph: grid, curve, keys, tangent handles, time cursor, and the mouse.</summary>
	void DrawGraph();

	/// <summary>The right click menu of the graph (opened by DrawGraph): of the selected keys, or of the place clicked.</summary>
	void DrawGraphMenu();

	/// <summary>Snaps a time or a value to the minor lines of the grid (when Snap is on).</summary>
	float SnapTime(float _time);
	float SnapValue(float _value);

	/// <summary>Distance between two lines of the grid, for a view of _range units over _pixels.</summary>
	float GridStep(float _range, float _pixels);

	/// <summary>
	/// A small picture of a curve of Content/Curves, between its first and last keys (Inspector, Content): a line per channel,
	/// or the gradient of a LinearColor curve.
	/// </summary>
	void DrawPreview(ImDrawList* _draw, const ImVec2& _min, const ImVec2& _max, const std::string& _curve);
	void DrawPreview(ImDrawList* _draw, const ImVec2& _min, const ImVec2& _max, const CurveAsset& _curve);

	/// <summary>The panel right of the graph: channels, extrapolations, time cursor, selected key, every key.</summary>
	void DrawDetails();
}
