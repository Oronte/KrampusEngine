#pragma once
#include "EditorContext.h"
#include "Skeletal/SkeletonInstance.h"
#include "Skeletal/SkeletalAnimation.h"
#include "SkeletalEditing.h"
#include "CurveEditorInternal.h"
#include <SFML/Graphics/RenderTexture.hpp>
#include <imgui.h>
#include <memory>
#include <unordered_map>

// Shared by the Skeletal Editor's files: SkeletalEditor.cpp (windows, files, undo, toolbar), SkeletalEditorViewport.cpp (picture,
// bones, gizmo, bone creation), SkeletalEditorSetup.cpp (hierarchy, inspector of the setup), SkeletalEditorAnimate.cpp (timeline,
// dope sheet, curves, events, inspector of the pose).
// One window per skeleton (.kskel). Setup mode edits the skeleton; Animate mode edits one of its animations (.kskanim): the pose
// shown is the animation at the time cursor, and every change of the pose is keyed at once (auto key).
namespace Krampus::SkeletalEditor
{
	enum class Mode { Setup, Animate };
	enum class Tool { Select, Move, Rotate, Scale, Create };
	enum class Pick { None, Bone, Slot, Socket, Ik };

	// One file being edited: its undo steps (the file's text before each change) and whether it waits to be saved.
	struct Document
	{
		std::vector<std::string>	undo, redo;
		std::string					lastKey;		// changes with the same key in a row are one undo step (a drag)
		std::string					savedText;		// what the file held when read or saved (a change on disk is noticed)
		bool						dirty	= false;
	};

	struct Instance
	{
		std::string						file;			// the skeleton's name (no extension)
		SkeletonAsset					skeleton;
		Document						skeletonDoc;
		std::string						animationName;	// empty: no animation open
		SkeletalAnimation				animation;
		Document						animationDoc;

		SkeletonInstance				preview;		// pose and slots shown
		unsigned						skeletonVersion	= 1, previewVersion = 0;	// the preview is rebuilt when they differ
		unsigned						seenTextVersion	= 0;	// TextAssets::Version when the files were last compared with the disk

		Mode							mode			= Mode::Setup;
		Tool							tool			= Tool::Select;
		Pick							pick			= Pick::None;
		int								picked			= -1;	// index of the bone / slot / socket picked
		std::string						skin			= SkeletonAsset::DEFAULT_SKIN;	// the skin shown and edited
		bool							showBones		= true;

		// View: skeleton-space point at the middle of the viewport, pixels per unit.
		FVector2						center			= FVector2(0.f, 0.f);
		float							zoom			= 2.f;
		bool							frameNext		= true;
		std::unique_ptr<sf::RenderTexture>	target;
		std::unordered_map<std::string, std::shared_ptr<sf::Texture>>	textures;
		std::vector<sf::Vertex>			vertices;
		std::vector<SkeletonInstance::Batch>	batches;

		// Mouse in the viewport.
		bool							dragging		= false;
		FVector2						dragStart;		// skeleton space
		BoneTransform					dragOrigin;		// the picked thing's local transform when the drag started
		float							dragAngle		= 0.f;
		unsigned						dragChannels	= 0;	// channels the drag changes (auto key)

		// Animate.
		float							time			= 0.f;
		bool							playing			= false;
		bool							loop			= true;
		std::vector<SkeletalEditing::KeyRef>	keys;			// keys selected in the dope sheet
		SkeletalEditing::Clipboard		clipboard;
		float							keyDragStart	= 0.f, keyDragApplied = 0.f;
		bool							keyDragging		= false;
		bool							boxSelecting	= false;
		ImVec2							boxStart;
		float							dopeZoom		= 200.f;	// pixels per second
		float							dopeScroll		= 0.f;		// time at the left edge
		std::vector<std::uint32_t>		expanded;		// bones whose channel rows are shown
		float							scaleFactor		= 2.f;

