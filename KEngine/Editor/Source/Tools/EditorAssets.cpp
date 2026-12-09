#include "EditorAssets.h"
#include "EditorTools.h"
#include "EditorScene.h"
#include "EditorBuild.h"
#include "ContentInternal.h"
#include "Core/ContentPath.h"
#include "Core/ObjectAsset.h"
#include "Reflection/Reflection.h"
#include "Actors/Actor.h"
#include "Components/SpriteComponent.h"
#include "Graphics/Resources/AnimationAsset.h"
#include <imgui.h>

using namespace Krampus;

void Krampus::OpenAsset(EditorContext& _context, const std::filesystem::path& _file)
{
	LOG(VerbosityType::Log, "Content: open " + _file.generic_string());
	const std::string _extension = ContentInternal::LowerExtension(_file);
	const std::string _name = ContentPath::AssetNameOf(_file);

	if (_extension == ".ka7")									RequestOpenScene(_context, _file);
	else if (ContentInternal::IsScriptFile(_file))				OpenSolution(_file);
	else if (_extension == ".kshape")							OpenShapeEditor(_name);
	else if (_extension == ".kcurve")							OpenCurveEditor(_name);
	else if (_extension == ".kinputaction")						OpenInputMappingEditor(_name, "");
	else if (_extension == ".kinputcontext")					OpenInputMappingEditor("", _name);
	else if (_extension == ".frag" || _extension == ".vert")	OpenShaderEditor(_name);
	else if (_extension == ".kanim")							OpenAnimationFile(_name);
	else if (_extension == ".kanimgraph")						OpenAnimationGraphFile(_name);
	else if (_extension == ObjectAsset::PARTICLES || _extension == ObjectAsset::MATERIAL || _extension == ObjectAsset::DATA)
																OpenObjectAsset(_name, _extension);
	else														ContentInternal::OpenWithSystem(_file);
}

std::filesystem::path Krampus::DraggedAsset()
{
	const ImGuiPayload* _payload = ImGui::GetDragDropPayload();
	if (!_payload || !_payload->IsDataType(DRAG_ASSET)) return { };
	return std::filesystem::path(static_cast<const char*>(_payload->Data));
}

std::filesystem::path Krampus::SelectedContentFile() { return ContentInternal::g_selectedEntry; }

void Krampus::ShowInContentBrowser(const std::filesystem::path& _file) { ContentInternal::g_menuRequests.selectFile = _file; }

bool Krampus::AcceptAssetDrop(std::string& _name, std::initializer_list<const char*> _extensions)
{
	return AcceptAssetDrop(_name, std::vector<std::string>(_extensions.begin(), _extensions.end()));
}

bool Krampus::AcceptAssetDrop(std::string& _name, const std::vector<std::string>& _extensions)
{
	// Only a file of the right kind lights the target up.
	const std::string _extension = ContentInternal::LowerExtension(DraggedAsset());
	if (_extension.empty() || std::find(_extensions.begin(), _extensions.end(), _extension) == _extensions.end()) return false;

	bool _dropped = false;
	if (ImGui::BeginDragDropTarget())
	{
		if (const ImGuiPayload* _payload = ImGui::AcceptDragDropPayload(DRAG_ASSET))
		{
			_name = ContentPath::AssetNameOf(std::filesystem::path(static_cast<const char*>(_payload->Data)));
			_dropped = true;
		}
		ImGui::EndDragDropTarget();
	}
	return _dropped;
}

bool Krampus::DrawFilePicker(EditorContext& _context, const char* _label, std::string& _name, const char* _extension, const char* _emptyChoice)
{
	bool _changed = false;
	ImGui::PushID(_label);
	const float _edit = ImGui::CalcTextSize("Edit").x + ImGui::GetStyle().FramePadding.x * 2.f;
	ImGui::SetNextItemWidth(std::max(60.f, ImGui::CalcItemWidth() - _edit - ImGui::GetStyle().ItemInnerSpacing.x));
	const ContentPath::Kind* _kind = ContentPath::KindOf(std::string("x") + _extension);
	const std::string _folder = _kind ? _kind->folder : "";
	if (ImGui::BeginCombo("##file", _name.empty() ? _emptyChoice : _name.c_str(), ImGuiComboFlags_HeightLarge))
	{
		if (ImGui::Selectable(_emptyChoice, _name.empty())) { _name.clear(); _changed = true; }
		for (const std::string& _file : ContentPath::List(_folder, { _extension }))
		{
			const std::string _choice = std::filesystem::path(_file).replace_extension().generic_string();
			if (ImGui::Selectable(_choice.c_str(), _choice == _name)) { _name = _choice; _changed = true; }
		}
		ImGui::EndCombo();
	}
	ImGui::SameLine(0.f, ImGui::GetStyle().ItemInnerSpacing.x);
	ImGui::BeginDisabled(_name.empty());
	if (ImGui::Button("Edit")) OpenAsset(_context, ContentPath::Resolve(_folder, _name + _extension));
	ImGui::EndDisabled();
	if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Opens the file in its editor.");
	ImGui::SameLine(0.f, ImGui::GetStyle().ItemInnerSpacing.x);
	ImGui::TextUnformatted(_label);
	ImGui::PopID();
	return _changed;
}

