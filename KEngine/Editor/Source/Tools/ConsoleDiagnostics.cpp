#include "ConsoleInternal.h"
#include "EditorWidgets.h"
#include "EditorBuild.h"
#include "EditorAssets.h"
#include "Actors/Actor.h"
#include "GameFramework/Level.h"
#include "Managers/ActorManager.h"
#include "Core/ContentPath.h"
#include "Core/AssetPack.h"
#include <map>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <dbghelp.h>
#pragma comment(lib, "dbghelp.lib")

using namespace Krampus;
using namespace Krampus::Console;

namespace
{
	struct DiagnosticsState
	{
		std::map<uint64_t, std::vector<StackFrame>>	stacks;		// named stacks, by store position
	} state;

	constexpr size_t MAX_NAMED_STACKS = 64;

	std::string Lower(std::string _text)
	{
		std::transform(_text.begin(), _text.end(), _text.begin(), [](unsigned char _c) { return static_cast<char>(std::tolower(_c)); });
		return _text;
	}

	bool IsSourceFile(const std::filesystem::path& _path)
	{
		static constexpr const char* EXTENSIONS[] = { ".cpp", ".h", ".hpp", ".inl", ".c", ".cc", ".cxx", ".hxx", ".cmake", ".def" };
		const std::string _extension = Lower(_path.extension().string());
		if (_path.filename() == "CMakeLists.txt") return true;	// a CMake error of the build (Error List)
		return std::any_of(std::begin(EXTENSIONS), std::end(EXTENSIONS), [&](const char* _known) { return _extension == _known; });
	}

	bool IsSystemModule(const std::string& _module)
	{
		const std::string _lower = Lower(_module);
		return _lower == "ntdll.dll" || _lower == "kernel32.dll" || _lower == "kernelbase.dll" || _lower.starts_with("ucrtbase")
			|| _lower.starts_with("vcruntime") || _lower.starts_with("msvcp");
	}

	void Name(StackFrame& _frame, HANDLE _process)
	{
		HMODULE _module = nullptr;
		if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(_frame.address), &_module))
		{
			wchar_t _path[MAX_PATH] = { };
			GetModuleFileNameW(_module, _path, MAX_PATH);
			_frame.module = std::filesystem::path(_path).filename().string();
		}
		else _frame.module = "(module unloaded)";

		const DWORD64 _address = _frame.address - 1;	// a return address points after the call: the call's own line is one byte before
		alignas(SYMBOL_INFO) char _buffer[sizeof(SYMBOL_INFO) + 512] = { };
		SYMBOL_INFO* _symbol = reinterpret_cast<SYMBOL_INFO*>(_buffer);
		_symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
		_symbol->MaxNameLen = 511;
		DWORD64 _displacement = 0;
		if (SymFromAddr(_process, _address, &_displacement, _symbol)) _frame.function = _symbol->Name;

		IMAGEHLP_LINE64 _line{ };
		_line.SizeOfStruct = sizeof(_line);
		DWORD _lineDisplacement = 0;
		if (SymGetLineFromAddr64(_process, _address, &_lineDisplacement, &_line))
		{
			_frame.file = _line.FileName;
			_frame.line = static_cast<int>(_line.LineNumber);
		}
		_frame.system = IsSystemModule(_frame.module) || _frame.function.starts_with("Krampus::Logger::");
	}
}

bool Console::FlowButton(const char* _label)
{
	const float _width = ImGui::CalcTextSize(_label, nullptr, true).x + ImGui::GetStyle().FramePadding.x * 2.f;
	ImGui::SameLine();
	if (ImGui::GetContentRegionAvail().x < _width) ImGui::NewLine();
	return ImGui::SmallButton(_label);
}

bool Console::ResolveSource(const char* _file, std::filesystem::path& _out)
{
	if (!_file || !*_file) return false;
	const std::filesystem::path _path(_file);
	if (!IsSourceFile(_path)) return false;
	std::error_code _error;
	if (std::filesystem::is_regular_file(_path, _error)) { _out = _path; return true; }

	// Built on another computer or the project moved: the same file under this project (the editor runs from its root).
	const std::string _generic = _path.generic_string();
	for (const char* _marker : { "/KEngine/", "/Content/", "/Plugins/", "/Tests/" })
		if (const size_t _at = _generic.rfind(_marker); _at != std::string::npos)
		{
			const std::filesystem::path _local = std::filesystem::current_path(_error) / _generic.substr(_at + 1);
			if (std::filesystem::is_regular_file(_local, _error)) { _out = _local; return true; }
		}
	return false;
}

