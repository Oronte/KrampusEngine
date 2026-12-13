#pragma once
#include "DrawnComponent.h"
#include "Skeletal/ControlRig.h"
#include "Skeletal/AnimationPlayback.h"
#include "Utilities/System/Debuggable.h"
#include "Utilities/System/Event.h"

namespace sf { class Texture; }

namespace Krampus
{

	/// <summary>
	/// A 2D skeletal character: a Skeleton asset (.kskel, shared) drawn at the actor's transform, its slots showing the region
	/// attachments of the skins it wears, in its own draw order. Each component has its own pose (SkeletonInstance): changing it
	/// never changes the asset. The asset is read again when its file is saved (the pose and slot changes are reset then).
	///
	///   C++: look bones / slots / sockets up once (FindBone...), then use the index every frame.
	///
	/// Animation (.kskanim): each Tick the pose is rebuilt from the rest pose and the animation (changes made to the pose before Tick
	/// are overwritten: change it after, or wait for the procedural layers). A crossfade blends the previous animation out over its
	/// duration; the previous animation's events stop at once (its Notify States get their End), and its slot tracks (attachments,
	/// colors, draw order) keep applying until the fade is half way.
	///
	/// Control Rig (.krig, for this skeleton): solved after the animation, before the skeleton's IK constraints. Its controls are set
	/// from code (SetControlValue, SetControlPosition...) or from event lists (SetControl "Grip=0.5").
	/// </summary>
	class SkeletalComponent : public DrawnComponent<Component>, public IDebuggable
	{
	public:
		std::string		skeleton;		// name of a .kskel of Content (without extension)
		std::string		skins;			// skins worn, combined, comma separated ("Knight, Helmet"): the last one wins, then "default"
		std::string		animation;		// .kskanim played when the game starts (playOnStart)
		std::string		controlRig;		// .krig solved after the animation (made for this skeleton)
		bool			playOnStart		= true;
		PlayMode		playMode		= PlayMode::Loop;
		float			playbackSpeed	= 1.f;		// negative plays backward

		Event<const FiredEvent&>	onAnimationEvent;		// a Notify, or the Begin / End of a Notify State, of the playing animation
		Event<>						onAnimationFinished;	// a Once animation reached its end
		Event<>						onPoseUpdated;			// after each Tick's pose and world matrices (what socket attachments follow)

		explicit SkeletalComponent(Actor* _owner);
		void Construct() override;
		void Deconstruct() override;
		void BeginPlay() override;
		void Tick(const Float& _deltaTime) override;
		void Draw(Window& _window) override;
		std::string ToString() const override;

		/// <summary>Reads skeleton and skins again (after changing them in code).</summary>
		void Apply();

		void SetSkeleton(const std::string& _name)	{ skeleton = _name; Apply(); }
		void SetSkins(const std::string& _commaSeparated)	{ skins = _commaSeparated; Apply(); }

		SkeletonInstance& GetInstance() { return instance; }
		const SkeletonAsset* GetAsset() const { return instance.GetAsset(); }

		// ---- Lookup: -1 when missing (and a warning)
		int FindBone(const std::string& _name) const;
		int FindSlot(const std::string& _name) const;
		int FindSocket(const std::string& _name) const;
		int FindIk(const std::string& _name) const;

		// ---- IK: FK/IK blend of a constraint for this character (0 = animation only, 1 = fully solved), applied at the next UpdateWorld.
		bool SetIkMix(int _ik, float _mix) { return instance.SetIkMix(_ik, _mix); }
		bool SetIkMix(const std::string& _ik, float _mix) { return SetIkMix(FindIk(_ik), _mix); }
		float GetIkMix(int _ik) const { return instance.GetIkMix(_ik); }

		// ---- Pose (local transforms, see SkeletonInstance). After changing it, UpdateWorld before reading world transforms
		// (done each Tick and Draw).
		std::vector<BoneTransform>& GetPose() { return instance.GetPose(); }
		void ResetPose() { instance.ResetPose(); }
		void UpdateWorld();

