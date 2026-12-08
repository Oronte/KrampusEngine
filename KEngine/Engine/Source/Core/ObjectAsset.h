#pragma once
#include <string>
#include <vector>

namespace Krampus
{
	class IGameObject;

	/// <summary>
	/// The values of a reflected object (a component) in a text file: "class = ParticleComponent", then one "name = value" a line.
	/// Used by the particle presets (.kparticles), the materials (.kmaterial, shader + shaderParams only) and the data assets (.kdata).
	/// References to actors are not kept: a file is not in a scene.
	/// </summary>
	namespace ObjectAsset
	{
		constexpr const char* PARTICLES	= ".kparticles";
		constexpr const char* MATERIAL	= ".kmaterial";
		constexpr const char* DATA		= ".kdata";

		/// <param name="_only">The names of the properties written; empty: all of them.</param>
		std::string Encode(IGameObject& _object, const std::vector<std::string>& _only = { });

		/// <returns>The class written in the text ("" when there is none).</returns>
		std::string ClassOf(const std::string& _text);

		/// <returns>The value of one line of the text, as written by Encode for a string ("" when it is not there).</returns>
		std::string ValueOf(const std::string& _text, const std::string& _name);

		/// <summary>Sets the properties of the object found in the text (the others keep their value).</summary>
		/// <param name="_skip">Names never set (e.g. the property that points to the file itself).</param>
		void Decode(const std::string& _text, IGameObject& _object, const std::vector<std::string>& _skip = { });

		/// <summary>Reads the file Content/<name><extension> (TextAssets) into the object.</summary>
		/// <returns>false when the file is missing.</returns>
		bool Apply(const std::string& _name, const char* _extension, IGameObject& _object, const std::vector<std::string>& _skip = { });
	}

}
