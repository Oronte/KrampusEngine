#include "SkeletalEditorInternal.h"
#include "EditorTools.h"
#include "EditorWidgets.h"
#include "EditorTheme.h"
#include "EditorNotifications.h"
#include "Shortcuts.h"
#include "Core/TextAssets.h"
#include "Managers/TextureManager.h"
#include <SFML/Graphics/Texture.hpp>
#include <filesystem>

using namespace Krampus;
using namespace Krampus::SkeletalEditor;

// Skeletal Editor: makes skeletons (.kskel: bones, slots, sprites, skins, sockets) and their animations (.kskanim), like Spine's
// Setup and Animate modes. Opened from the Content browser. Files are saved as soon as the mouse is released (like the Animation
// Editor), each with its own Undo / Redo (Ctrl+Z / Ctrl+Y while the window has the focus).

namespace
{
	std::vector<std::unique_ptr<Instance>> instances;

	void Push(Document& _doc, const std::string& _text, const std::string& _key)
	{
		_doc.dirty = true;
		if (!_key.empty() && _key == _doc.lastKey) return;	// one drag = one step
		_doc.lastKey = _key;
		_doc.undo.push_back(_text);
		if (_doc.undo.size() > 200) _doc.undo.erase(_doc.undo.begin());
		_doc.redo.clear();
	}

	void SaveSkeleton(Instance& _instance)
	{
		if (!_instance.skeletonDoc.dirty) return;
		_instance.skeletonDoc.dirty = false;
		std::vector<std::string> _errors;
		if (!_instance.skeleton.Validate(&_errors))
		{
			LOG_WARNING("Skeletal Editor: " + _instance.file + SkeletonAsset::EXTENSION + " not saved: " + (_errors.empty() ? "invalid" : _errors.front()));
			return;
		}
		if (SkeletonAsset::Save(_instance.file, _instance.skeleton)) _instance.skeletonDoc.savedText = _instance.skeleton.Encode();
		else LOG_WARNING("Skeletal Editor: could not write " + _instance.file + SkeletonAsset::EXTENSION);
	}

	void SaveAnimation(Instance& _instance)
	{
		if (!_instance.animationDoc.dirty || _instance.animationName.empty()) return;
		_instance.animationDoc.dirty = false;
		_instance.animation.Sort();
		std::vector<std::string> _errors;
		if (!_instance.animation.Validate(&_errors))
		{
			LOG_WARNING("Skeletal Editor: " + _instance.animationName + SkeletalAnimation::EXTENSION + " not saved: " + (_errors.empty() ? "invalid" : _errors.front()));
			return;
		}
		if (SkeletalAnimation::Save(_instance.animationName, _instance.animation)) _instance.animationDoc.savedText = _instance.animation.Encode();
		else LOG_WARNING("Skeletal Editor: could not write " + _instance.animationName + SkeletalAnimation::EXTENSION);
	}

	void Save(Instance& _instance)
	{
		SaveSkeleton(_instance);
		SaveAnimation(_instance);
	}

	// A file changed on disk (by hand, by a tool) while the editor has no unsaved change of it: read it again.
	void ReloadChangedFiles(Instance& _instance)
	{
		if (_instance.seenTextVersion == TextAssets::Version()) return;
		_instance.seenTextVersion = TextAssets::Version();
		if (!_instance.skeletonDoc.dirty)
			if (const std::string* _text = TextAssets::Read(_instance.file, SkeletonAsset::EXTENSION); _text && *_text != _instance.skeletonDoc.savedText)
			{
				SkeletonAsset _read;
				if (SkeletonAsset::Decode(*_text, _read))
				{
					_instance.skeleton = std::move(_read);
					_instance.skeletonDoc = Document{ {}, {}, {}, *_text, false };
					_instance.pick = Pick::None;
					++_instance.skeletonVersion;
				}
			}
		if (!_instance.animationDoc.dirty && !_instance.animationName.empty())
			if (const std::string* _text = TextAssets::Read(_instance.animationName, SkeletalAnimation::EXTENSION); _text && *_text != _instance.animationDoc.savedText)
			{
				SkeletalAnimation _read;
				if (SkeletalAnimation::Decode(*_text, _read))
				{
					_instance.animation = std::move(_read);
					_instance.animationDoc = Document{ {}, {}, {}, *_text, false };
					_instance.keys.clear();
				}
			}
	}