void Console::OpenSource(const char* _file, int _line)
{
	std::filesystem::path _path;
	if (!ResolveSource(_file, _path))
	{
		LOG_WARNING(std::string("Console: ") + (_file && *_file ? _file : "(no file)") + " is not a source file on this computer (moved or deleted?).");
		return;
	}
	OpenSolution(_path, std::max(_line, 0));
}

void Console::ForgetStacks(uint64_t _first)
{
	state.stacks.erase(state.stacks.begin(), state.stacks.lower_bound(_first));
}

const std::vector<StackFrame>& Console::StackOf(uint64_t _position)
{
	if (const auto _found = state.stacks.find(_position); _found != state.stacks.end()) return _found->second;
	if (state.stacks.size() >= MAX_NAMED_STACKS) state.stacks.erase(state.stacks.begin());
	std::vector<StackFrame>& _frames = state.stacks[_position];
	if (!panel.store.Contains(_position)) return _frames;

	// DbgHelp only for the time of the lookup: the crash reporter of the host initializes it again on a crash.
	const HANDLE _process = GetCurrentProcess();
	SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS | SYMOPT_LOAD_LINES);
	const bool _ours = SymInitialize(_process, nullptr, TRUE);
	if (!_ours) SymRefreshModuleList(_process);	// already initialized: only learn the modules loaded since
	for (void* const _address : panel.store.At(_position).stack)
	{
		StackFrame& _frame = _frames.emplace_back();
		_frame.address = reinterpret_cast<uint64_t>(_address);
		Name(_frame, _process);
	}
	if (_ours) SymCleanup(_process);
	return _frames;
}

std::string Console::StackText(uint64_t _position)
{
	std::string _text;
	for (const StackFrame& _frame : StackOf(_position))
	{
		_text += std::format("{}!{}", _frame.module, _frame.function.empty() ? std::format("0x{:X}", _frame.address) : _frame.function);
		if (_frame.line > 0) _text += std::format(" ({}:{})", _frame.file, _frame.line);
		_text.push_back('\n');
	}
	return _text;
}

void Console::DrawStack(uint64_t _position)
{
	const std::vector<StackFrame>& _frames = StackOf(_position);
	ConsoleSettings& _settings = *panel.settings;
	const size_t _hidden = _settings.showSystemFrames ? 0 : static_cast<size_t>(std::count_if(_frames.begin(), _frames.end(), [](const StackFrame& _frame) { return _frame.system; }));
	ImGui::TextDisabled("%zu frames%s", _frames.size(), _hidden ? std::format(", {} hidden", _hidden).c_str() : "");
	ImGui::SameLine();
	bool _system = _settings.showSystemFrames;
	if (ImGui::Checkbox("System frames", &_system)) { _settings.showSystemFrames = _system; SavePrefs(); }
	EditorUI::Tooltip("Also shows the frames of Windows, of the C runtime and of the Logger itself.");
	ImGui::SameLine();
	if (ImGui::SmallButton("Copy Stack")) ImGui::SetClipboardText(StackText(_position).c_str());
	EditorUI::Tooltip("Every frame (module!function (file:line)) to the clipboard.");

	if (!ImGui::BeginTable("##stack", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_Resizable | ImGuiTableFlags_SizingStretchProp)) return;
	ImGui::TableSetupColumn("Function", ImGuiTableColumnFlags_WidthStretch, 3.f);
	ImGui::TableSetupColumn("Source", ImGuiTableColumnFlags_WidthStretch, 1.5f);
	ImGui::TableSetupColumn("Module", ImGuiTableColumnFlags_WidthStretch, 1.f);
	for (size_t _i = 0; _i < _frames.size(); ++_i)
	{
		const StackFrame& _frame = _frames[_i];
		if (_frame.system && !_settings.showSystemFrames) continue;
		ImGui::PushID(static_cast<int>(_i));
		ImGui::TableNextRow();
		ImGui::TableSetColumnIndex(0);
		if (_frame.function.empty()) ImGui::TextDisabled("0x%llX (no symbol)", static_cast<unsigned long long>(_frame.address));
		else ImGui::TextUnformatted(_frame.function.c_str());
		ImGui::TableSetColumnIndex(1);
		if (_frame.line > 0)
		{
			const std::string _where = std::format("{}:{}", FileName(_frame.file.c_str()), _frame.line);
			if (ImGui::SmallButton(_where.c_str())) OpenSource(_frame.file.c_str(), _frame.line);
			EditorUI::Tooltip((_frame.file + "\nClick: opens it at this line in Visual Studio.").c_str());
		}
		else ImGui::TextDisabled("no line");
		ImGui::TableSetColumnIndex(2);
		ImGui::TextDisabled("%s", _frame.module.c_str());
		ImGui::PopID();
	}
	ImGui::EndTable();
}

