#pragma once
#include "Skeletal/Affine2D.h"
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace sf { class Image; }

namespace Krampus
{

	/// <summary>
	/// What a bone takes from its parent's world matrix P (its origin always follows P: origin = P * position).
	/// Saved as ints: never reorder.
	///   Full                    : world = P * local.
	///   NoRotationOrReflection  : P's linear part replaced by diag(|X axis of P|, |det P| / |X axis of P|): scale kept, no rotation, no mirror.
	///   NoScale                 : P's axes made unit length and perpendicular (X axis direction kept, mirror kept).
	///   NoScaleOrReflection     : same, never mirrored.
	///   TranslationOnly         : P's linear part ignored (identity).
	/// </summary>
	enum class BoneInherit : std::uint8_t
	{
		Full,
		NoRotationOrReflection,
		NoScale,
		NoScaleOrReflection,
		TranslationOnly
	};

	/// <summary>
	/// A bone of a skeleton asset. Stable id in files (never reused), index at runtime (bones are stored parents first).
	/// rest: the editable pose the rig and the animations start from. bind: the pose meshes are skinned against, changed only
	/// by an explicit SaveBindPose.
	/// </summary>
	struct BoneData
	{
		std::uint32_t	id			= 0;
		std::string		name;
		int				parent		= -1;		// index, always lower than the bone's own index; -1: a root
		BoneTransform	rest;
		BoneTransform	bind;
		float			length		= 0.f;		// along the bone's X axis, for drawing and IK
		BoneInherit		inherit		= BoneInherit::Full;
		// Joint limit: IK never sets the local rotation outside min..max (degrees, same values as the pose). FK and animations
		// are not limited (what they key is what is shown).
		bool			limited		= false;
		float			minRotation	= -180.f, maxRotation = 180.f;
		std::uint32_t	color		= 0x9AA6B8FF;	// editor only (RGBA)
	};

	/// <summary>A named transform on a bone (weapon, hand, effect...): follows the final pose.</summary>
	struct SocketData
	{
		std::uint32_t	id		= 0;
		std::string		name;
		int				bone	= -1;
		BoneTransform	local;
	};

	/// <summary>How an IK constraint is solved. Saved as ints: never reorder.</summary>
	enum class IkSolver : std::uint8_t
	{
		OneBone,		// bones[0] aims at the target (bones[1] = -1)
		TwoBone,		// bones[1] a direct child of bones[0]: exact, law of cosines, bend side chosen
		CCD,			// a chain bones[0] .. bones[1] (any depth): each bone in turn, tip to root, aims the tip at the target
		FABRIK			// the same chain: joint positions pulled to the target and back, then turned into rotations
	};

	/// <summary>
	/// An IK constraint (solved by ApplyIK after the animation, in file order) that brings a chain's tip (the end bone's origin +
	/// length along X) to the target bone's origin. The target is a bone, so it is moved like any bone: in the editor, by
	/// animations, by code. mix: 0 = pose untouched (FK), 1 = fully solved (IK); SkeletonInstance can override it per character.
	/// bendPositive (TwoBone): the joint goes to the side of positive angles (clockwise on screen, Y down); false: the other side.
	/// iterations (CCD, FABRIK): passes at most (stops earlier once the tip is on the target).
	/// Every solver keeps the chain's bones inside their joint limits.
	/// </summary>
	struct IkConstraintData
	{
		std::uint32_t	id				= 0;
		std::string		name;
		IkSolver		solver			= IkSolver::TwoBone;
		int				bones[2]		= { -1, -1 };	// start, end of the chain (OneBone: end = -1)
		int				target			= -1;
		float			mix				= 1.f;
		bool			bendPositive	= true;
		int				iterations		= 10;

		static constexpr int MAX_ITERATIONS = 100;
		bool IsChain() const { return solver == IkSolver::CCD || solver == IkSolver::FABRIK; }
	};

	/// <summary>How a slot is blended on what is behind it. Saved as ints: never reorder.</summary>
	enum class SlotBlend : std::uint8_t
	{
		Normal,
		Additive,
		Multiply
	};

	/// <summary>
	/// A place where a picture is drawn, on a bone (like Spine's slots). The order of the slots in SkeletonAsset::slots is the setup
	/// draw order (first drawn first, behind), independent of the bone hierarchy. A bone can have several slots.
	/// </summary>
	struct SlotData
	{
		std::uint32_t	id			= 0;
		std::string		name;
		int				bone		= -1;
		std::string		attachment;					// attachment shown at setup (looked up in the skins); empty: none
		std::uint32_t	color		= 0xFFFFFFFF;		// RGBA tint, multiplied with the attachment's
		SlotBlend		blend		= SlotBlend::Normal;
	};

