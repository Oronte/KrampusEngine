#include "EditorContext.h"
#include "EditorTools.h"
#include "EditorWidgets.h"
#include "EditorAssets.h"
#include "Core/ContentPath.h"
#include "Core/TextAssets.h"
#include "Core/ObjectAsset.h"
#include "Scene/Scene.h"
#include "Graphics/Shapes/ShapeAssets.h"
#include "Graphics/Shaders/ShaderLibrary.h"
#include "Graphics/Resources/AnimationAsset.h"
#include "Curves/CurveAssets.h"
#include "Input/InputAssets.h"
#include <fstream>
#include <imgui.h>
#include "ContentInternal.h"

using namespace Krampus;
using namespace Krampus::ContentInternal;

// Content browser > right click > Create: a new file of any kind, in the folder shown (or the folder clicked), opened in its editor.

namespace
{
	// Each kind writes its default content through its own registry, by the name the file gets where it is created.
	const std::vector<NewAsset>& Kinds()
	{
		static const std::vector<NewAsset> _kinds =
		{
			{ "Scene", Scene::EXTENSION, "NewScene", "A level: actors and HUD widgets, opened in the Viewport.",
				[](const std::filesystem::path& _file, const std::string&) { return Scene::CreateEmpty(_file); } },
			{ "Animation", AnimationAsset::EXTENSION, "NewAnimation", "A sprite sheet and its clips (like a flipbook), edited in the Animation Editor. An animation component plays it.",
				[](const std::filesystem::path&, const std::string& _name) { return AnimationAsset::Save(_name, AnimationAsset()); } },
			{ "Animation Graph", AnimationGraphAsset::EXTENSION, "NewAnimationGraph", "A state machine between the clips of an animation (parameters and transitions), edited in the Animation Graph. An AnimationComponentSM uses it.",
				[](const std::filesystem::path&, const std::string& _name) { return AnimationGraphAsset::Save(_name, AnimationGraphAsset()); } },
			{ "Shape", ShapeAssets::EXTENSION, "NewShape", "A polygon (sprites, images, colliders), edited in the Shape Editor.",
				[](const std::filesystem::path&, const std::string& _name) { return ShapeAssets::Save(_name, Polygon2D::Regular(6, 50.f)); } },
			{ "Float Curve", CurveAssets::EXTENSION, "NewCurve", "A value over time (CurveFloat), edited in the Curve Editor.",
				[](const std::filesystem::path&, const std::string& _name) { return CurveAssets::Save(_name, DefaultCurve(CurveType::Float)); } },
			{ "Vector Curve", CurveAssets::EXTENSION, "NewVectorCurve", "An X and a Y over time (CurveVector), edited in the Curve Editor.",
				[](const std::filesystem::path&, const std::string& _name) { return CurveAssets::Save(_name, DefaultCurve(CurveType::Vector)); } },
			{ "Color Curve", CurveAssets::EXTENSION, "NewColorCurve", "A color gradient over time (CurveLinearColor), edited in the Curve Editor.",
				[](const std::filesystem::path&, const std::string& _name) { return CurveAssets::Save(_name, DefaultCurve(CurveType::LinearColor)); } },
			{ "Input Action", InputAssets::ACTION_EXTENSION, "NewAction", "Something the player does (Jump, Move), edited in the Input Mapping Editor.",
				[](const std::filesystem::path&, const std::string& _name) { InputAction _action; _action.name = _name; return InputAssets::SaveAction(_action); } },
			{ "Input Context", InputAssets::CONTEXT_EXTENSION, "NewContext", "The keys and buttons of a set of actions, edited in the Input Mapping Editor.",
				[](const std::filesystem::path&, const std::string& _name) { InputContext _context; _context.name = _name; return InputAssets::SaveContext(_context); } },
			{ "Shader", ShaderLibrary::FRAGMENT, "NewShader", "A sprite shader (GLSL), edited in the Shader Editor.",
				[](const std::filesystem::path&, const std::string& _name) { return ShaderLibrary::Save(_name, DefaultShaderSource(), ""); } },
			// Only the class at first: the window writes every value when it opens.
			{ "Particle Preset", ObjectAsset::PARTICLES, "NewParticles", "The values of a particle effect, shared by every ParticleComponent that uses it (presetFile).",
				[](const std::filesystem::path&, const std::string& _name) { return TextAssets::Save(_name, ObjectAsset::PARTICLES, "class = ParticleComponent\n"); } },
			{ "Material", ObjectAsset::MATERIAL, "NewMaterial", "A shader and the values of its parameters, shared by the sprites, particles and images that use it (materialFile).",
				[](const std::filesystem::path&, const std::string& _name) { return TextAssets::Save(_name, ObjectAsset::MATERIAL, "class = SpriteComponent\n"); } },
			{ "Data Asset", ObjectAsset::DATA, "NewData", "The values of a component class (engine or script), read by code with ObjectAsset::Apply.",
				[](const std::filesystem::path&, const std::string& _name) { return TextAssets::Save(_name, ObjectAsset::DATA, "class = \n"); } },
		};
		return _kinds;
	}
}

namespace Krampus::ContentInternal
{
	const std::vector<NewAsset>& NewAssetKinds()
	{
		return Kinds();
	}

	std::string FreeName(const std::filesystem::path& _folder, const NewAsset& _kind)
	{
		for (int _n = 1; ; ++_n)
		{
			const std::string _name = _n == 1 ? std::string(_kind.defaultName) : _kind.defaultName + std::to_string(_n);
			if (!std::filesystem::exists(_folder / (_name + _kind.extension))) return _name;
		}
	}

	std::string CreateAsset(const NewAsset& _kind, const std::filesystem::path& _folder, const std::string& _fileName, std::filesystem::path& _result)
	{
		if (!ValidFileName(_fileName)) return "This name cannot be used";
		_result = _folder / (_fileName + _kind.extension);
		if (std::filesystem::exists(_result)) return "\"" + _result.filename().string() + "\" already exists here";

		// An empty file first: the registries find a file where it is (ContentPath), so the content goes exactly here.
		std::error_code _error;
		std::filesystem::create_directories(_folder, _error);
		std::ofstream(_result, std::ios::binary).close();
		const std::string _name = ContentPath::AssetNameOf(_result);
		if (!_kind.create(_result, _name))
		{
			std::filesystem::remove(_result, _error);
			return "Cannot write " + _result.generic_string();
		}
		LOG_MSG("Content: created " + _result.generic_string());
		return "";
	}
}