Actor* Console::ActorOf(const LogEntry& _entry)
{
	if (_entry.objectId == 0 || !panel.context) return nullptr;
	Level* _level = panel.context->GetLevel();
	if (!_level) return nullptr;
	for (const std::unique_ptr<Actor>& _actor : _level->GetActorManager().GetActors())
		if (_actor->GetId() == _entry.objectId) return _actor.get();
	return nullptr;
}

void Console::ObjectActions(const LogEntry& _entry, bool _menu)
{
	if (_entry.objectId == 0) return;
	Actor* _actor = ActorOf(_entry);
	const char* _gone = "Not in the open level any more (destroyed, or another scene): only its name and id were kept.";
	const auto _action = [&](const char* _label, const char* _tooltip) -> bool
	{
		bool _clicked = false;
		if (_menu) _clicked = ImGui::MenuItem(_label, nullptr, false, _actor != nullptr);
		else
		{
			ImGui::BeginDisabled(!_actor);
			_clicked = FlowButton(_label);
			ImGui::EndDisabled();
		}
		EditorUI::Tooltip(_actor ? _tooltip : _gone);
		return _clicked && _actor;
	};
	if (_action("Select Actor", "Selects it: the World Outliner shows it, the Inspector edits it.")) panel.context->Select(_actor);
	if (_action("Focus Actor", "Selects it and frames it in the Viewport."))
	{
		panel.context->Select(_actor);
		panel.context->focusRequested = true;
	}
}

std::filesystem::path Console::AssetFileOf(const LogEntry& _entry)
{
	if (_entry.asset.empty() || _entry.asset.starts_with("_internal/") || _entry.asset.starts_with(AssetPack::PLUGIN_PREFIX)) return { };
	std::error_code _error;
	const std::filesystem::path _given(_entry.asset);
	if (_given.is_absolute()) return std::filesystem::is_regular_file(_given, _error) ? _given : std::filesystem::path();

	std::string _name = _given.generic_string();
	if (_name.starts_with("Content/")) _name.erase(0, 8);
	// A name with its extension ("Hero.png"), else the kinds named without one ("Enemies/Bat" for a .kshape).
	std::vector<std::string> _candidates = { _name };
	for (const char* _extension : { ".kshape", ".kcurve", ".kinputaction", ".kinputcontext", ".frag", ".vert", ".ka7", ".kanim", ".kanimgraph", ".kparticles", ".kmaterial", ".kdata" })
		_candidates.push_back(_name + _extension);
	for (const std::string& _candidate : _candidates)
		if (const ContentPath::Kind* _kind = ContentPath::KindOf(_candidate))
		{
			const std::filesystem::path _file = ContentPath::Resolve(_kind->folder, _candidate);
			if (std::filesystem::is_regular_file(_file, _error)) return _file;
		}
	return { };
}

void Console::AssetActions(const LogEntry& _entry, bool _menu)
{
	if (_entry.asset.empty()) return;
	const std::filesystem::path _file = AssetFileOf(_entry);
	const bool _engine = _entry.asset.starts_with("_internal/") || _entry.asset.starts_with(AssetPack::PLUGIN_PREFIX);
	const char* _why = _engine ? "An asset of the engine or of a plugin: not in the Content browser." : "Missing: no such file in Content.";
	const auto _action = [&](const char* _label, const char* _tooltip) -> bool
	{
		bool _clicked = false;
		if (_menu) _clicked = ImGui::MenuItem(_label, nullptr, false, !_file.empty());
		else
		{
			ImGui::BeginDisabled(_file.empty());
			_clicked = FlowButton(_label);
			ImGui::EndDisabled();
		}
		EditorUI::Tooltip(_file.empty() ? _why : _tooltip);
		return _clicked && !_file.empty();
	};
	if (_action("Show in Content Browser", "Opens its folder in the Content browser and selects it.")) ShowInContentBrowser(_file);
	if (_action("Open Asset", "Opens it in its editor (or the program Windows uses for it).") && panel.context) OpenAsset(*panel.context, _file);
}

void Console::ToggleBookmark(uint64_t _position)
{
	if (!panel.store.Contains(_position)) return;
	if (!panel.bookmarks.erase(_position)) panel.bookmarks.insert(_position);
	if (panel.bookmarkedOnly) panel.refilter = true;
}