		/// <returns>World (level) matrix of a bone / socket as of the last UpdateWorld; identity for a bad index.</returns>
		Affine2D GetBoneWorldMatrix(int _bone) const;
		Affine2D GetSocketWorldMatrix(int _socket) const;
		/// <returns>The same as a Transform (position, rotation, scale; a shear, if any, is dropped: use the matrix for exactness).</returns>
		Transform GetSocketWorldTransform(int _socket) const;
		Transform GetSocketWorldTransform(const std::string& _name) const { return GetSocketWorldTransform(FindSocket(_name)); }

		// ---- Animation

		/// <summary>
		/// Plays an animation (.kskanim name), blending from the current one over _crossfade seconds (0: at once). False (and a warning)
		/// when the animation cannot be read.
		/// </summary>
		bool PlayAnimation(const std::string& _name, float _crossfade = 0.f, PlayMode _mode = PlayMode::Loop, float _startTime = 0.f);
		void StopAnimation();
		void PauseAnimation()	{ playback.paused = true; }
		void ResumeAnimation()	{ playback.paused = false; }
		/// <summary>Jumps to a time of the current animation (no event fires: see AnimationPlayback).</summary>
		void SeekAnimation(float _time);
		void SetPlaybackSpeed(float _speed) { playbackSpeed = _speed; playback.speed = _speed; }
		const AnimationPlayback& GetPlayback() const { return playback; }
		const std::string& GetCurrentAnimation() const { return currentAnimation; }

		/// <summary>Advances the animation by _deltaTime and rebuilds the pose (Tick does it; public for tools and tests).</summary>
		void UpdateAnimation(float _deltaTime);

		// ---- Control Rig: -1 / false (and a warning) for an unknown control or a value of the wrong type
		void SetControlRig(const std::string& _name)	{ controlRig = _name; Apply(); }
		ControlRigInstance& GetControlRig() { return rig; }
		bool HasControlRig() const { return rig.IsReady(); }
		int FindControl(const std::string& _name) const;
		bool SetControlValue(const std::string& _control, float _value);
		bool SetControlVector(const std::string& _control, FVector2 _value);
		bool SetControlTransform(const std::string& _control, const BoneTransform& _value);
		/// <summary>Moves a transform control to a point of the level (its rotation and scale kept), as of the last UpdateWorld.</summary>
		bool SetControlPosition(const std::string& _control, FVector2 _worldPosition);

		// ---- Slots
		bool SetAttachment(int _slot, const std::string& _attachment) { return instance.SetAttachment(_slot, _attachment); }
		bool SetAttachment(const std::string& _slot, const std::string& _attachment) { return SetAttachment(FindSlot(_slot), _attachment); }
		bool SetSlotColor(int _slot, const Color& _color);

	protected:
		void DrawDebug() override;

	private:
		SkeletonInstance							instance;
		std::string									loadedSkeleton;
		ControlRigInstance							rig;
		std::shared_ptr<const ControlRigAsset>		loadedRig;
		std::vector<sf::Vertex>						vertices;		// kept between frames: no allocation once big enough
		std::vector<SkeletonInstance::Batch>		batches;
		std::unordered_map<std::string, std::shared_ptr<sf::Texture>>	textures;
		ListenerHandle								assetChangedHandle;

		AnimationPlayback							playback, fading;
		AnimationBinding							binding, fadingBinding;
		std::string									currentAnimation, fadingAnimation;
		float										fadeTime = 0.f, fadeDuration = 0.f;
		bool										finishedSent = false;
		std::vector<BoneTransform>					fadePose;
		std::vector<FiredEvent>						fired, discarded, broadcasting;

		void Rebind();
		void BindRig();
		void Broadcast();

		Affine2D Root() const;
		const sf::Texture* TextureOf(const std::string& _name);
	};

}
