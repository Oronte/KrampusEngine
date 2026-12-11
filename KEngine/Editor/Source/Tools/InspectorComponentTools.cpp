#include "InspectorTools.h"
#include "InspectorInternal.h"
#include "EditorTools.h"
#include "EditorWidgets.h"
#include "Reflection/Reflection.h"
#include "Components/PhysicsComponent.h"
#include "Components/ParticleComponent.h"
#include "Components/SpatialSoundComponent.h"
#include "Components/NetworkSyncComponent.h"
#include "Components/InputComponent.h"
#include "Graphics/Shaders/ShaderMaterial.h"
#include <imgui.h>
#include <algorithm>
#include <vector>

using namespace Krampus;
using namespace Krampus::InspectorInternal;

namespace
{
	struct Tool
	{
		std::string					id;
		InspectorTools::Accepts		accepts;
		InspectorTools::Draw		draw;
	};

	struct ToolsState
	{
		std::vector<Tool>	tools;
		bool				builtIns	= false;	// the engine's tools are registered on first use
		int					burst		= 20;		// particles of the Burst button
	} toolsState;

	// ---- The engine's tools

	void PhysicsTool(EditorContext& _context, PhysicsComponent& _physics)
	{
		ImGui::SeparatorText("Body (computed)");
		if (!b2Body_IsValid(_physics.GetBodyId()))
		{
			ImGui::TextDisabled("No body yet: it is made when the level builds the actor.");
			return;
		}
		Float _mass = 0.f, _inertia = 0.f;
		FVector2 _center;
		_physics.GetMassData(_mass, _inertia, _center);
		ImGui::Text("Mass %.3f    Inertia %.3f", static_cast<float>(_mass), static_cast<float>(_inertia));
		EditorUI::Tooltip("What the physics engine computed from the shapes and their density (Density changes it). Read only.");
		ImGui::Text("Center of mass %.1f, %.1f px", _center.x, _center.y);
		EditorUI::Tooltip("Where forces and gravity apply, from the body's origin.");
		if (!_context.playing) return;
		const FVector2 _velocity = _physics.GetLinearVelocity();
		ImGui::Text("Velocity %.1f, %.1f px/s    Spin %.2f rad/s", _velocity.x, _velocity.y, static_cast<float>(_physics.GetAngularVelocity()));
		EditorUI::Tooltip("Live, while the game runs.");
		ImGui::TextDisabled("%s", _physics.IsAwake() ? "Awake" : "Asleep (no movement: the engine skips it until something touches it)");
	}

