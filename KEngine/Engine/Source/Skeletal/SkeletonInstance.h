#pragma once
#include "Skeletal/Skeleton.h"
#include <SFML/Graphics/Vertex.hpp>
#include <SFML/Graphics/RenderStates.hpp>
#include <functional>

namespace Krampus
{

	/// <summary>Changes a pose between the animation and the skeleton's IK constraints (a Control Rig).</summary>
	class PoseModifier
	{
	public:
		virtual ~PoseModifier() = default;
		/// <summary>_world is ComputeWorld of _local with _root, and must still be when it returns.</summary>
		virtual void ModifyPose(const SkeletonAsset& _skeleton, std::span<BoneTransform> _local, std::span<Affine2D> _world, const Affine2D& _root) = 0;
	};

	/// <summary>
	/// What one character has of its own on a shared SkeletonAsset: its pose, its world matrices, the skins it wears, what each
	/// slot shows and its draw order. Changing it never touches the asset. No engine object needed (tests use it directly);
	/// SkeletalComponent owns one.
	/// </summary>
	class SkeletonInstance
	{
	public:
		/// <summary>A run of triangles drawn with one texture and blend (consecutive slots that share them are merged).</summary>
		struct Batch
		{
			std::string		texture;
			SlotBlend		blend	= SlotBlend::Normal;
			size_t			first	= 0;		// first vertex
			size_t			count	= 0;		// vertices (multiple of 3)
		};

		/// <returns>The size in pixels of a texture of Content/Textures (zero when unknown): for regions that use the whole texture.</returns>
		using TextureSize = std::function<FVector2(const std::string& _texture)>;

		/// <summary>Uses another asset (or none): pose, slots and draw order go back to its setup; the skins keep their names.</summary>
		void SetAsset(std::shared_ptr<const SkeletonAsset> _asset);
		const SkeletonAsset* GetAsset() const { return asset.get(); }
		const std::shared_ptr<const SkeletonAsset>& GetSharedAsset() const { return asset; }

		// ---- Pose (local transforms, one per bone, in the asset's bone order)
		std::vector<BoneTransform>& GetPose() { return pose; }
		const std::vector<BoneTransform>& GetPose() const { return pose; }
		void ResetPose();

		/// <summary>
		/// World matrices of the bones from the pose, then _modifier (a Control Rig), then the asset's IK constraints; _root places the
		/// skeleton (the actor's transform). The pose itself is not changed: GetSolvedPose has the local transforms after them.
		/// </summary>
		void UpdateWorld(const Affine2D& _root, PoseModifier* _modifier = nullptr);
		const std::vector<Affine2D>& GetWorld() const { return world; }
		const std::vector<BoneTransform>& GetSolvedPose() const { return solved; }

		/// <summary>
		/// FK/IK blend of one IK constraint for this character (0 = FK pose, 1 = solved), clamped 0..1; starts as the asset's mix.
		/// False for an unknown constraint.
		/// </summary>
		bool SetIkMix(int _ik, float _mix);
		float GetIkMix(int _ik) const { return _ik >= 0 && _ik < static_cast<int>(ikMix.size()) ? ikMix[_ik] : 0.f; }

		// ---- Skins and slots

		/// <summary>
		/// The skins worn, combined: an attachment is looked up in the last one first, then the others, then "default".
		/// Unknown names are kept (they may come with a reload) and reported in _unknown.
		/// </summary>
		void SetSkins(std::vector<std::string> _skins, std::vector<std::string>* _unknown = nullptr);
		const std::vector<std::string>& GetSkins() const { return skins; }

		/// <summary>What a slot shows (an attachment name of the skins, empty: nothing). False for an unknown slot.</summary>
		bool SetAttachment(int _slot, const std::string& _attachment);
		const std::string& GetAttachment(int _slot) const;
		/// <returns>The region the slot shows with the current skins, or null (none, or the name is in no skin).</returns>
		const RegionAttachment* GetRegion(int _slot) const;

