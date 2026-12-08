#include "EditorContext.h"
#include "EditorTools.h"
#include "EditorPanels.h"
#include "EditorWidgets.h"
#include "Shortcuts.h"
#include "Core/ObjectAsset.h"
#include "Core/TextAssets.h"
#include "GameFramework/Level.h"
#include "Actors/EmptyActor.h"
#include "Reflection/Reflection.h"
#include <filesystem>
#include <imgui.h>

using namespace Krampus;

// The windows of the particle presets (.kparticles), materials (.kmaterial) and data assets (.kdata): one window a file.
// The values are edited on a real component that lives in a level of its own (never in the scene), with the Inspector's drawing.

namespace
{
	struct ProxyLevel : Level { ProxyLevel() : Level(nullptr) { } };	// no engine: its actors are never updated nor drawn

	struct Instance
	{
		std::string					file;			// name from Content, without extension
		std::string					extension;
		std::unique_ptr<Level>		level;
		Component*					object	= nullptr;	// owned by the level
		std::string					current;		// the text of the values now
		std::string					saved;			// the text on disk
		std::vector<std::string>	undo, redo;		// texts before each change
		bool						changing = false;	// a change is going on (mouse held): one undo step
		bool						open	= true;
		bool						focus	= true;
	};

	struct ObjectAssetEditorState
	{
		std::vector<std::unique_ptr<Instance>>	instances;
	} state;

	bool IsMaterial(const Instance& _instance) { return _instance.extension == ObjectAsset::MATERIAL; }

	std::string Encode(const Instance& _instance)
	{
		if (!_instance.object) return "class = \n";
		return IsMaterial(_instance) ? ObjectAsset::Encode(*_instance.object, { "shader", "shaderParams" }) : ObjectAsset::Encode(*_instance.object);
	}

	// A new component of the class in a new level, with the values of the text.
	void Build(Instance& _instance, const std::string& _className, const std::string& _text)
	{
		_instance.object = nullptr;
		_instance.level = std::make_unique<ProxyLevel>();
		const ClassInfo* _class = ClassRegistry::Find(_className);
		if (_class && _class->componentFactory)
		{
			_instance.object = _class->componentFactory(_instance.level->SpawnActor<EmptyActor>());
			if (_instance.object) ObjectAsset::Decode(_text, *_instance.object, { "presetFile" });
		}
		_instance.current = Encode(_instance);
	}

	std::string ClassFor(const Instance& _instance, const std::string& _text)
	{
		if (IsMaterial(_instance)) return "SpriteComponent";	// any component with a material: only shader and shaderParams are kept
		if (_instance.extension == ObjectAsset::PARTICLES) return "ParticleComponent";
		return ObjectAsset::ClassOf(_text);
	}

	void Save(Instance& _instance)
	{
		if (_instance.current == _instance.saved) return;
		if (TextAssets::Save(_instance.file, _instance.extension.c_str(), _instance.current))
		{
			_instance.saved = _instance.current;
			LOG(VerbosityType::Log, "Asset Editor: saved " + _instance.file + _instance.extension);
		}
	}

	void Restore(Instance& _instance, std::vector<std::string>& _from, std::vector<std::string>& _to)
	{
		if (_from.empty()) return;
		_to.push_back(_instance.current);
		const std::string _text = _from.back();
		_from.pop_back();
		Build(_instance, ClassFor(_instance, _text), _text);
	}

	const char* KindLabel(const Instance& _instance)
	{
		if (IsMaterial(_instance)) return "Material";
		return _instance.extension == ObjectAsset::PARTICLES ? "Particles" : "Data";
	}

	void DrawClassPicker(Instance& _instance)
	{
		const std::string _current = _instance.object ? ClassNameOf(*_instance.object) : std::string();
		ImGui::SetNextItemWidth(-FLT_MIN);
		if (ImGui::BeginCombo("##class", _current.empty() ? "(pick a component class)" : _current.c_str(), ImGuiComboFlags_HeightLarge))
		{
			for (const ClassInfo* _class : ClassRegistry::GetComponentClasses())
				if (ImGui::Selectable(_class->name.c_str(), _class->name == _current) && _class->name != _current)
				{
					_instance.undo.push_back(_instance.current);
					_instance.redo.clear();
					Build(_instance, _class->name, _instance.current);	// the values with the same names are kept
				}
			ImGui::EndCombo();
		}
		EditorUI::Tooltip("The component class whose values this data asset holds (an engine component or a script KCLASS). A script reads them with ObjectAsset::Apply(name, \".kdata\", *this).");
	}

	void DrawInstance(EditorContext& _context, Instance& _instance)
	{
		if (_instance.extension == ObjectAsset::DATA) DrawClassPicker(_instance);
		if (IsMaterial(_instance)) ImGui::TextDisabled("Used by a component whose 'materialFile' is this file.");
		if (_instance.extension == ObjectAsset::PARTICLES) ImGui::TextDisabled("Used by a ParticleComponent whose 'presetFile' is this file.");

		if (_instance.object)
		{
			ImGui::BeginChild("##values");
			DrawAssetObject(_context, *_instance.object, IsMaterial(_instance));
			ImGui::EndChild();
		}

		// A change is found by its text: one undo step from the first change to the mouse release.
		if (std::string _now = Encode(_instance); _now != _instance.current)
		{
			if (!_instance.changing) { _instance.undo.push_back(_instance.current); _instance.redo.clear(); }
			_instance.changing = true;
			_instance.current = std::move(_now);
		}

		if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows))
		{
			if (Shortcuts::Pressed("Undo")) Restore(_instance, _instance.undo, _instance.redo);
			if (Shortcuts::Pressed("Redo")) Restore(_instance, _instance.redo, _instance.undo);
		}
	}
}

namespace Krampus
{
	void OpenObjectAsset(const std::string& _name, const std::string& _extension)
	{
		for (const std::unique_ptr<Instance>& _instance : state.instances)
			if (_instance->file == _name && _instance->extension == _extension)
			{
				_instance->open = _instance->focus = true;
				return;
			}
		Instance& _new = *state.instances.emplace_back(std::make_unique<Instance>());
		_new.file = _name;
		_new.extension = _extension;
		const std::string* _text = TextAssets::Read(_name, _extension.c_str());
		_new.saved = _text ? *_text : std::string();
		Build(_new, ClassFor(_new, _new.saved), _new.saved);
		Save(_new);	// a new file gets every value written (it held only its class)
	}

	void SaveObjectAssetChanges()
	{
		for (const std::unique_ptr<Instance>& _instance : state.instances) Save(*_instance);
	}

	void DrawObjectAssetEditors(EditorContext& _context)
	{
		for (const std::unique_ptr<Instance>& _instance : state.instances)
		{
			const std::string _title = std::filesystem::path(_instance->file).filename().string() + (_instance->current != _instance->saved ? " *" : "")
				+ " - " + KindLabel(*_instance) + "###Asset:" + _instance->file + _instance->extension;
			ImGui::SetNextWindowSize(ImVec2(420.f, 560.f), ImGuiCond_FirstUseEver);
			if (_instance->focus)
			{
				ImGui::SetNextWindowFocus();
				_instance->focus = false;
			}
			if (ImGui::Begin(_title.c_str(), &_instance->open)) DrawInstance(_context, *_instance);
			ImGui::End();

			if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
			{
				_instance->changing = false;
				Save(*_instance);
			}
		}

		// Closed windows are forgotten, saved first.
		std::erase_if(state.instances, [](const std::unique_ptr<Instance>& _instance)
		{
			if (_instance->open) return false;
			Save(*_instance);
			return true;
		});
	}
}