	/// <summary>Part of a mesh vertex given to a bone.</summary>
	struct BoneWeight
	{
		int		bone	= -1;
		float	weight	= 0.f;
	};

	/// <summary>
	/// A point of a mesh. position: in skeleton space at the bind pose (the bones' bind transforms). uv: 0..1 inside the region's
	/// rectangle of the texture. weights: the bones that move it, summing to 1; empty: it follows the slot's bone rigidly.
	/// Drawn at world = sum of weight * (bone world * inverse of bone bind world) * position (linear blend skinning).
	/// </summary>
	struct MeshVertex
	{
		FVector2				position;
		FVector2				uv;
		std::vector<BoneWeight>	weights;
	};

	/// <summary>Triangles that replace a region's rectangle so bones can bend the picture. Empty: the plain rectangle.</summary>
	struct MeshData
	{
		std::vector<MeshVertex>	vertices;
		std::vector<int>		triangles;		// 3 vertex indices each

		bool Empty() const { return vertices.empty(); }
	};

	/// <summary>
	/// A picture on its slot's bone: a rectangle of a texture, placed by local (relative to the bone) and pivot. With a mesh, the
	/// mesh's triangles are drawn instead of the rectangle (local and pivot then only serve to make the mesh again).
	/// </summary>
	struct RegionAttachment
	{
		std::string		name;
		std::string		texture;					// "Folder/Name.png" of Content/Textures
		float			x = 0.f, y = 0.f, w = 0.f, h = 0.f;	// rectangle of the texture in pixels; w or h <= 0: the whole texture
		BoneTransform	local;
		FVector2		pivot		= FVector2(0.5f, 0.5f);	// point of the rectangle (0..1) put at local.position
		std::uint32_t	color		= 0xFFFFFFFF;
		MeshData		mesh;
	};

	/// <summary>
	/// A set of attachments for the slots: the same skeleton and animations with another look (armor, faction, color variant).
	/// Lookup rule (SkeletonInstance): the active skins are searched last to first, then the skin named "default".
	/// </summary>
	struct SkinData
	{
		struct Entry
		{
			int					slot	= -1;
			RegionAttachment	region;
		};

		std::string			name;
		std::vector<Entry>	entries;
	};

	/// <summary>
	/// A 2D skeleton (.kskel): bones and sockets, shared by every character that uses it (read-only at runtime: each instance
	/// keeps its own pose). Text file, read through TextAssets.
	///
	///   version = 1
	///   nextId = 4
	///   bone = id | name | parentId (0: none) | rest: x y rot sx sy shear | bind: x y rot sx sy shear | length | inherit | color
	///   socket = id | name | boneId | x y rot sx sy shear
	///   ik = id | name | boneId | end boneId (0: one bone) | targetBoneId | mix | bend (1 or -1) | solver | iterations   (in solving order)
	///   limit = boneId | min | max      (joint limit of a bone, degrees)
	///   slot = id | name | boneId | attachment | color | blend        (in draw order)
	///   skin = name
	///   region = skin | slotId | name | texture | x y w h | x y rot sx sy shear | pivotX pivotY | color
	///   mesh = skin | slotId | region name | a b c a b c ... (triangles) | x y u v [boneId:weight ...] ; x y u v ... (vertices)
	/// </summary>
	struct SkeletonAsset
	{
		static constexpr const char* EXTENSION = ".kskel";
		static constexpr int VERSION = 1;

		std::vector<BoneData>	bones;
		std::vector<SocketData>	sockets;
		std::vector<IkConstraintData>	iks;		// solving order
		std::vector<SlotData>	slots;		// setup draw order
		std::vector<SkinData>	skins;
		std::uint32_t			nextId	= 1;

		static constexpr const char* DEFAULT_SKIN = "default";

		// ---- Lookup (index or -1)
		int FindBone(const std::string& _name) const;
		int FindBoneById(std::uint32_t _id) const;
		int FindSocket(const std::string& _name) const;
		int FindIk(const std::string& _name) const;
		int FindSlot(const std::string& _name) const;
		int FindSkin(const std::string& _name) const;
		/// <returns>The region of that slot and name in one skin, or null.</returns>
		const RegionAttachment* FindRegion(int _skin, int _slot, const std::string& _name) const;
		bool IsDescendant(int _bone, int _ancestor) const;		// _bone is _ancestor or below it

		// ---- Structure. Every change keeps bones parents-first; indices may move (ids never do).