	void Restore(Instance& _instance, bool _redo)
	{
		const bool _animate = _instance.mode == Mode::Animate && !_instance.animationName.empty();
		Document& _doc = _animate ? _instance.animationDoc : _instance.skeletonDoc;
		std::vector<std::string>& _from = _redo ? _doc.redo : _doc.undo;
		std::vector<std::string>& _to = _redo ? _doc.undo : _doc.redo;
		if (_from.empty()) return;
		_to.push_back(_animate ? _instance.animation.Encode() : _instance.skeleton.Encode());
		if (_animate)
		{
			SkeletalAnimation::Decode(_from.back(), _instance.animation);
			_instance.keys.clear();
		}
		else
		{
			SkeletonAsset::Decode(_from.back(), _instance.skeleton);
			++_instance.skeletonVersion;
			if (_instance.pick == Pick::Bone && _instance.picked >= static_cast<int>(_instance.skeleton.bones.size())) _instance.pick = Pick::None;
			if (_instance.pick == Pick::Slot && _instance.picked >= static_cast<int>(_instance.skeleton.slots.size())) _instance.pick = Pick::None;
			if (_instance.pick == Pick::Socket && _instance.picked >= static_cast<int>(_instance.skeleton.sockets.size())) _instance.pick = Pick::None;
			if (_instance.pick == Pick::Ik && _instance.picked >= static_cast<int>(_instance.skeleton.iks.size())) _instance.pick = Pick::None;
		}
		_from.pop_back();
		_doc.lastKey.clear();
		_doc.dirty = true;
	}

	Instance& Find(const std::string& _file)
	{
		for (const std::unique_ptr<Instance>& _instance : instances)
			if (_instance->file == _file)
			{
				_instance->open = true;
				_instance->focus = true;
				return *_instance;
			}
		Instance& _new = *instances.emplace_back(std::make_unique<Instance>());
		_new.file = _file;
		if (!SkeletonAsset::Load(_file, _new.skeleton))
			Notify("Skeletal Editor: " + _file + SkeletonAsset::EXTENSION + " cannot be read (see the Console)", NotifyType::Warning);
		_new.skeletonDoc.savedText = _new.skeleton.Encode();
		_new.seenTextVersion = TextAssets::Version();
		_new.curves.current = "Bone";		// the curve widget adds keys only to a named curve
		return _new;
	}

	const char* ToolName(Tool _tool)
	{
		switch (_tool)
		{
		case Tool::Select:	return "Select";
		case Tool::Move:	return "Move";
		case Tool::Rotate:	return "Rotate";
		case Tool::Scale:	return "Scale";
		case Tool::Create:	return "Create bone";
		}
		return "";
	}

