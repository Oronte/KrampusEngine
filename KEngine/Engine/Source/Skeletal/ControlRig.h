#pragma once
#include "Graph/NodeGraph.h"
#include "Skeletal/SkeletonInstance.h"
#include <memory>
#include <string>
#include <vector>

// Control Rig (.krig): handles independent of the bones (controls), helper transforms (nulls), variables and a graph that turns
// them into a pose. It runs after the animation and before the skeleton's own IK constraints (SkeletalComponent.controlRig).
namespace Krampus
{

	/// <summary>What an element handle points at (the graph's Element pins carry handles).</summary>
	enum class RigElementKind : std::uint8_t { None, Bone, Control, Null };

	namespace RigElement
	{
		constexpr int Make(RigElementKind _kind, int _index) { return _index < 0 || _kind == RigElementKind::None ? -1 : (static_cast<int>(_kind) << 24) | _index; }
		constexpr RigElementKind Kind(int _handle) { return _handle < 0 ? RigElementKind::None : static_cast<RigElementKind>(_handle >> 24); }
		constexpr int Index(int _handle) { return _handle < 0 ? -1 : _handle & 0xFFFFFF; }
		const char* KindName(RigElementKind _kind);		// "bone", "control", "null" (the prefix of element texts)
	}

	/// <summary>Saved as ints: never reorder.</summary>
	enum class ControlType : std::uint8_t
	{
		Transform,		// moved, turned and scaled by hand
		Position,		// moved only
		Rotation,		// turned only
		Scale,			// scaled only
		Float,			// a number (Grip), drawn at its offset
		Integer,
		Bool,			// on / off (IKEnabled)
		Vector			// two numbers
	};
	const char* ControlTypeName(ControlType _type);

	/// <summary>Saved as ints: never reorder.</summary>
	enum class ControlShape : std::uint8_t { Circle, Square, Rectangle, Diamond, Cross, Arrow, RotationRing };
	const char* ControlShapeName(ControlShape _shape);

	/// <summary>A helper transform (a pivot, a group): never drawn in the game.</summary>
	struct RigNull
	{
		std::string		name;
		std::string		parent;			// element text ("bone:Body", "control:Hand", "null:Pivot"), empty: the character's root
		BoneTransform	offset;			// in the parent's space
	};

	/// <summary>
	/// A handle the animator moves or sets. Its space is its parent; its place is parent * offset * value, where the value keeps only
	/// what its type allows (a Position control has no rotation). Float / Integer / Bool controls hold a number, clamped to
	/// min..max when limited (Bool: 0 or 1).
	/// </summary>
	struct RigControl
	{
		std::string		name;
		ControlType		type		= ControlType::Transform;
		std::string		parent;
		BoneTransform	offset;
		BoneTransform	transform;					// default value (transform types)
		float			value		= 0.f;			// default value (Float, Integer, Bool)
		float			minValue	= 0.f, maxValue = 1.f;
		bool			limited		= false;
		FVector2		vector		= FVector2(0.f, 0.f);	// default value (Vector)
		ControlShape	shape		= ControlShape::Circle;
		float			size		= 12.f;			// pixels on screen, whatever the zoom
		std::uint32_t	color		= 0xF0B030FF;	// RGBA
		bool			visible		= true;
		bool			locked		= false;		// shown, not movable by hand
		std::string		category;

		bool IsTransform() const { return type <= ControlType::Scale; }
		/// <returns>_t with only what this type keeps (identity for non-transform types).</returns>
		BoneTransform Filter(const BoneTransform& _t) const;
		/// <returns>_v within the range and type (whole for Integer, 0/1 for Bool).</returns>
		float ClampValue(float _v) const;
	};

	struct RigVariable
	{
		std::string		name;
		PinType			type		= PinType::Float;		// Bool, Int, Float, Vector or Transform
		GraphValue		value;								// starting value
	};

