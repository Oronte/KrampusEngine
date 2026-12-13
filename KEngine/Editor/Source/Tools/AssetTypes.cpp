#include "AssetTypes.h"
#include "EditorContext.h"
#include "EditorTools.h"
#include "EditorScene.h"
#include "EditorBuild.h"
#include "Core/ContentPath.h"
#include "Core/TextAssets.h"
#include "Core/ObjectAsset.h"
#include "Scene/Scene.h"
#include "Graphics/Shapes/ShapeAssets.h"
#include "Graphics/Shaders/ShaderLibrary.h"
#include "Graphics/Resources/AnimationAsset.h"
#include "Skeletal/Skeleton.h"
#include "Skeletal/SkeletalAnimation.h"
#include "Skeletal/ControlRig.h"
#include "Curves/CurveAssets.h"
#include "Input/InputAssets.h"
#include "ContentInternal.h"
#include <algorithm>

using namespace Krampus;
using Custom = EditorTheme::Custom;
using Path = std::filesystem::path;

namespace
{
	// The asset name of a file (its path from Content without extension): what the editors and registries are opened with.
	std::string NameOf(const Path& _file) { return ContentPath::AssetNameOf(_file); }

	std::vector<AssetType> EngineTypes()
	{
		std::vector<AssetType> _types;
		auto _add = [&_types](AssetType _type) -> AssetType& { return _types.emplace_back(std::move(_type)); };

		_add({ "Folder", "Folder", "Common", { }, Custom::ContentFolder, "", { }, { } });

		_add({ "Scene", "Scene", "Common", { Scene::EXTENSION }, Custom::ContentScene, "KA7",
			[](EditorContext& _context, const Path& _file) { RequestOpenScene(_context, _file); },
			{ { "Scene", "NewScene", "A level: actors and HUD widgets, opened in the Viewport.",
				[](const Path& _file, const std::string&) { return Scene::CreateEmpty(_file); } } } });

		_add({ "Script", "C++ Script", "Gameplay", { ".h", ".cpp", ".hpp" }, Custom::ContentScript, "C++",
			[](EditorContext&, const Path& _file) { OpenSolution(_file); }, { } });	// created by the New Script window (class, parent)

		_add({ "Texture", "Texture", "Rendering", ContentPath::ExtensionsOf("Textures"), Custom::ContentTexture, "IMG", { }, { } });

		_add({ "Audio", "Audio", "Audio", ContentPath::ExtensionsOf("Audio"), Custom::ContentAudio, "SND", { }, { } });

		_add({ "Font", "Font", "Rendering", ContentPath::ExtensionsOf("Fonts"), Custom::ContentFont, "Aa", { }, { } });

		_add({ "Animation", "Animation", "Animation", { AnimationAsset::EXTENSION }, Custom::ContentAnimation, "ANIM",
			[](EditorContext&, const Path& _file) { OpenAnimationFile(NameOf(_file)); },
			{ { "Animation", "NewAnimation", "A sprite sheet and its clips (like a flipbook), edited in the Animation Editor. An animation component plays it.",
				[](const Path&, const std::string& _name) { return AnimationAsset::Save(_name, AnimationAsset()); } } } });

		_add({ "AnimationGraph", "Animation Graph", "Animation", { AnimationGraphAsset::EXTENSION }, Custom::ContentAnimation, "GRAPH",
			[](EditorContext&, const Path& _file) { OpenAnimationGraphFile(NameOf(_file)); },
			{ { "Animation Graph", "NewAnimationGraph", "A state machine between the clips of an animation (parameters and transitions), edited in the Animation Graph. An AnimationComponentSM uses it.",
				[](const Path&, const std::string& _name) { return AnimationGraphAsset::Save(_name, AnimationGraphAsset()); } } } });

		_add({ "Skeleton", "Skeleton", "Animation", { SkeletonAsset::EXTENSION }, Custom::ContentAnimation, "SKEL",
			[](EditorContext&, const Path& _file) { OpenSkeletalEditor(NameOf(_file)); },
			{ { "Skeleton", "NewSkeleton", "A 2D skeleton: bones, slots, skins and sockets. A SkeletalComponent draws it.",
				[](const Path&, const std::string& _name)
				{
					SkeletonAsset _skeleton;
					_skeleton.AddBone("Root", -1, {});
					_skeleton.AddSkin(SkeletonAsset::DEFAULT_SKIN);
					return SkeletonAsset::Save(_name, _skeleton);
				} } } });

		_add({ "SkeletalAnimation", "Skeletal Animation", "Animation", { SkeletalAnimation::EXTENSION }, Custom::ContentAnimation, "SKAN",
			[](EditorContext&, const Path& _file) { OpenSkeletalAnimation(NameOf(_file)); },
			{ { "Skeletal Animation", "NewSkeletalAnimation", "Keyframes of bones and slots, and events, for a skeleton. A SkeletalComponent plays it.",
				[](const Path&, const std::string& _name) { return SkeletalAnimation::Save(_name, SkeletalAnimation()); } } } });

		_add({ "ControlRig", "Control Rig", "Animation", { ControlRigAsset::EXTENSION }, Custom::ContentAnimation, "RIG",
			[](EditorContext&, const Path& _file) { OpenControlRigEditor(NameOf(_file)); },
			{ { "Control Rig", "NewControlRig", "Controls, nulls, variables and a graph that pose a skeleton after its animation. A SkeletalComponent runs it.",
				[](const Path&, const std::string& _name)
				{
					ControlRigAsset _rig;
					_rig.graph.AddNode("Forward Solve", FVector2(0.f, 0.f));		// the event every rig runs each frame
					return ControlRigAsset::Save(_name, _rig);
				} } } });

		_add({ "Curve", "Curve", "Animation", { CurveAssets::EXTENSION }, Custom::Curve, "CRV",
			[](EditorContext&, const Path& _file) { OpenCurveEditor(NameOf(_file)); },
			{ { "Float Curve", "NewCurve", "A value over time (CurveFloat), edited in the Curve Editor.",
				[](const Path&, const std::string& _name) { return CurveAssets::Save(_name, DefaultCurve(CurveType::Float)); } },
			  { "Vector Curve", "NewVectorCurve", "An X and a Y over time (CurveVector), edited in the Curve Editor.",
				[](const Path&, const std::string& _name) { return CurveAssets::Save(_name, DefaultCurve(CurveType::Vector)); } },
			  { "Color Curve", "NewColorCurve", "A color gradient over time (CurveLinearColor), edited in the Curve Editor.",
				[](const Path&, const std::string& _name) { return CurveAssets::Save(_name, DefaultCurve(CurveType::LinearColor)); } } } });

		_add({ "Shader", "Shader", "Rendering", { ShaderLibrary::FRAGMENT, ".vert" }, Custom::ContentShader, "GLSL",
			[](EditorContext&, const Path& _file) { OpenShaderEditor(NameOf(_file)); },
			{ { "Shader", "NewShader", "A sprite shader (GLSL), edited in the Shader Editor.",
				[](const Path&, const std::string& _name) { return ShaderLibrary::Save(_name, DefaultShaderSource(), ""); } } } });

		// Only the class at first: the window writes every value when it opens.
		_add({ "Material", "Material", "Rendering", { ObjectAsset::MATERIAL }, Custom::ContentShader, "MAT",
			[](EditorContext&, const Path& _file) { OpenObjectAsset(NameOf(_file), ObjectAsset::MATERIAL); },
			{ { "Material", "NewMaterial", "A shader and the values of its parameters, shared by the sprites, particles and images that use it (materialFile).",
				[](const Path&, const std::string& _name) { return TextAssets::Save(_name, ObjectAsset::MATERIAL, "class = SpriteComponent\n"); } } } });

		_add({ "Particles", "Particle Preset", "Rendering", { ObjectAsset::PARTICLES }, Custom::ContentShader, "FX",
			[](EditorContext&, const Path& _file) { OpenObjectAsset(NameOf(_file), ObjectAsset::PARTICLES); },
			{ { "Particle Preset", "NewParticles", "The values of a particle effect, shared by every ParticleComponent that uses it (presetFile).",
				[](const Path&, const std::string& _name) { return TextAssets::Save(_name, ObjectAsset::PARTICLES, "class = ParticleComponent\n"); } } } });

		_add({ "Shape", "Shape", "Physics", { ShapeAssets::EXTENSION }, Custom::ContentShape, "SHP",
			[](EditorContext&, const Path& _file) { OpenShapeEditor(NameOf(_file)); },
			{ { "Shape", "NewShape", "A polygon (sprites, images, colliders), edited in the Shape Editor.",
				[](const Path&, const std::string& _name) { return ShapeAssets::Save(_name, Polygon2D::Regular(6, 50.f)); } } } });

		_add({ "InputAction", "Input Action", "Input", { InputAssets::ACTION_EXTENSION }, Custom::ContentInput, "IA",
			[](EditorContext&, const Path& _file) { OpenInputMappingEditor(NameOf(_file), ""); },
			{ { "Input Action", "NewAction", "Something the player does (Jump, Move), edited in the Input Mapping Editor.",
				[](const Path&, const std::string& _name) { InputAction _action; _action.name = _name; return InputAssets::SaveAction(_action); } } } });

		_add({ "InputContext", "Input Context", "Input", { InputAssets::CONTEXT_EXTENSION }, Custom::ContentInput, "IMC",
			[](EditorContext&, const Path& _file) { OpenInputMappingEditor("", NameOf(_file)); },
			{ { "Input Context", "NewContext", "The keys and buttons of a set of actions, edited in the Input Mapping Editor.",
				[](const Path&, const std::string& _name) { InputContext _context; _context.name = _name; return InputAssets::SaveContext(_context); } } } });

		_add({ "Data", "Data Asset", "Gameplay", { ObjectAsset::DATA }, Custom::ContentOther, "DATA",
			[](EditorContext&, const Path& _file) { OpenObjectAsset(NameOf(_file), ObjectAsset::DATA); },
			{ { "Data Asset", "NewData", "The values of a component class (engine or script), read by code with ObjectAsset::Apply.",
				[](const Path&, const std::string& _name) { return TextAssets::Save(_name, ObjectAsset::DATA, "class = \n"); } } } });
		return _types;
	}