		/// <returns>The index of the new bone (rest and bind = _rest), or -1 for an invalid parent / non-finite transform.
		/// An empty or taken name is made unique.</returns>
		int AddBone(const std::string& _name, int _parent, const BoneTransform& _rest, float _length = 0.f);

		/// <summary>Removes the bone, its descendants, and their sockets and slots (with the slots' skin entries).</summary>
		bool RemoveBone(int _bone);

		/// <summary>
		/// Gives _bone a new parent (-1: root). Refused (false, _error set) when it would make a cycle. _keepWorld: the rest pose is
		/// changed so the bone stays where it is in skeleton space.
		/// </summary>
		bool SetParent(int _bone, int _parent, bool _keepWorld, std::string* _error = nullptr);

		/// <summary>Renames a bone; false when the name is empty or taken by another bone.</summary>
		bool RenameBone(int _bone, const std::string& _name);

		int AddSocket(const std::string& _name, int _bone, const BoneTransform& _local = {});

		/// <returns>Index of the new IK constraint (solved last; name made unique; bend side taken from the rest pose), or -1 for bad
		/// bones (see IkProblem).</returns>
		int AddIk(const std::string& _name, int _bone, int _childBone, int _target);
		bool RemoveIk(int _ik);

		/// <returns>Why that constraint cannot be solved (it is skipped then), or empty when it can. Not an error of the file: a
		/// change of hierarchy can break a chain, which the editor shows.</returns>
		std::string IkProblem(int _ik) const;

		/// <returns>The bones of an IK constraint from its start to its end (parents first), empty when it has an IkProblem.</returns>
		std::vector<int> IkChain(int _ik) const;

		/// <summary>Changes a constraint's solver and makes its end bone fit it (none for OneBone, a direct child for TwoBone, the
		/// deepest first-child descendant for chains). False when no bone fits (TwoBone or a chain on a bone without children).</summary>
		bool SetIkSolver(int _ik, IkSolver _solver);

		// ---- Slots, skins, attachments

		/// <returns>Index of the new slot (drawn in front of the others), or -1 for an invalid bone. The name is made unique.</returns>
		int AddSlot(const std::string& _name, int _bone, const std::string& _attachment = "");
		/// <summary>Removes the slot and its entries in every skin.</summary>
		bool RemoveSlot(int _slot);
		/// <summary>Moves a slot in the draw order (to index _to); the skins follow.</summary>
		bool MoveSlot(int _from, int _to);

		/// <returns>Index of the new skin (name made unique).</returns>
		int AddSkin(const std::string& _name);
		int DuplicateSkin(int _skin, const std::string& _name);
		bool RenameSkin(int _skin, const std::string& _name);
		bool RemoveSkin(int _skin);
		/// <summary>Adds the region to the skin for the slot, or replaces the one of the same name there. False for bad indices / name.</summary>
		bool SetRegion(int _skin, int _slot, const RegionAttachment& _region);

		// ---- Poses
		void SaveBindPose();		// bind = rest, every bone
		void RestoreBindPose();		// rest = bind, every bone

		// ---- Checks and files

		/// <returns>True when the asset is usable; else every problem found, one line each.</returns>
		bool Validate(std::vector<std::string>* _errors = nullptr) const;

		std::string Encode() const;

		/// <summary>Reads what Encode wrote. False (and _errors) for a broken file: _out is then left empty.</summary>
		static bool Decode(const std::string& _text, SkeletonAsset& _out, std::vector<std::string>* _errors = nullptr);

		static bool Load(const std::string& _name, SkeletonAsset& _out);
		static bool Save(const std::string& _name, const SkeletonAsset& _asset);

		/// <summary>
		/// The asset of that name, decoded once and shared by every user (read-only). Decoded again after any TextAssets save.
		/// Null (and the problems in the log) when the file is missing or broken.
		/// </summary>
		static std::shared_ptr<const SkeletonAsset> Shared(const std::string& _name);

	private:
		std::string UniqueBoneName(const std::string& _wanted, int _ignore = -1) const;
		/// <summary>Removes the slots for which _drop is true and fixes the skins.</summary>
		void DropSlots(const std::vector<bool>& _drop);
		/// <summary>Puts bones back parents-first (depth first, siblings keep their order) and fixes every index.</summary>
		void Reorder();
		/// <summary>Mesh weights after bones moved or went (_remap: old index -> new, -1 removed); weights renormalized.</summary>
		void RemapMeshBones(const std::vector<int>& _remap);
	};

	// ---- Forward kinematics (pure functions: nothing is allocated)