	/// <summary>
	/// The .krig asset. Text format:
	///   version = 1
	///   skeleton = <.kskel name>
	///   null = name | parent | x y rotation sx sy shear
	///   control = name | type | parent | offset (6) | transform (6) | value min max limited | vx vy | shape size color | visible locked | category
	///   variable = name | type | value
	///   node / link / comment (NodeGraph)
	/// Elements are found by name; a bone renamed in the skeleton must be renamed in its rigs (Validate reports it).
	/// </summary>
	struct ControlRigAsset
	{
		static constexpr const char* EXTENSION = ".krig";

		std::string					skeleton;
		std::vector<RigNull>		nulls;
		std::vector<RigControl>		controls;
		std::vector<RigVariable>	variables;
		NodeGraph					graph;

		int FindControl(std::string_view _name) const;
		int FindNull(std::string_view _name) const;
		int FindVariable(std::string_view _name) const;

		/// <summary>Problems that stop the rig (unknown parents, cycles, bad values...); bones are checked when _skeleton is given.</summary>
		std::vector<std::string> Validate(const SkeletonAsset* _skeleton) const;

		std::string Encode() const;
		/// <summary>False only for a file that cannot be read; a rig that reads but cannot run (Validate, graph errors) loads, so it
		/// can be fixed in the editor: ControlRigInstance reports why it does not run.</summary>
		static bool Decode(std::string_view _text, ControlRigAsset& _out, std::vector<std::string>* _errors = nullptr);
		/// <summary>Writes Content/_name.krig (TextAssets: hot reload of the characters that use it).</summary>
		static bool Save(const std::string& _name, const ControlRigAsset& _asset);

		/// <summary>The rig node catalog (shared by every rig).</summary>
		static const NodeLibrary& Library();
		/// <summary>The rig of that name, decoded once and shared (null when missing or broken: reported once).</summary>
		static std::shared_ptr<const ControlRigAsset> Shared(const std::string& _name);
	};

	/// <summary>The handle of an element text ("bone:Arm") in this rig and skeleton; -1 when it names nothing.</summary>
	int ResolveRigElement(const ControlRigAsset& _rig, const SkeletonAsset& _skeleton, std::string_view _text);
	/// <summary>The text of a handle ("control:Hand"), empty for -1.</summary>
	std::string RigElementText(const ControlRigAsset& _rig, const SkeletonAsset& _skeleton, int _handle);

	class ControlRigInstance;

	/// <summary>What rig nodes act on during a solve: the pose being built and the rig's runtime values.</summary>
	class RigContext
	{
	public:
		RigContext(ControlRigInstance& _rig, const SkeletonAsset& _skeleton, std::span<BoneTransform> _local, std::span<Affine2D> _world, const Affine2D& _root);

		const SkeletonAsset&	skeleton;
		std::span<BoneTransform>	local;
		std::span<Affine2D>			world;
		const Affine2D&			root;
		ControlRigInstance&		rig;

		bool Valid(int _element) const;
		bool IsBone(int _element) const { return RigElement::Kind(_element) == RigElementKind::Bone && Valid(_element); }
		/// <returns>The element's matrix in the level (bones: their world matrix).</returns>
		Affine2D Global(int _element) const;
		/// <returns>The element's matrix in its parent's space.</returns>
		Affine2D Local(int _element) const;
		Affine2D ParentGlobal(int _element) const;
		int Parent(int _element) const;
		/// <summary>Moves the element so its global (or local) matrix goes toward _target by _weight. Bones: the pose (world refreshed);
		/// controls: their value (filtered by type); nulls: their offset.</summary>
		void SetGlobal(int _element, const Affine2D& _target, float _weight);
		void SetLocal(int _element, const Affine2D& _target, float _weight);
		/// <summary>Reports a problem of a node once (shown in the editor, logged once).</summary>
		void Warn(std::uint32_t _node, const std::string& _message);
	};