	void DrawToolbar(Instance& _instance)
	{
		const ImVec4 _lit = EditorTheme::Get(EditorTheme::Custom::Selection);
		const auto _toggle = [&](const char* _label, bool _on)
		{
			if (_on) ImGui::PushStyleColor(ImGuiCol_Button, _lit);
			const bool _clicked = ImGui::Button(_label);
			if (_on) ImGui::PopStyleColor();
			return _clicked;
		};

		if (_toggle("Setup", _instance.mode == Mode::Setup)) _instance.mode = Mode::Setup;
		EditorUI::Tooltip("Edits the skeleton: bones, slots and their pictures, skins, sockets (the rest pose).");
		ImGui::SameLine();
		if (_toggle("Animate", _instance.mode == Mode::Animate)) _instance.mode = Mode::Animate;
		EditorUI::Tooltip("Edits an animation of this skeleton: every change of the pose is keyed at the time cursor.");
		ImGui::SameLine();
		ImGui::TextDisabled("|");
		for (const Tool _tool : { Tool::Select, Tool::Move, Tool::Rotate, Tool::Scale, Tool::Create })
		{
			if (_tool == Tool::Create && _instance.mode != Mode::Setup) continue;
			ImGui::SameLine();
			if (_toggle(ToolName(_tool), _instance.tool == _tool)) _instance.tool = _tool;
		}
		EditorUI::Tooltip("Create bone: drag in the viewport from where the bone starts to where it ends; it is a child of the picked bone.");
		if (_instance.mode != Mode::Setup && _instance.tool == Tool::Create) _instance.tool = Tool::Select;

		ImGui::SameLine();
		ImGui::TextDisabled("|");
		ImGui::SameLine();
		ImGui::SetNextItemWidth(130.f);
		if (ImGui::BeginCombo("##skin", _instance.skin.c_str()))
		{
			for (const SkinData& _skin : _instance.skeleton.skins)
				if (ImGui::Selectable(_skin.name.c_str(), _skin.name == _instance.skin))
				{
					_instance.skin = _skin.name;
					++_instance.skeletonVersion;
				}
			ImGui::EndCombo();
		}
		EditorUI::Tooltip("The skin shown (over \"default\") and the one the slot pictures are edited in.");
		ImGui::SameLine();
		ImGui::Checkbox("Bones", &_instance.showBones);
		ImGui::SameLine();
		if (ImGui::Button("Frame")) _instance.frameNext = true;
		EditorUI::Tooltip("Fits the whole skeleton in the viewport.");

		ImGui::SameLine();
		ImGui::TextDisabled("|");
		const bool _animate = _instance.mode == Mode::Animate && !_instance.animationName.empty();
		const Document& _doc = _animate ? _instance.animationDoc : _instance.skeletonDoc;
		ImGui::SameLine();
		ImGui::BeginDisabled(_doc.undo.empty());
		if (ImGui::Button("Undo")) Restore(_instance, false);
		ImGui::EndDisabled();
		EditorUI::Tooltip(_animate ? "Undoes the last change of the animation (Ctrl+Z)." : "Undoes the last change of the skeleton (Ctrl+Z).");
		ImGui::SameLine();
		ImGui::BeginDisabled(_doc.redo.empty());
		if (ImGui::Button("Redo")) Restore(_instance, true);
		ImGui::EndDisabled();
	}

	void HandleShortcuts(Instance& _instance)
	{
		if (ImGui::GetIO().WantTextInput) return;
		if (_instance.curves.graphHovered && _instance.mode == Mode::Animate) return;	// the curve widget handles its own keys
		if (Shortcuts::Pressed("Undo")) Restore(_instance, false);
		if (Shortcuts::Pressed("Redo") || Shortcuts::Pressed("Redo (second key)")) Restore(_instance, true);
		if (Shortcuts::Pressed("Focus Selection")) _instance.frameNext = true;
		if (_instance.mode == Mode::Animate && !_instance.animationName.empty())
		{
			if (Shortcuts::Pressed("Delete Selection") && !_instance.keys.empty())
			{
				ChangeAnimation(_instance);
				SkeletalEditing::DeleteKeys(_instance.animation, _instance.keys);
				_instance.keys.clear();
			}
			if (Shortcuts::Pressed("Copy") && !_instance.keys.empty()) _instance.clipboard = SkeletalEditing::Copy(_instance.animation, _instance.keys);
			if (Shortcuts::Pressed("Paste") && !_instance.clipboard.empty)
			{
				ChangeAnimation(_instance);
				_instance.keys = SkeletalEditing::Paste(_instance.animation, _instance.clipboard, _instance.time);
			}
			if (Shortcuts::Pressed("Duplicate") && !_instance.keys.empty())
			{
				ChangeAnimation(_instance);
				_instance.keys = SkeletalEditing::Duplicate(_instance.animation, _instance.keys);
			}
			return;
		}
		if (Shortcuts::Pressed("Delete Selection") && _instance.mode == Mode::Setup && _instance.picked >= 0)
		{
			ChangeSkeleton(_instance);
			if (_instance.pick == Pick::Bone) _instance.skeleton.RemoveBone(_instance.picked);
			else if (_instance.pick == Pick::Slot) _instance.skeleton.RemoveSlot(_instance.picked);
			else if (_instance.pick == Pick::Socket) _instance.skeleton.sockets.erase(_instance.skeleton.sockets.begin() + _instance.picked);
			else if (_instance.pick == Pick::Ik) _instance.skeleton.RemoveIk(_instance.picked);
			_instance.pick = Pick::None;
			_instance.picked = -1;
		}
	}