	struct AssetTypesState
	{
		std::vector<AssetType>	types;
		bool					ready	= false;
	} state;

	std::vector<AssetType>& Types()
	{
		if (!state.ready)
		{
			state.types = EngineTypes();
			state.ready = true;
		}
		return state.types;
	}

	std::string Lower(std::string _text)
	{
		std::ranges::transform(_text, _text.begin(), [](unsigned char _c) { return static_cast<char>(std::tolower(_c)); });
		return _text;
	}
}

void AssetTypes::Register(AssetType _type)
{
	for (std::string& _extension : _type.extensions) _extension = Lower(_extension);
	std::vector<AssetType>& _types = Types();
	const auto _same = std::ranges::find_if(_types, [&_type](const AssetType& _t) { return _t.id == _type.id; });
	if (_same != _types.end()) *_same = std::move(_type);
	else _types.push_back(std::move(_type));
}

const std::vector<AssetType>& AssetTypes::All()
{
	return Types();
}

const AssetType* AssetTypes::Find(const std::string& _id)
{
	const std::vector<AssetType>& _types = Types();
	const auto _found = std::ranges::find_if(_types, [&_id](const AssetType& _t) { return _t.id == _id; });
	return _found != _types.end() ? &*_found : nullptr;
}

const AssetType* AssetTypes::Of(const std::filesystem::path& _path)
{
	std::error_code _error;
	if (std::filesystem::is_directory(_path, _error)) return &Folder();
	return OfExtension(Lower(_path.extension().string()));
}

const AssetType* AssetTypes::OfExtension(const std::string& _extension)
{
	if (_extension.empty()) return nullptr;
	for (const AssetType& _type : Types())
		if (std::ranges::find(_type.extensions, _extension) != _type.extensions.end()) return &_type;
	return nullptr;
}

const AssetType& AssetTypes::Folder()
{
	return Types().front();	// always the first of EngineTypes
}

std::string AssetTypes::LabelOf(const std::filesystem::path& _path)
{
	const AssetType* _type = Of(_path);
	return _type ? _type->label : "File";
}

void AssetTypes::Open(EditorContext& _context, const std::filesystem::path& _file)
{
	LOG(VerbosityType::Log, "Content: open " + _file.generic_string());
	const AssetType* _type = Of(_file);
	if (_type && _type->open) _type->open(_context, _file);
	else ContentInternal::OpenWithSystem(_file);
}