	/// <summary>
	/// A rig running on one character: its own control values, null offsets and variables. Bind it to its skeleton (SetAsset), set
	/// the controls, then give it to SkeletonInstance::UpdateWorld, which calls ModifyPose after the animation.
	///
	/// State and frames: what the graph writes to controls and nulls lasts one solve (each solve starts again from the values set by
	/// code or by hand); variables last between frames. A frame is one Advance: solving twice in a frame (Tick, then Draw) starts the
	/// second solve from the same variables, so both give the same pose.
	/// </summary>
	class ControlRigInstance : public PoseModifier
	{
	public:
		/// <summary>Binds and compiles; false (and Problems) when the rig cannot run on that skeleton. Values go back to their defaults.</summary>
		bool SetAsset(std::shared_ptr<const ControlRigAsset> _rig, std::shared_ptr<const SkeletonAsset> _skeleton);
		const ControlRigAsset* GetAsset() const { return asset.get(); }
		const SkeletonAsset* GetSkeleton() const { return skeleton.get(); }
		bool IsReady() const { return ready; }
		/// <summary>Why the rig does not run, then the problems its nodes met while running (each once).</summary>
		const std::vector<std::string>& Problems() const { return problems; }
		const CompiledGraph& GetCompiled() const { return compiled; }
		const std::vector<GraphValue>& GetSlots() const { return slots; }

		// ---- Controls (index in the asset); false for a bad index or a value of the wrong type
		int FindControl(std::string_view _name) const { return asset ? asset->FindControl(_name) : -1; }
		bool SetControlTransform(int _control, const BoneTransform& _value);
		bool SetControlValue(int _control, float _value);		// Float, Integer, Bool
		bool SetControlVector(int _control, FVector2 _value);
		/// <summary>Places a transform control so its matrix in the level is _global (as of the last Apply's parents).</summary>
		bool SetControlGlobal(int _control, const Affine2D& _global);
		const BoneTransform& GetControlTransform(int _control) const;
		float GetControlValue(int _control) const;
		FVector2 GetControlVector(int _control) const;
		/// <summary>The control's matrix in the level as of the last Apply (its shape's place).</summary>
		Affine2D GetControlGlobal(int _control) const;
		Affine2D GetNullGlobal(int _null) const;
		/// <summary>Back to the asset's values (controls, nulls, variables), and Setup runs again at the next solve.</summary>
		void Reset();

		/// <summary>Advances the rig's clock (Time and Delta Time nodes) and starts a new frame.</summary>
		void Advance(float _deltaTime);
		float GetTime() const { return time; }

		/// <summary>Runs Setup (first time) then Forward Solve on the pose; for another skeleton nothing. When the graph cannot run
		/// but the hierarchy is sound, only places the controls and nulls (the pose is not changed).</summary>
		void ModifyPose(const SkeletonAsset& _skeleton, std::span<BoneTransform> _local, std::span<Affine2D> _world, const Affine2D& _root) override;

	private:
		friend class RigContext;
		friend struct RigNodeAccess;

		std::shared_ptr<const ControlRigAsset>	asset;
		std::shared_ptr<const SkeletonAsset>	skeleton;
		CompiledGraph							compiled;
		GraphResolver							resolver;
		std::vector<GraphValue>					slots;
		std::vector<BoneTransform>				controlTransforms;
		std::vector<float>						controlValues;
		std::vector<FVector2>					controlVectors;
		std::vector<BoneTransform>				nullOffsets;
		std::vector<BoneTransform>				controlWork, nullWork;		// what the graph changes during one solve
		std::vector<GraphValue>					variables;
		std::vector<GraphValue>					variablesBefore, slotsBefore;	// at the start of this frame's first solve
		bool									setupBefore		= false;
		std::uint64_t							frame			= 0, solvedFrame = ~0ull;
		std::vector<Affine2D>					controlGlobals, nullGlobals;	// as of the last Apply
		std::vector<int>						controlParents, nullParents;	// handles
		std::vector<std::string>				problems;
		size_t									bindProblems	= 0;	// problems before the run-time ones
		bool									ready			= false;
		bool									placeable		= false;	// the hierarchy is sound (controls placed even when the graph does not run)
		bool									setupDone		= false;
		float									time			= 0.f, deltaTime = 0.f;
	};

}
