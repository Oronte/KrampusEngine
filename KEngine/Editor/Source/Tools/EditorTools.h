#pragma once
#include "EditorContext.h"
#include "Curves/RichCurve.h"

// The tool windows: Open* from menus and pickers, Draw* every frame by EditorLayer.
namespace Krampus
{
	/// <summary>Opens the Animation Editor window (it edits the animation component of the selected actor or widget).</summary>
	void OpenAnimationEditor();
	/// <summary>Opens an animation file (.kanim, name without extension) in its own Animation Editor window, or brings it to the front.</summary>
	void OpenAnimationFile(const std::string& _name);
	/// <summary>Saves the animation files that have changes.</summary>
	void SaveAnimationEditorChanges();
	void DrawAnimationEditor(EditorContext& _context);

	/// <summary>Opens a skeleton (.kskel, name without extension) in its Skeletal Editor window (Setup), or brings it to the front.</summary>
	void OpenSkeletalEditor(const std::string& _skeleton);
	/// <summary>Opens a skeletal animation (.kskanim) in its skeleton's Skeletal Editor window (Animate).</summary>
	void OpenSkeletalAnimation(const std::string& _animation);
	/// <summary>Saves the skeletons and animations that have changes.</summary>
	void SaveSkeletalEditorChanges();
	void DrawSkeletalEditor(EditorContext& _context);

	/// <summary>Opens a Control Rig (.krig, name without extension) in its own window, or brings it to the front.</summary>
	void OpenControlRigEditor(const std::string& _rig);
	/// <summary>Saves the rigs that have changes.</summary>
	void SaveControlRigEditorChanges();
	void DrawControlRigEditor(EditorContext& _context);

	/// <summary>Opens the Shader Editor, on the shader _name (Content/Shaders, without extension) when it is given.</summary>
	void OpenShaderEditor(const std::string& _name = "");
	void DrawShaderEditor(EditorContext& _context);
	/// <summary>Saves the shader being edited if it has changes (before a hot reload).</summary>
	void SaveShaderEditorChanges();
	/// <summary>The widget of one shader parameter (Shader Editor, Inspector). Returns true when the value changed.</summary>
	bool DrawShaderParam(const struct ShaderParam& _param, std::string& _value);

	/// <summary>Opens the Animation Graph (the state machine of the selected AnimationComponentSM: transitions and their conditions).</summary>
	void OpenAnimationGraph();
	/// <summary>Opens a graph file (.kanimgraph, name without extension) in its own Animation Graph window, or brings it to the front.</summary>
	void OpenAnimationGraphFile(const std::string& _name);
	void SaveAnimationGraphChanges();
	void DrawAnimationGraph(EditorContext& _context);

	/// <summary>Opens a particle preset (.kparticles), material (.kmaterial) or data asset (.kdata) in its own window, or brings it to the front.</summary>
	void OpenObjectAsset(const std::string& _name, const std::string& _extension);
	void SaveObjectAssetChanges();
	void DrawObjectAssetEditors(EditorContext& _context);

	/// <summary>The search box of every command (Ctrl+K): scene, Play, Compile, tools, add or select an actor.</summary>
	void OpenCommandPalette();
	void DrawCommandPalette(EditorContext& _context);

	/// <summary>Opens the Network window (host, join, players, messages).</summary>
	void OpenNetworkWindow();
	void OpenProfiler();
	/// <summary>Opens the Sprite Editor (Tools > Sprite Editor): transparency, trim, pivot and collider of the selected actor's sprite.</summary>
	void OpenSpriteEditor();
	void DrawSpriteEditor(EditorContext& _context);
	/// <summary>Opens the History window (Edit > History): the undo steps, a click goes back or forward to one.</summary>
	void OpenHistoryWindow();
	/// <summary>The Build window: the Error List (or the raw Output) of the last builds. _output: its Output tab.</summary>
	void OpenBuildWindow(bool _output);
	void DrawBuildWindow(EditorContext& _context);
	/// <summary>Goes to the next (1) or previous (-1) error of the build shown, and opens its file at its line.</summary>
	void BuildErrorStep(int _step);
	/// <returns>The errors of the build the Error List shows (the newest when it was never opened).</returns>
	int BuildErrorCount();
	void DrawHistoryWindow(EditorContext& _context);
	void DrawProfiler(EditorContext& _context);
	void DrawNetworkWindow(EditorContext& _context);

	/// <summary>Opens the Shape Editor (the polygons of Content/Shapes), on _shape when it is given.</summary>
	void OpenShapeEditor(const std::string& _shape = "");
	void DrawShapeEditor(EditorContext& _context);
	/// <summary>Saves the shape being edited if it has changes (before a hot reload, which would lose them).</summary>
	void SaveShapeEditorChanges();

	/// <summary>The curve a new curve file starts with (a few keys to drag).</summary>
	CurveAsset DefaultCurve(CurveType _type);
	/// <summary>The text a new sprite shader starts with.</summary>
	const char* DefaultShaderSource();

	/// <summary>Opens the Curve Editor (the float curves of Content/Curves), on _curve when it is given.</summary>
	void OpenCurveEditor(const std::string& _curve = "");
	void DrawCurveEditor(EditorContext& _context);
	/// <summary>Saves the curve being edited if it has changes (before a hot reload, which would lose them).</summary>
	void SaveCurveEditorChanges();
	/// <summary>True while the Curve Editor has the focus: Undo, Copy, Paste and Save act on the curve, not on the scene.</summary>
	bool CurveEditorFocused();

	/// <summary>Opens the Input Mapping Editor (Tools > Input Mapping Editor), on an action and / or a context when given.</summary>
	void OpenInputMappingEditor(const std::string& _action = "", const std::string& _context = "");
	void DrawInputMappingEditor(EditorContext& _context);
	/// <summary>Saves the open action and context if they have changes (before a hot reload, which would lose them).</summary>
	void SaveInputMappingChanges();
	/// <summary>True while the Input Mapping Editor has the focus: Undo, Redo, Save, Delete and Duplicate act on it, not on the scene.</summary>
	bool InputMappingEditorFocused();

	/// <summary>True while the Console has the keyboard: Ctrl+C, Ctrl+A and the arrows act on its lines, not on the scene.</summary>
	bool ConsoleFocused();

	/// <summary>Opens the Input Debugger (Tools > Input Debugger): devices, players, contexts, actions and history, live.</summary>
	void OpenInputDebugger();
	void DrawInputDebugger(EditorContext& _context);
}