namespace
{
	// Gives a value to a property the way the Inspector does (the setter runs).
	void SetProperty(Krampus::ClassInfo& _class, IGameObject* _object, const std::string& _name, const PropertyValue& _value)
	{
		for (const PropertyInfo* _property : _class.GetProperties())
			if (_property->name == _name) { _property->set(_object, _value); return; }
		LOG_WARNING("Content drop: " + _class.name + " has no property " + _name);
	}

	Component* AddComponent(Actor& _actor, const char* _className)
	{
		ClassInfo* _class = ClassRegistry::Find(_className);
		return _class && _class->componentFactory ? _class->componentFactory(&_actor) : nullptr;
	}
}

Actor* Krampus::SpawnFromAsset(EditorContext& _context, const std::filesystem::path& _file, const FVector2& _position)
{
	const ContentPath::Kind* _kind = ContentPath::KindOf(_file);
	const std::string _folder = _kind ? _kind->folder : "";
	if (_folder == "Scenes")
	{
		RequestOpenScene(_context, _file);
		return nullptr;
	}
	const bool _sprite = _folder == "Textures" || _folder == "Shapes" || _folder == "Animations";
	if (!_sprite && _folder != "Audio" && _folder != "Particles")
	{
		LOG_WARNING("Content drop: a " + std::string(_kind ? _kind->label : "file") + " makes no actor (" + _file.generic_string() + "); drop it on a property in the Inspector");
		return nullptr;
	}
	Level* _level = _context.GetLevel();
	ClassInfo* _actorClass = ClassRegistry::Find("EmptyActor");
	ClassInfo* _spriteClass = ClassRegistry::Find("SpriteComponent");
	if (!_level || !_actorClass || !_actorClass->factory || !_spriteClass) return nullptr;

	const std::string _name = ContentPath::AssetNameOf(_file);
	_context.history.Record(_context, "Add " + _file.stem().string());
	Actor* _actor = _actorClass->factory(_level);
	_actor->SetName(_file.stem().string());
	_actor->SetPosition(_position);

	if (_sprite)
	{
		SpriteComponent* _component = Cast<SpriteComponent>(_spriteClass->componentFactory(_actor));
		if (_component && _folder == "Textures")
		{
			SetProperty(*_spriteClass, _component, "texture", PropertyValue(_name));
			const UVector2 _size = _component->GetShapeObject()->GetTextureRef().GetSize();
			if (_size.x > 0 && _size.y > 0) _component->SetSize(FVector2(static_cast<float>(_size.x), static_cast<float>(_size.y)));
		}
		else if (_component && _folder == "Shapes")
		{
			SetProperty(*_spriteClass, _component, "shape", PropertyValue(2));	// polygon
			SetProperty(*_spriteClass, _component, "polygon", PropertyValue(_name));
		}
		else if (_component)	// an animation: the size of one frame of its first clip
		{
			const bool _graph = _file.extension() == AnimationGraphAsset::EXTENSION;
			const char* _className = _graph ? "AnimationComponentSM" : "AnimationComponent";
			ClassInfo* _animationClass = ClassRegistry::Find(_className);
			if (Component* _animation = AddComponent(*_actor, _className); _animation && _animationClass)
			{
				SetProperty(*_animationClass, _animation, _graph ? "animationGraph" : "animation", PropertyValue(_name));
				SetProperty(*_animationClass, _animation, "playOnBeginPlay", PropertyValue(true));
			}
			AnimationGraphAsset _graphFile;
			const std::string _clips = _graph ? (AnimationGraphAsset::Load(_name, _graphFile) ? _graphFile.animation : std::string()) : _name;
			if (AnimationAsset _asset; AnimationAsset::Load(_clips, _asset) && !_asset.clips.empty())
				_component->SetSize(_asset.clips.front().frameSize);
		}
	}
	else if (_folder == "Particles")
	{
		if (Component* _particles = AddComponent(*_actor, "ParticleComponent"))
			SetProperty(*ClassRegistry::Find("ParticleComponent"), _particles, "presetFile", PropertyValue(_name));
	}
	else if (Component* _sound = AddComponent(*_actor, "SpatialSoundComponent"))
	{
		SetProperty(*ClassRegistry::Find("SpatialSoundComponent"), _sound, "sound", PropertyValue(_name));
	}

	_context.Select(_actor);
	LOG(VerbosityType::Log, "Content drop: " + _actor->GetName() + " made from " + _file.generic_string());
	return _actor;
}
