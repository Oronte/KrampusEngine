#pragma once
#include "Component.h"
#include "Managers/AudioManager.h"
#include "Curves/CurveAssets.h"

namespace Krampus
{

	/// <summary>
	/// Sound emitted from the owner's position: follows its moves and rotation, and its speed for the Doppler effect.
	/// Volume, pitch, loop and 3D settings are set on GetSound().
	/// </summary>
	class SpatialSoundComponent : public Component
	{
		Sound sound;

		FVector2 previousPosition;
		bool curveAttenuating = false;				// attenuationCurve is driving the volume: SFML's attenuation is off
		float baseVolume = 100.f, baseAttenuation = 0.f;	// what volume and attenuation are while it does
		Event<FVector2>::ListenerHandle onOwnerMoveHandle;
		Event<Angle>::ListenerHandle onOwnerRotateHandle;

	public:
		/// <summary>Whether spatialization uses a top-down view (forward = up vector) or a side view (forward = right vector).</summary>
		Bool isTopDown			= false;

		/// <summary>Whether the sound starts playing on BeginPlay.</summary>
		Bool playOnBeginPlay	= false;

		/// <summary>Sound file shown in the Inspector (name without extension, empty = silent) and its format.</summary>
		String soundFile;
		AudioExtensionType soundType = AudioExtensionType::MP3;

		/// <summary>
		/// Optional Float curve that replaces 'attenuation' while playing: time = distance to the listener in pixels,
		/// value = part of the volume heard (1 = all, 0 = silent).
		/// </summary>
		CurveFloat attenuationCurve;

		explicit SpatialSoundComponent(Actor* _owner);
		SpatialSoundComponent(Actor* _owner, const String& _fileName, const AudioExtensionType& _type);

		/// <summary>
		/// Replaces the sound by a file of Content/Audio, keeping volume, loop, pitch and attenuation. An empty name or a missing file makes it silent.
		/// </summary>
		void SetSoundFile(const String& _fileName, const AudioExtensionType& _type);

		/// <summary>The volume (0 to 100) and attenuation set by the user: with an attenuationCurve, the sound's own ones are driven by the distance.</summary>
		[[nodiscard]] float GetVolume() const { return curveAttenuating ? baseVolume : sound.GetVolume(); }
		void SetVolume(const float _volume);
		[[nodiscard]] float GetAttenuation() const { return curveAttenuating ? baseAttenuation : sound.GetAttenuation(); }
		void SetAttenuation(const float _attenuation);

		[[nodiscard]] Sound& GetSound() { return sound; }
		[[nodiscard]] const Sound& GetSound() const { return sound; }

		void Play();
		void Pause() { sound.Pause(); }
		void Stop();

		void Construct() override;
		void BeginPlay() override;
		void Tick(const Float& _deltaTime) override;

	private:
		void ApplySpatialSettings();
		void FollowOwner();
		void UpdateDirection();
	};

}