	/// <returns>The part of _parentWorld a bone with _mode builds on (its origin stays the parent's).</returns>
	Affine2D InheritedBasis(const Affine2D& _parentWorld, BoneInherit _mode);

	/// <summary>
	/// The world (skeleton space) matrix of every bone from its local pose, parents first. _local and _world have one entry per bone.
	/// _root places the whole skeleton (identity: skeleton space).
	/// </summary>
	void ComputeWorld(const SkeletonAsset& _skeleton, std::span<const BoneTransform> _local, std::span<Affine2D> _world, const Affine2D& _root = {});

	/// <summary>The local pose that puts a bone at _world under its parent's _parentWorld (the opposite of ComputeWorld for one bone).</summary>
	BoneTransform LocalFromWorld(const Affine2D& _parentWorld, BoneInherit _mode, const Affine2D& _world);

	/// <summary>The rest (or bind) pose of every bone, in order.</summary>
	void RestPose(const SkeletonAsset& _skeleton, std::vector<BoneTransform>& _out);
	void BindPose(const SkeletonAsset& _skeleton, std::vector<BoneTransform>& _out);

	/// <summary>
	/// Solves the skeleton's IK constraints in order: changes the rotations of the constrained bones in _local and refreshes _world
	/// (which must be ComputeWorld of _local with the same _root). Constraints with an IkProblem are skipped.
	/// _mix (optional, one per constraint): replaces the constraints' own mix (a character blending FK and IK at runtime).
	/// </summary>
	void ApplyIK(const SkeletonAsset& _skeleton, std::span<BoneTransform> _local, std::span<Affine2D> _world, const Affine2D& _root = {},
		std::span<const float> _mix = {});

	/// <summary>
	/// One IK solve, the same code as ApplyIK's constraints: _chain is the bones from the start (parents first) — one bone for
	/// OneBone, a bone and its direct child for TwoBone, any chain for CCD / FABRIK. Joint limits apply. Refreshes _world.
	/// </summary>
	void SolveIK(const SkeletonAsset& _skeleton, std::span<BoneTransform> _local, std::span<Affine2D> _world, const Affine2D& _root,
		IkSolver _solver, std::span<const int> _chain, FVector2 _target, float _mix, bool _bendPositive = true, int _iterations = 10);

	// ---- Meshes (SkeletonMesh.cpp)

	/// <returns>The bind world matrix of every bone (skeleton space, bind pose).</returns>
	void BindWorld(const SkeletonAsset& _skeleton, std::vector<Affine2D>& _out);

	/// <summary>
	/// A grid mesh over a region (columns x rows cells, at least 1 x 1: a rectangle), placed where the region is at the bind pose of
	/// its slot's bone: drawn at that pose it looks exactly like the region. _textureSize: needed when the region uses the whole
	/// texture. _alpha (optional): the texture's pixels; cells where every pixel of the rectangle is below _alphaThreshold are left out
	/// (a mesh that follows the picture's shape). Empty mesh when the slot / size is invalid or nothing is left.
	/// </summary>
	MeshData GridMesh(const SkeletonAsset& _skeleton, int _slot, const RegionAttachment& _region, FVector2 _textureSize, int _columns, int _rows,
		const sf::Image* _alpha = nullptr, std::uint8_t _alphaThreshold = 8);

	/// <summary>
	/// Weights from the distance of each vertex to each bone of _bones at the bind pose (a bone is the segment origin -> origin +
	/// length along X): weight ~ 1 / distance^2, the _maxInfluences biggest kept, normalized. Replaces the vertices' weights.
	/// </summary>
	void AutoWeights(const SkeletonAsset& _skeleton, MeshData& _mesh, std::span<const int> _bones, int _maxInfluences = 4);

	/// <summary>
	/// Sets a vertex's weight for one bone (clamped 0..1) and scales the others so the sum stays 1. A vertex with no weights counts as
	/// 100% _slotBone. The last bone of a vertex cannot be taken below 1 (nothing else to give the rest to). Weights under 0.001 are dropped.
	/// </summary>
	void SetVertexWeight(MeshVertex& _vertex, int _bone, float _weight, int _slotBone);

	/// <returns>The weight of _bone in a vertex (1 for the slot's bone when the vertex has no weights).</returns>
	float VertexWeight(const MeshVertex& _vertex, int _bone, int _slotBone);

	/// <returns>The world matrix of a socket from the bones' world matrices.</returns>
	Affine2D SocketWorld(const SkeletonAsset& _skeleton, int _socket, std::span<const Affine2D> _world);

}