	void DrawWindow(EditorContext& _context, Instance& _instance)
	{
		ReloadChangedFiles(_instance);
		AdvancePlayback(_instance, ImGui::GetIO().DeltaTime);
		DrawToolbar(_instance);
		if (_instance.mode == Mode::Animate) DrawAnimationBar(_instance);
		if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)) HandleShortcuts(_instance);

		const bool _animate = _instance.mode == Mode::Animate && !_instance.animationName.empty();
		const float _bottom = _animate ? std::max(200.f, ImGui::GetContentRegionAvail().y * 0.4f) : 0.f;
		ImGui::BeginChild("Top", ImVec2(0.f, -_bottom));
		ImGui::BeginChild("Hierarchy", ImVec2(230.f, 0.f), ImGuiChildFlags_Borders | ImGuiChildFlags_ResizeX);
		DrawHierarchy(_instance);
		ImGui::EndChild();
		ImGui::SameLine();
		ImGui::BeginChild("Viewport", ImVec2(-300.f, 0.f), ImGuiChildFlags_Borders, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
		UpdatePreview(_instance);
		DrawViewport(_context, _instance);
		ImGui::EndChild();
		ImGui::SameLine();
		ImGui::BeginChild("Inspector", ImVec2(0.f, 0.f), ImGuiChildFlags_Borders);
		if (_instance.mode == Mode::Setup) DrawSetupInspector(_instance);
		else DrawPoseInspector(_instance);
		ImGui::EndChild();
		ImGui::EndChild();
		if (_animate) DrawAnimationPanels(_instance);
	}
}

// ---- Shared helpers

void SkeletalEditor::ChangeSkeleton(Instance& _instance, const std::string& _key)
{
	Push(_instance.skeletonDoc, _instance.skeleton.Encode(), _key);
	++_instance.skeletonVersion;
}

void SkeletalEditor::ChangeAnimation(Instance& _instance, const std::string& _key)
{
	Push(_instance.animationDoc, _instance.animation.Encode(), _key);
}

void SkeletalEditor::OpenAnimation(Instance& _instance, const std::string& _name)
{
	SaveAnimation(_instance);
	_instance.animationName.clear();
	_instance.animation = SkeletalAnimation();
	_instance.animationDoc = Document();
	_instance.keys.clear();
	_instance.curveReady = false;
	_instance.time = 0.f;
	_instance.playing = false;
	if (_name.empty()) return;
	if (!SkeletalAnimation::Load(_name, _instance.animation))
	{
		Notify("Skeletal Editor: " + _name + SkeletalAnimation::EXTENSION + " cannot be read (see the Console)", NotifyType::Warning);
		_instance.animation = SkeletalAnimation();
		return;
	}
	_instance.animationName = _name;
	_instance.animationDoc.savedText = _instance.animation.Encode();
	_instance.mode = Mode::Animate;
}

const sf::Texture* SkeletalEditor::TextureOf(Instance& _instance, const std::string& _name)
{
	if (_name.empty()) return nullptr;
	auto _it = _instance.textures.find(_name);
	if (_it == _instance.textures.end()) _it = _instance.textures.emplace(_name, M_TEXTURE.GetSharedTexture(String(_name))).first;
	return _it->second.get();
}

ImU32 SkeletalEditor::Rgba(std::uint32_t _rgba, float _alpha)
{
	return IM_COL32((_rgba >> 24) & 0xFF, (_rgba >> 16) & 0xFF, (_rgba >> 8) & 0xFF, static_cast<int>((_rgba & 0xFF) * _alpha));
}