		/// <summary>Tint of a slot (RGBA), multiplied with the asset's slot and attachment colors.</summary>
		bool SetSlotColor(int _slot, std::uint32_t _rgba);

		/// <summary>Tint set by the animation's color tracks (RGBA), multiplied with the game's tint above.</summary>
		bool SetAnimationColor(int _slot, std::uint32_t _rgba);

		/// <summary>Every slot back to its setup attachment and colors.</summary>
		void ResetSlots();

		/// <summary>Slot indices from back to front. Starts as the asset's slot order; can be changed freely (a permutation).</summary>
		std::vector<int>& GetDrawOrder() { return drawOrder; }
		/// <summary>Draw order back to the asset's slot order.</summary>
		void ResetDrawOrder();

		// ---- Rendering

		/// <summary>
		/// The triangles of every visible region, in draw order, from the current world matrices (call UpdateWorld first).
		/// _vertices and _batches are cleared and refilled: keep them between frames so nothing is allocated once they are big enough.
		/// </summary>
		void BuildVertices(std::vector<sf::Vertex>& _vertices, std::vector<Batch>& _batches, const TextureSize& _textureSize) const;

		/// <summary>
		/// Where a slot's region is drawn (from the current world matrices): its corners (top left, top right, bottom right, bottom left
		/// of the picture) and its rectangle of the texture (x y w h). False when the slot shows nothing that can be drawn.
		/// </summary>
		bool RegionQuad(int _slot, const TextureSize& _textureSize, FVector2 _corners[4], float _rect[4] = nullptr) const;

		/// <summary>
		/// Where the vertices of a slot's mesh are drawn (skinned from the current world matrices), in the mesh's vertex order. False
		/// (and _out empty) when the slot shows no mesh.
		/// </summary>
		bool MeshPositions(int _slot, std::vector<FVector2>& _out) const;

	private:
		struct SlotState
		{
			std::string		attachment;
			std::uint32_t	color			= 0xFFFFFFFF;
			std::uint32_t	animationColor	= 0xFFFFFFFF;
		};

		std::shared_ptr<const SkeletonAsset>	asset;
		std::vector<BoneTransform>				pose;
		std::vector<Affine2D>					world;
		std::vector<BoneTransform>				solved;		// pose after IK (kept between frames: no allocation)
		std::vector<float>						ikMix;		// per IK constraint
		std::vector<Affine2D>					inverseBind;	// per bone, from the asset's bind pose (meshes)
		mutable std::vector<Affine2D>			skinning;		// per bone: world * inverseBind, while building vertices
		std::vector<std::string>				skins;
		std::vector<int>						skinIndices;	// resolved skins, lookup order (last worn first, then default)
		std::vector<SlotState>					slotStates;
		std::vector<int>						drawOrder;
		mutable std::vector<const RegionAttachment*>	resolved;	// per slot, from the names; rebuilt when dirty
		mutable bool							resolvedDirty	= true;

		void ResolveSkins();
		void Resolve() const;
		void UpdateSkinning() const;
		FVector2 SkinnedPosition(const MeshVertex& _vertex, int _slotBone) const;
	};

	/// <returns>The product of two RGBA colors, channel by channel.</returns>
	std::uint32_t MultiplyColor(std::uint32_t _a, std::uint32_t _b);

	/// <summary>
	/// Draws what BuildVertices made: one draw per batch, with its texture (_texture gives it by name; null: drawn untextured, as before) and the slot's
	/// blend mode. _states carries the transform (the game draws at identity, the editor through its view).
	/// </summary>
	void DrawSkeletonBatches(sf::RenderTarget& _target, const std::vector<sf::Vertex>& _vertices, const std::vector<SkeletonInstance::Batch>& _batches,
		const std::function<const sf::Texture*(const std::string&)>& _texture, sf::RenderStates _states = sf::RenderStates::Default);

}
