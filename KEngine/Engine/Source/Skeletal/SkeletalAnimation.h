#pragma once
#include "Skeletal/Skeleton.h"
#include "Curves/RichCurve.h"

namespace Krampus
{

	class SkeletonInstance;

	/// <summary>Which value of a bone's local pose a track drives. Saved as ints: never reorder.</summary>
	enum class BoneChannel : std::uint8_t
	{
		X, Y, Rotation, ScaleX, ScaleY, Shear
	};

	/// <summary>
	/// One value of one bone over time, an absolute local value (rotation in degrees, never wrapped: keys 0 then 720 turn twice; the
	/// editor keys rotations next to the previous key's value so the short way is the default). A bone without a track for a
	/// channel keeps its rest value.
	/// </summary>
	struct BoneTrack
	{
		std::uint32_t	bone	= 0;		// bone id
		BoneChannel		channel	= BoneChannel::X;
		RichCurve		curve;
	};

	/// <summary>The attachment a slot shows from each key on (a step: names are never blended). Empty name: nothing shown.</summary>
	struct AttachmentTrack
	{
		struct Key { float time = 0.f; std::string name; };
		std::uint32_t		slot	= 0;	// slot id
		std::vector<Key>	keys;			// sorted by time
	};

	/// <summary>Tint of a slot over time (RGBA, multiplied with the others), stepped or linear per key.</summary>
	struct ColorTrack
	{
		struct Key { float time = 0.f; std::uint32_t rgba = 0xFFFFFFFF; bool linear = true; };	// linear: blends to the next key
		std::uint32_t		slot	= 0;
		std::vector<Key>	keys;
	};

	/// <summary>The whole draw order from each key on (slot ids back to front; slots not listed follow in setup order).</summary>
	struct DrawOrderTrack
	{
		struct Key { float time = 0.f; std::vector<std::uint32_t> slots; };
		std::vector<Key>	keys;
	};

	/// <summary>
	/// A moment of the animation the game hears about. duration 0: a Notify (once). duration > 0: a Notify State, with a Begin at
	/// time and an End at time + duration (clamped to the animation's end); an interrupted state always gets its End.
	/// </summary>
	struct AnimationEvent
	{
		float		time		= 0.f;
		float		duration	= 0.f;
		std::string	name;
		std::string	payload;		// free text for the game ("Footstep_Grass", "damage=10")
	};

	/// <summary>
	/// A skeletal animation (.kskanim): tracks and events for a skeleton, by bone and slot ids (any skeleton with those ids can play
	/// it). Shared read-only by every character playing it. Text file read through TextAssets.
	///
	///   version = 1
	///   skeleton = Characters/Hero
	///   duration = 1.2
	///   fps = 30
	///   track = boneId | channel        (followed by the lines of RichCurve::Encode: pre, post, key)
	///   attachment = slotId | time | name
	///   color = slotId | time | RRGGBBAA | linear (0/1)
	///   draworder = time | slotId slotId ...
	///   event = time | duration | name | payload
	/// </summary>
	struct SkeletalAnimation
	{
		static constexpr const char* EXTENSION = ".kskanim";
		static constexpr int VERSION = 1;

		std::string						skeleton;		// the skeleton it was made for (for pickers and checks)
		float							duration	= 1.f;
		float							fps			= 30.f;		// reference frame rate of the editor (keys are in seconds)
		std::vector<BoneTrack>			boneTracks;
		std::vector<AttachmentTrack>	attachmentTracks;
		std::vector<ColorTrack>			colorTracks;
		DrawOrderTrack					drawOrder;
		std::vector<AnimationEvent>		events;			// sorted by time

		/// <summary>Sorts keys and events by time (stable). Call after editing times.</summary>
		void Sort();

		bool Validate(std::vector<std::string>* _errors = nullptr) const;
		std::string Encode() const;
		static bool Decode(const std::string& _text, SkeletalAnimation& _out, std::vector<std::string>* _errors = nullptr);
		static bool Load(const std::string& _name, SkeletalAnimation& _out);
		static bool Save(const std::string& _name, const SkeletalAnimation& _animation);
		static std::shared_ptr<const SkeletalAnimation> Shared(const std::string& _name);
	};

	/// <returns>_value moved by whole turns to be within 180 degrees of _reference (for keying rotations the short way).</returns>
	float UnwrapNear(float _value, float _reference);

	/// <summary>
	/// An animation's tracks resolved against one skeleton (ids -> indices), made once when the pair changes, so sampling does no
	/// lookup. Tracks whose bone or slot the skeleton does not have are left out (counted in missing).
	/// </summary>
	struct AnimationBinding
	{
		struct Bone			{ int bone; BoneChannel channel; const RichCurve* curve; };
		struct Attachment	{ int slot; const AttachmentTrack* track; };
		struct ColorT		{ int slot; const ColorTrack* track; };

		std::shared_ptr<const SkeletalAnimation>	animation;
		const SkeletonAsset*						skeleton	= nullptr;
		std::vector<Bone>							bones;
		std::vector<Attachment>						attachments;
		std::vector<ColorT>							colors;
		std::vector<std::vector<int>>				drawOrders;		// per draw order key: slot indices, back to front, complete
		int											missing		= 0;

		void Bind(std::shared_ptr<const SkeletalAnimation> _animation, const SkeletonAsset* _skeleton);
		bool IsBound() const { return animation && skeleton; }

		/// <summary>Writes the animated channels at _time into _pose (one entry per bone; other channels are left as they are).</summary>
		void SampleBones(float _time, std::vector<BoneTransform>& _pose) const;

		/// <summary>
		/// Applies the slot tracks at _time to the instance: attachment and color of the animated slots (before a slot's first key:
		/// its setup attachment / white), and the draw order when the animation has a draw order track. Slots without tracks keep what
		/// the game set.
		/// </summary>
		void ApplySlots(float _time, SkeletonInstance& _instance) const;
	};

}