std::uint32_t SkeletalEditor::PackColor(const float _rgba[4])
{
	std::uint32_t _out = 0;
	for (int _i = 0; _i < 4; ++_i) _out = (_out << 8) | static_cast<std::uint32_t>(std::clamp(_rgba[_i], 0.f, 1.f) * 255.f + 0.5f);
	return _out;
}

void SkeletalEditor::UnpackColor(std::uint32_t _rgba, float _out[4])
{
	for (int _i = 0; _i < 4; ++_i) _out[_i] = static_cast<float>((_rgba >> (24 - 8 * _i)) & 0xFF) / 255.f;
}

int SkeletalEditor::PickedBone(const Instance& _instance)
{
	const SkeletonAsset& _s = _instance.skeleton;
	switch (_instance.pick)
	{
	case Pick::Bone:	return _instance.picked >= 0 && _instance.picked < static_cast<int>(_s.bones.size()) ? _instance.picked : -1;
	case Pick::Slot:	return _instance.picked >= 0 && _instance.picked < static_cast<int>(_s.slots.size()) ? _s.slots[_instance.picked].bone : -1;
	case Pick::Socket:	return _instance.picked >= 0 && _instance.picked < static_cast<int>(_s.sockets.size()) ? _s.sockets[_instance.picked].bone : -1;
	case Pick::Ik:		return _instance.picked >= 0 && _instance.picked < static_cast<int>(_s.iks.size()) ? _s.iks[_instance.picked].target : -1;
	default:			return -1;
	}
}

// ---- Entry points

namespace Krampus
{
	void OpenSkeletalEditor(const std::string& _skeleton)
	{
		Find(_skeleton);
	}

	void OpenSkeletalAnimation(const std::string& _animation)
	{
		SkeletalAnimation _read;
		if (!SkeletalAnimation::Load(_animation, _read))
		{
			Notify("Skeletal Editor: " + _animation + SkeletalAnimation::EXTENSION + " cannot be read (see the Console)", NotifyType::Warning);
			return;
		}
		if (_read.skeleton.empty() || !TextAssets::Exists(_read.skeleton, SkeletonAsset::EXTENSION))
		{
			Notify("Skeletal Editor: " + _animation + SkeletalAnimation::EXTENSION + " names no existing skeleton (\"" + _read.skeleton
				+ "\"): set its \"skeleton = \" line, or create the animation from its skeleton's window", NotifyType::Warning);
			return;
		}
		Instance& _instance = Find(_read.skeleton);
		if (_instance.animationName != _animation) OpenAnimation(_instance, _animation);
		_instance.mode = Mode::Animate;
	}

	void SaveSkeletalEditorChanges()
	{
		for (const std::unique_ptr<Instance>& _instance : instances) Save(*_instance);
	}

	void DrawSkeletalEditor(EditorContext& _context)
	{
		for (const std::unique_ptr<Instance>& _instance : instances)
		{
			if (!_instance->open) continue;
			const bool _dirty = _instance->skeletonDoc.dirty || _instance->animationDoc.dirty;
			const std::string _title = std::filesystem::path(_instance->file).filename().string() + (_dirty ? " *" : "")
				+ (_instance->animationName.empty() ? "" : " / " + std::filesystem::path(_instance->animationName).filename().string())
				+ " - Skeletal Editor###Skeletal:" + _instance->file;
			ImGui::SetNextWindowSize(ImVec2(1280.f, 760.f), ImGuiCond_FirstUseEver);
			if (_instance->focus)
			{
				ImGui::SetNextWindowFocus();
				_instance->focus = false;
			}
			if (ImGui::Begin(_title.c_str(), &_instance->open)) DrawWindow(_context, *_instance);
			ImGui::End();

			if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
			{
				_instance->skeletonDoc.lastKey.clear();		// the next change is a new undo step
				_instance->animationDoc.lastKey.clear();
				Save(*_instance);
			}
		}
		std::erase_if(instances, [](const std::unique_ptr<Instance>& _instance)
		{
			if (_instance->open) return false;
			Save(*_instance);
			return true;
		});
	}
}
