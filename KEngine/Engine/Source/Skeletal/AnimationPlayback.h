#pragma once
#include "Skeletal/SkeletalAnimation.h"

namespace Krampus
{

	/// <summary>What happens at the end of the animation. Saved as ints: never reorder.</summary>
	enum class PlayMode : std::uint8_t
	{
		Once,		// stops on the last frame (the first one when playing backward): IsFinished
		Loop,		// starts again from the other end
		PingPong	// turns back at each end
	};

	/// <summary>An event reached by the playback, in the order it was reached.</summary>
	struct FiredEvent
	{
		enum class Kind : std::uint8_t { Notify, Begin, End };
		std::shared_ptr<const SkeletalAnimation>	animation;	// keeps event valid, even after the playback moved to another animation
		const AnimationEvent*	event	= nullptr;
		Kind					kind	= Kind::Notify;
		float					time	= 0.f;		// animation time of the moment reached
	};

	/// <summary>
	/// The time of one animation being played, and the events it passes. Pure: no pose, no engine object.
	///
	/// Event rules (all tested in AnimationPlaybackTests):
	///   * Advance fires every event whose time it passes, in the order passed. Forward the range is (from, to]; backward [to, from).
	///     After Start or Seek the first Advance includes its starting time ([from, to]), so an event exactly there fires once.
	///   * Loop: passing the end fires the events up to it, then those from the start ([0, ...]). PingPong: the event at the turning
	///     end fires once. Once: stops at the end, IsFinished.
	///   * One Advance covering many cycles fires the events of at most 64 segments (about 32 cycles); the rest are skipped (bounded
	///     cost after a long freeze).
	///   * A Notify State begins when the playback crosses its start (its end when playing backward) and ends when it crosses the
	///     other edge. Starting inside a state does not begin it.
	///   * Seek fires nothing, except the End of the active states the new time is outside of. Start (another animation) and Stop
	///     end every active state: a state that began always gets its End.
	///   * Scrubbing in an editor should use Seek: no gameplay event fires.
	/// </summary>
	class AnimationPlayback
	{
	public:
		static constexpr int MAX_SEGMENTS = 64;

		float		speed	= 1.f;		// time scale; negative plays backward
		PlayMode	mode	= PlayMode::Loop;
		bool		paused	= false;

		/// <summary>Plays _animation from _startTime (clamped). Ends the active states of the previous animation (into _out).</summary>
		void Start(std::shared_ptr<const SkeletalAnimation> _animation, PlayMode _mode, float _startTime, std::vector<FiredEvent>& _out);
		/// <summary>Ends the active states (into _out) and keeps playing: an animation fading out, whose events are not heard any more.</summary>
		void EndStates(std::vector<FiredEvent>& _out) { EndActive(_out); }
		/// <summary>Ends the active states; nothing plays until Start.</summary>
		void Stop(std::vector<FiredEvent>& _out);
		/// <summary>Jumps to _time (clamped to the animation): see the event rules.</summary>
		void Seek(float _time, std::vector<FiredEvent>& _out);
		/// <summary>Moves the time by _deltaTime seconds (times speed) and appends the events passed to _out.</summary>
		void Advance(float _deltaTime, std::vector<FiredEvent>& _out);

		const std::shared_ptr<const SkeletalAnimation>& GetAnimation() const { return animation; }
		float GetTime() const { return time; }
		/// <returns>Time / duration, 0..1.</returns>
		float GetNormalizedTime() const;
		bool IsPlaying() const { return animation && !stopped && !finished && !paused; }
		bool IsFinished() const { return finished; }
		/// <returns>+1 or -1: the way the time goes (PingPong turns it).</returns>
		int GetDirection() const { return direction; }

	private:
		std::shared_ptr<const SkeletalAnimation>	animation;
		float			time		= 0.f;
		int				direction	= 1;
		bool			inclusive	= true;		// the next segment includes its start (after Start / Seek / a Loop wrap)
		bool			finished	= false;
		bool			stopped		= true;
		std::vector<char>	active;				// per event: a state that began and has not ended

		void Cross(float _from, float _to, bool _includeFrom, std::vector<FiredEvent>& _out);
		void EndActive(std::vector<FiredEvent>& _out, float _keepAt = -1.f);	// _keepAt >= 0: keeps the states that contain it
		float StateEnd(const AnimationEvent& _event) const;
	};

}
