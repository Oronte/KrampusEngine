#pragma once
#include "Skeletal/SkeletalAnimation.h"
#include <compare>

// What the Skeletal Editor does to an animation's keys, apart from its windows (no ImGui: tested in EngineTests).
// Times are in seconds. A key moved, scaled, pasted or set onto the time of another key of the same track replaces it.
namespace Krampus::SkeletalEditing
{
	constexpr float TIME_EPS = 1e-4f;

	float ChannelValue(const BoneTransform& _pose, BoneChannel _channel);
	void SetChannelValue(BoneTransform& _pose, BoneChannel _channel, float _value);
	const char* ChannelName(BoneChannel _channel);

	/// <returns>Index of the bone track, -1 when the animation has none.</returns>
	int FindTrack(const SkeletalAnimation& _animation, std::uint32_t _bone, BoneChannel _channel);

	/// <summary>
	/// Keys one channel of a bone at _time (replacing a key there). A new key continues the interpolation of the key before it
	/// (Cubic Auto when none); a key already there keeps its interpolation and tangents. With _unwrap, a rotation is moved by whole
	/// turns next to what the curve gives there, so it turns the short way (a value typed by hand is kept as it is).
	/// </summary>
	void SetKey(SkeletalAnimation& _animation, std::uint32_t _bone, BoneChannel _channel, float _time, float _value, bool _unwrap = true);

	/// <summary>Keys the channels of _mask (bit 1 << channel) of a bone at _time from its pose. Returns how many keys were set.</summary>
	int KeyBone(SkeletalAnimation& _animation, std::uint32_t _bone, float _time, const BoneTransform& _pose, unsigned _mask);
	constexpr unsigned ALL_CHANNELS = 0x3F;
	constexpr unsigned Bit(BoneChannel _channel) { return 1u << static_cast<unsigned>(_channel); }

	/// <summary>Removes the keys of a bone at _time (all channels), and the tracks left without key. Returns how many were removed.</summary>
	int RemoveBoneKeys(SkeletalAnimation& _animation, std::uint32_t _bone, float _time);

	void SetAttachmentKey(SkeletalAnimation& _animation, std::uint32_t _slot, float _time, const std::string& _attachment);
	void SetColorKey(SkeletalAnimation& _animation, std::uint32_t _slot, float _time, std::uint32_t _rgba, bool _linear);
	void SetDrawOrderKey(SkeletalAnimation& _animation, float _time, std::vector<std::uint32_t> _slots);

	// ---- Dope sheet: the keys of every row, by reference.

	enum class Row : std::uint8_t { Bone, Attachment, Color, DrawOrder, Event };

	/// <summary>A key: track = index in the animation's vector of that row (DrawOrder and Event: 0); key = index in its keys.</summary>
	struct KeyRef
	{
		Row		row		= Row::Bone;
		int		track	= 0;
		int		key		= 0;
		auto operator<=>(const KeyRef&) const = default;
	};

	/// <returns>The time of a key (0 for a bad reference).</returns>
	float TimeOf(const SkeletalAnimation& _animation, const KeyRef& _key);

	/// <returns>Every key of the animation (for Select All).</returns>
	std::vector<KeyRef> AllKeys(const SkeletalAnimation& _animation);

	/// <summary>Moves the keys by _delta seconds (never before 0; events stay inside the animation). Returns them at their new places.</summary>
	std::vector<KeyRef> MoveKeys(SkeletalAnimation& _animation, const std::vector<KeyRef>& _keys, float _delta);

	/// <summary>Scales the times of the keys around _pivot (factor > 0). Returns them at their new places.</summary>
	std::vector<KeyRef> ScaleKeys(SkeletalAnimation& _animation, const std::vector<KeyRef>& _keys, float _pivot, float _factor);

	/// <summary>
	/// Plays the keys backward: mirrored inside their time range; a curve key takes the interpolation of the selected key that was on
	/// its left in the same track, and its tangents swap sides with their sign changed (the curve between them is mirrored).
	/// </summary>
	std::vector<KeyRef> ReverseKeys(SkeletalAnimation& _animation, const std::vector<KeyRef>& _keys);

	/// <summary>Removes the keys, and the bone, attachment and color tracks left without key.</summary>
	void DeleteKeys(SkeletalAnimation& _animation, const std::vector<KeyRef>& _keys);

	/// <summary>Copied keys: an animation holding only them (same bone / slot ids), times from 0 (the first copied key).</summary>
	struct Clipboard
	{
		SkeletalAnimation	keys;
		float				length	= 0.f;		// time of the last copied key
		bool				empty	= true;
	};
	Clipboard Copy(const SkeletalAnimation& _animation, const std::vector<KeyRef>& _keys);

	/// <summary>Pastes the copied keys from _time on. Returns the pasted keys.</summary>
	std::vector<KeyRef> Paste(SkeletalAnimation& _animation, const Clipboard& _clipboard, float _time);

	/// <summary>Copies the keys and pastes them one frame (1 / fps) after the last of them. Returns the new keys.</summary>
	std::vector<KeyRef> Duplicate(SkeletalAnimation& _animation, const std::vector<KeyRef>& _keys);
}