		// Curves of the picked bone (the Curve Editor's widget).
		CurveEditor::State				curves;
		int								curveGroup		= 2;	// 0 Position, 1 Rotation... see CURVE_GROUPS
		std::uint32_t					curveBone		= 0;
		CurveAsset						curveSynced;			// what the widget was last given (a change elsewhere reloads it)
		bool							curveReady		= false;

		// Meshes (Setup): how the next mesh is made, and weight painting on the picked slot's picture.
		int								meshColumns		= 4, meshRows = 4;
		bool							meshFit			= true;		// leave out the empty cells of the picture
		std::vector<int>				weightBones;				// bones Auto weights uses
		int								weightBonesSlot	= -1;		// the slot they were chosen for (reset on another slot)
		bool							weightPaint		= false;
		int								paintBone		= -1;
		float							brushRadius		= 40.f;		// screen pixels
		float							brushStrength	= 0.5f;		// weight per second at the brush's center
		bool							brushRemove		= false;

		char							newAnimation[64]	= "";
		char							renameBuffer[64]	= "";
		bool							open			= true;
		bool							focus			= true;
	};

	// ---- SkeletalEditor.cpp

	/// <summary>Before a change of the skeleton: one undo step (unless _key repeats), marks it to save, rebuilds the preview.</summary>
	void ChangeSkeleton(Instance& _instance, const std::string& _key = "");
	/// <summary>Before a change of the animation: same for the animation file.</summary>
	void ChangeAnimation(Instance& _instance, const std::string& _key = "");
	/// <summary>Opens an animation of this skeleton (saves the one open first). Empty: closes it.</summary>
	void OpenAnimation(Instance& _instance, const std::string& _name);
	const sf::Texture* TextureOf(Instance& _instance, const std::string& _name);
	ImU32 Rgba(std::uint32_t _rgba, float _alpha = 1.f);
	std::uint32_t PackColor(const float _rgba[4]);
	void UnpackColor(std::uint32_t _rgba, float _out[4]);
	/// <summary>Index of the bone the picked thing is on (the bone itself, a slot's, a socket's), -1 when none.</summary>
	int PickedBone(const Instance& _instance);

	// ---- SkeletalEditorViewport.cpp

	/// <summary>Updates the pose shown (rest pose, or the animation at the time cursor) and the world matrices.</summary>
	void UpdatePreview(Instance& _instance);
	void DrawViewport(EditorContext& _context, Instance& _instance);

	// ---- SkeletalEditorSetup.cpp

	void DrawHierarchy(Instance& _instance);
	void DrawSetupInspector(Instance& _instance);

	// ---- SkeletalEditorMesh.cpp

	/// <summary>The mesh part of a picture's inspector: make / remove the mesh, bones for Auto weights, weight paint settings, weight table.</summary>
	void DrawMeshInspector(Instance& _instance, int _skin, int _entry);
	/// <summary>The region the slot shows, as an entry of the skeleton's skins (null when none).</summary>
	RegionAttachment* ShownRegion(Instance& _instance, int _slot);
	/// <summary>True while weight painting applies: Setup, a slot picked whose picture is a mesh, painting on, a bone to paint.</summary>
	bool PaintingWeights(Instance& _instance);
	/// <returns>The color of a weight on the heat map (blue 0, green 0.5, red 1).</returns>
	std::uint32_t WeightColor(float _weight, std::uint8_t _alpha);

	// ---- SkeletalEditorAnimate.cpp

	void DrawAnimationBar(Instance& _instance);
	void DrawPoseInspector(Instance& _instance);
	void DrawAnimationPanels(Instance& _instance);
	/// <summary>Moves the time cursor while playing (called once a frame).</summary>
	void AdvancePlayback(Instance& _instance, float _deltaTime);
	/// <summary>Keys the channels of a bone from the pose shown (Animate mode).</summary>
	void KeyPose(Instance& _instance, int _bone, unsigned _channels, const std::string& _undoKey);
}
