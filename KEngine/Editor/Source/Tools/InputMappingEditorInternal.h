#pragma once
#include "InputEditorInternal.h"
#include "Input/InputPlayer.h"

// Shared by InputMappingEditor.cpp (window, lists, undo, save) and InputMappingEditorPanels.cpp (context, inspectors,
// capture, test). One action and one context are open at a time, each with its own unsaved changes.
namespace Krampus::InputMapping
{
	inline constexpr const char* DRAG_ACTION	= "KRAMPUS_INPUT_ACTION";
	inline constexpr const char* DRAG_BINDING	= "KRAMPUS_INPUT_BINDING";

	/// <summary>What the Inspector (right) shows.</summary>
	enum class Focus { None, Action, Binding };

	/// <summary>What is edited: what an undo step brings back.</summary>
	struct Document
	{
		std::string		actionName;		// empty: no action open
		InputAction		action;
		std::string		contextName;	// empty: no context open
		InputContext	context;
		int				binding	= -1;	// selected binding of the context
		Focus			focus	= Focus::None;
	};

	struct State
	{
		bool					open			= false;
		bool					focused			= false;
		Document				doc;
		bool					actionDirty		= false;	// differs from its file
		bool					contextDirty	= false;
		std::string				actionError;				// the file could not be read
		std::string				contextError;
		std::vector<Document>	undo, redo;
		std::string				lastKey;					// the same key a moment later: the same undo step
		double					lastKeyTime		= -10.0;

		char					search[64]		= "";
		char					newName[64]		= "";
		char					renameTo[64]	= "";
		std::string				renaming;					// "a:Name" or "c:Name" for the rename / delete popups
		std::string				deleting;

		// Open another one while there are unsaved changes, or close the window: asked first.
		std::string				pendingAction, pendingContext;
		bool					askDiscard		= false;
		bool					askClose		= false;

		// Capture of an input for the selected binding.
		bool					capturing		= false;
		bool					captureOpenPopup = false;
		int						captureFrames	= 0;
		double					captureStart	= 0.0;
		InputCaptureFilter		captureFilter;

		// Test: a private player reads the edited context and actions (never the game's players).
		bool					test			= false;
		std::unique_ptr<InputPlayer>	preview;
		bool					previewDirty	= true;
		std::vector<std::string>	previewLog;				// last events, newest last
	};

	State& Get();

	/// <summary>An asset of the engine (KEngine/Content/Input, "_internal/..."): shown, never saved by the editor.</summary>
	inline bool IsEngineAsset(const std::string& _name) { return _name.starts_with("_internal/"); }

	/// <summary>Before any change: one undo step. Same key as the last call a moment ago: no new step (a drag, typing).</summary>
	void PushUndo(const std::string& _key = "");
	/// <summary>After any change: the unsaved state and the test player are updated.</summary>
	void Changed();

	void RequestOpenAction(const std::string& _name);
	/// <summary>Saves a copy of the open action (or context), as edited, under a free name in the game's Content, and opens it.</summary>
	void DuplicateOpen(bool _action);
	void RequestOpenContext(const std::string& _name);

	/// <summary>The engine's InputManager (nullptr without an engine).</summary>
	class InputManager* GetInputManager(EditorContext& _context);

	// ---- Panels (InputMappingEditorPanels.cpp)

	/// <summary>Middle: the open context's settings and its bindings.</summary>
	void DrawContextPanel(EditorContext& _context);
	/// <summary>Right: the open action, or the selected binding.</summary>
	void DrawInspector(EditorContext& _context);
	/// <summary>Bottom: the test of the open context with the real devices.</summary>
	void DrawPreview(EditorContext& _context);
	/// <summary>The capture popup (opened by StartCapture).</summary>
	void DrawCapturePopup(EditorContext& _context);
	void StartCapture(int _binding);
	/// <summary>Adds a binding of _action to the open context (selected). Returns its index.</summary>
	int AddBinding(const std::string& _action);
	void DeleteBinding(int _binding);
	void DuplicateBinding(int _binding);
}