	void ParticleTool(EditorContext&, ParticleComponent& _particles)
	{
		ImGui::SeparatorText("Preview");
		const float _width = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x * 2.f) / 3.f;
		if (ImGui::Button(_particles.IsPlaying() ? "Stop" : "Play", ImVec2(_width, 0.f)))
			_particles.IsPlaying() ? _particles.Stop() : _particles.Play();
		EditorUI::Tooltip("Starts or stops the emission in the Viewport (Preview In Editor on). Not saved: the game starts it as set above.");
		ImGui::SameLine();
		if (ImGui::Button("Restart", ImVec2(_width, 0.f))) _particles.Restart();
		EditorUI::Tooltip("Clears the particles alive and plays again: to see a change from the start.");
		ImGui::SameLine();
		if (ImGui::Button(("Burst " + std::to_string(toolsState.burst)).c_str(), ImVec2(_width, 0.f))) _particles.Burst(toolsState.burst);
		EditorUI::Tooltip("Emits that many particles at once (right click to change the count).");
		if (ImGui::BeginPopupContextItem("##burstCount"))
		{
			ImGui::SetNextItemWidth(120.f);
			EditorUI::SliderInt("Count", &toolsState.burst, 1, 500);
			EditorUI::Tooltip("Particles emitted by the Burst button.");
			ImGui::EndPopup();
		}
		ImGui::TextDisabled("%d alive", _particles.GetAliveCount());
	}

	void SoundTool(EditorContext&, SpatialSoundComponent& _sound)
	{
		ImGui::SeparatorText("Preview");
		const bool _playing = _sound.GetSound().IsPlaying();
		if (ImGui::Button(_playing ? "Stop" : "Play", ImVec2(-FLT_MIN, 0.f)))
			_playing ? _sound.Stop() : _sound.Play();
		EditorUI::Tooltip("Plays the sound now, at its volume and pitch (without the distance to the listener). Nothing is saved.");
	}

	void NetworkTool(EditorContext& _context, NetworkSyncComponent& _sync)
	{
		ImGui::SeparatorText("Network");
		if (!_context.playing)
		{
			ImGui::TextDisabled("Its network id and owner are given at Play.");
			return;
		}
		ImGui::Text("Network id %d    Owner %d", _sync.GetNetworkId(), _sync.GetOwnerId());
		EditorUI::Tooltip("Owner 0 is the host.");
		ImGui::TextDisabled("%s", _sync.IsLocalOwner() ? "Owned here: this game sends its state" : "Owned by another player: its state is received");
	}

	void InputTool(EditorContext&, InputComponent&)
	{
		if (ImGui::Button("Open Input Mapping Editor", ImVec2(-FLT_MIN, 0.f))) OpenInputMappingEditor();
		EditorUI::Tooltip("Where input actions and contexts are made (the bindings above use them).");
	}

	void AnimationTool(EditorContext&, IGameObject& _component)
	{
		DrawStartAnimation(_component);
		if (ImGui::Button("Open Animation Editor", ImVec2(-FLT_MIN, 0.f))) OpenAnimationEditor();
		EditorUI::Tooltip("Where the clips of animated sprites are made.");
		if (ClassNameOf(_component) == "AnimationComponentSM" && ImGui::Button("Open Animation Graph (transitions)", ImVec2(-FLT_MIN, 0.f))) OpenAnimationGraph();
	}

	void RegisterBuiltIns()
	{
		InspectorTools::Register<PhysicsComponent>("Engine.Physics", PhysicsTool);
		InspectorTools::Register<ParticleComponent>("Engine.Particles", ParticleTool);
		InspectorTools::Register<SpatialSoundComponent>("Engine.Sound", SoundTool);
		InspectorTools::Register<NetworkSyncComponent>("Engine.NetworkSync", NetworkTool);
		InspectorTools::Register<InputComponent>("Engine.Input", InputTool);
		InspectorTools::Register("Engine.Animation", [](IGameObject& _object) { return ClassNameOf(_object).starts_with("Animation"); }, AnimationTool);
		InspectorTools::Register("Engine.Material", [](IGameObject& _object) { return dynamic_cast<IShaded*>(&_object) != nullptr; },
			[](EditorContext& _context, IGameObject& _object) { DrawMaterial(_context, *dynamic_cast<IShaded*>(&_object)); });
	}

	std::vector<Tool>& Tools()
	{
		if (!toolsState.builtIns)
		{
			toolsState.builtIns = true;
			RegisterBuiltIns();
		}
		return toolsState.tools;
	}
}

void Krampus::InspectorTools::Register(const std::string& _id, Accepts _accepts, Draw _draw)
{
	std::vector<Tool>& _tools = Tools();
	const auto _same = std::find_if(_tools.begin(), _tools.end(), [&](const Tool& _tool) { return _tool.id == _id; });
	if (_same != _tools.end()) { _same->accepts = std::move(_accepts); _same->draw = std::move(_draw); return; }
	_tools.push_back(Tool{ _id, std::move(_accepts), std::move(_draw) });
	LOG(VerbosityType::Verbose, "Inspector: tool " + _id + " registered");
}

bool Krampus::InspectorTools::HasTools(IGameObject& _object)
{
	for (const Tool& _tool : Tools())
		if (_tool.accepts(_object)) return true;
	return false;
}

void Krampus::InspectorTools::DrawFor(EditorContext& _context, IGameObject& _object)
{
	for (const Tool& _tool : Tools())
	{
		if (!_tool.accepts(_object)) continue;
		ImGui::PushID(_tool.id.c_str());
		_tool.draw(_context, _object);
		ImGui::PopID();
	}
}
