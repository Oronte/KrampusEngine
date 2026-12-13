#pragma once
#include "Skeletal/Skeleton.h"

namespace Krampus
{

	/// <summary>
	/// A weight per bone (0..1), to limit a blend or an additive layer to part of the skeleton (upper body attack over a walk).
	/// Empty: every bone at 1.
	/// </summary>
	struct BoneMask
	{
		std::vector<float>	weights;

		/// <summary>Every bone of the skeleton at _weight.</summary>
		static BoneMask Uniform(const SkeletonAsset& _skeleton, float _weight);
		/// <summary>Sets _bone (and its descendants when _branch) to _weight (clamped to 0..1). Later calls override earlier ones.</summary>
		void Set(const SkeletonAsset& _skeleton, int _bone, float _weight, bool _branch = true);
		float Of(int _bone) const { return weights.empty() ? 1.f : (_bone >= 0 && _bone < static_cast<int>(weights.size()) ? weights[_bone] : 0.f); }
	};

	/// <returns>The turn from _from to _to the short way, in (-180, 180].</returns>
	float ShortestAngle(float _from, float _to);

	/// <summary>One bone of BlendPose: _a blended toward _b by _weight (rotation and shear the short way).</summary>
	BoneTransform BlendTransform(const BoneTransform& _a, const BoneTransform& _b, float _weight);

	/// <summary>
	/// out = a blended toward b by _weight (0: a, 1: b), times the mask per bone. Position, scale and shear are blended linearly (a
	/// negative scale passes through 0: flips are a discrete choice, keyed in the animations); rotation goes the short way, so two
	/// animations differing by whole turns blend as if they were equal. Never blends matrices. _out may be _a or _b.
	/// </summary>
	void BlendPose(const std::vector<BoneTransform>& _a, const std::vector<BoneTransform>& _b, float _weight, std::vector<BoneTransform>& _out, const BoneMask* _mask = nullptr);

	/// <summary>
	/// Weighted mean of several poses (weights >= 0, normalized; all 0: the first pose). Rotations are averaged as short turns from the
	/// first pose's. Every pose has one entry per bone.
	/// </summary>
	void BlendPoses(const std::vector<const std::vector<BoneTransform>*>& _poses, const std::vector<float>& _weights, std::vector<BoneTransform>& _out);

	/// <summary>
	/// Adds the difference between _additive and _reference to _base, times _weight and the mask:
	///   position += w * (additive - reference)       rotation += w * ShortestAngle(reference, additive)       shear likewise
	///   scale    *= 1 + w * (additive / reference - 1)   (a reference scale ~0 adds nothing on that axis)
	/// The reference is what the additive animation is "relative to": the rest pose, a reference pose or a frame of an animation.
	/// </summary>
	void AddPose(std::vector<BoneTransform>& _base, const std::vector<BoneTransform>& _additive, const std::vector<BoneTransform>& _reference, float _weight, const BoneMask* _mask = nullptr);

}
