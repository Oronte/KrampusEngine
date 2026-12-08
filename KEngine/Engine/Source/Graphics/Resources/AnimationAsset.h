#pragma once
#include "Graphics/Resources/Animation.h"
#include "Components/AnimationComponentSM.h"

namespace Krampus
{

	/// <summary>
	/// An animation file (.kanim, like a Paper2D flipbook set in Unreal): a sprite sheet and its clips, made in the Animation Editor.
	/// An animation component that names one (property "animation") plays its clips and shows its picture instead of its own.
	///
	///   texture = Characters/Hero.png
	///   start = Idle
	///   clips = Idle|4|0.5|0|0|64|64|0|1|0;Run|...      (AnimationClips::Encode)
	/// </summary>
	struct AnimationAsset
	{
		static constexpr const char* EXTENSION = ".kanim";

		std::string					texture;		// name of the picture (ContentPath), empty: the sprite keeps its own
		std::string					startAnimation;
		std::vector<AnimationClip>	clips;

		std::string Encode() const;
		static bool Decode(const std::string& _text, AnimationAsset& _out);

		/// <returns>The animation of that name (cached by TextAssets), or false when the file is missing or broken.</returns>
		static bool Load(const std::string& _name, AnimationAsset& _out);
		static bool Save(const std::string& _name, const AnimationAsset& _asset);

		/// <summary>Shows the picture of the file on _shape (the sprite of the component), if the file has one and it is not shown yet.</summary>
		void ApplyTexture(ShapeObject& _shape) const;
	};

	/// <summary>
	/// A state machine file (.kanimgraph, like an Animation Blueprint): its parameters and transitions, between the clips of an
	/// animation file. An AnimationComponentSM that names one (property "animationGraph") uses it instead of its own graph.
	///
	///   animation = Characters/Hero
	///   graph =
	///   P|Speed|2|0          (AnimationGraph::Encode, every line after "graph =")
	/// </summary>
	struct AnimationGraphAsset
	{
		static constexpr const char* EXTENSION = ".kanimgraph";

		std::string		animation;		// name of the .kanim whose clips are the states
		AnimationGraph	graph;

		std::string Encode() const;
		static bool Decode(const std::string& _text, AnimationGraphAsset& _out);

		static bool Load(const std::string& _name, AnimationGraphAsset& _out);
		static bool Save(const std::string& _name, const AnimationGraphAsset& _asset);
	};

}
