#include "EditorContext.h"
#include "EditorScene.h"
#include "EditorBuild.h"
#include "EditorTools.h"
#include "EditorWidgets.h"
#include "EditorPlugin.h"
#include "GameplayTagWidgets.h"
#include "Shortcuts.h"
#include "EditorCommands.h"
#include "Reflection/Reflection.h"
#include "Actors/Actor.h"
#include "GameFramework/Level.h"
#include "Utilities/System/AtomicFile.h"
#include "Utilities/System/FuzzySearch.h"
#include <imgui.h>
#include <algorithm>
#include <functional>
#include <fstream>

using namespace Krampus;

namespace
{
	struct Command
	{
		std::string					group;
		std::string					name;
		std::function<void()>		run;
		std::string					key;		// its shortcut, shown on the right
		std::string					keywords;	// synonyms (EditorCommand::keywords)
	};

	// The commands run lately (group + name), newest first: shown first when nothing is typed. Kept in a file for the hot reload.
	const std::filesystem::path HISTORY_FILE = EDITOR_DATA_DIRECTORY / "PaletteHistory.txt";
	constexpr size_t MAX_HISTORY = 8;

	struct PaletteState
	{
		std::vector<std::string>	recent;
		bool						loaded	= false;
	} state;

	std::string HistoryKey(const Command& _command)
	{
		return _command.group + "\t" + _command.name;
	}

	void LoadHistory()
	{
		if (state.loaded) return;
		state.loaded = true;
		std::ifstream _file(HISTORY_FILE);
		for (std::string _line; std::getline(_file, _line) && state.recent.size() < MAX_HISTORY;)
			if (!_line.empty()) state.recent.push_back(_line);
	}

	void Remember(const Command& _command)
	{
		const std::string _key = HistoryKey(_command);
		std::erase(state.recent, _key);
		state.recent.insert(state.recent.begin(), _key);
		if (state.recent.size() > MAX_HISTORY) state.recent.resize(MAX_HISTORY);
		std::string _text;
		for (const std::string& _line : state.recent) _text += _line + "\n";
		if (!WriteFileAtomic(HISTORY_FILE, _text)) LOG_WARNING("Command palette: cannot write " + HISTORY_FILE.generic_string());
	}

	bool	g_open		= false;
	bool	g_justOpen	= false;
	char	g_search[96] = "";
	int		g_cursor	= 0;

	std::string Lower(std::string _text)
	{
		std::transform(_text.begin(), _text.end(), _text.begin(), [](unsigned char _c) { return static_cast<char>(std::tolower(_c)); });
		return _text;
	}

	/// <returns>True when a word of _words (separated by spaces) starts with _word (lower case).</returns>
	bool StartsAWord(const std::string& _words, const std::string& _word)
	{
		const std::string _lower = Lower(_words);
		for (size_t _at = _lower.find(_word); _at != std::string::npos; _at = _lower.find(_word, _at + 1))
			if (_at == 0 || _lower[_at - 1] == ' ') return true;
		return false;
	}

	/// <returns>How well every word typed matches the command: letters in order in its name (FuzzyScore), else the start of a
	/// word of its group or synonyms (no fuzzy match there: it finds too much). -1 when a word matches nothing.</returns>
	int Score(const Command& _command, const std::string& _search)
	{
		const std::string _other = _command.group + " " + _command.keywords;
		int _total = 0;
		size_t _start = 0;
		while (_start < _search.size())
		{
			const size_t _space = _search.find(' ', _start);
			const std::string _word = _search.substr(_start, _space == std::string::npos ? std::string::npos : _space - _start);
			if (!_word.empty())
			{
				int _score = FuzzyScore(_word, _command.name);
				if (_score < 0)
				{
					if (!StartsAWord(_other, _word)) return -1;
					_score = 8 + 4 * static_cast<int>(_word.size());	// above a weak fuzzy match in the name ("vs": Open Solution before Save Scene)
				}
				_total += _score;
			}
			if (_space == std::string::npos) break;
			_start = _space + 1;
		}
		return _total;
	}

	std::vector<Command> BuildCommands(EditorContext& _context)
	{
		std::vector<Command> _all;
		const auto _add = [&](const char* _group, const std::string& _name, std::function<void()> _run) { _all.push_back({ _group, _name, std::move(_run) }); };

		for (const EditorCommand& _command : Commands::All())
		{
			if (!_command.inPalette || (_command.canRun && !_command.canRun(_context))) continue;
			const std::string _id = _command.id;
			_all.push_back({ _command.category, _command.label ? _command.label(_context) : _id, [&_context, _id]() { Commands::Run(_id, _context); },
				Shortcuts::Text(_id), _command.keywords });
		}
		ForEachEditorPluginCommand(_context, [&](const std::string& _plugin, PluginCommand& _command)
		{
			_all.push_back({ _plugin, _command.name, std::move(_command.run) });
		});

		if (Level* _level = _context.GetLevel())
		{
			if (!_context.playing)
				for (ClassInfo* _class : ClassRegistry::GetActorClasses())
					_add("Add Actor", _class->name, [&_context, _class, _level]()
					{
						_context.history.Record(_context, "Add " + _class->name);
						Actor* _actor = _class->factory(_level);
						_actor->SetPosition(_context.cameraCenter);
						_context.Select(_actor);
					});

			for (const std::unique_ptr<Actor>& _actor : _level->GetActorManager().GetActors())
			{
				Actor* _raw = _actor.get();
				_add("Select", _raw->GetName(), [&_context, _raw]() { _context.Select(_raw); });
			}
		}
		return _all;
	}
}

void Krampus::OpenCommandPalette()
{
	g_open = true;
	g_justOpen = true;
}

void Krampus::DrawCommandPalette(EditorContext& _context)
{
	if (!g_open) return;

	const ImGuiViewport* _viewport = ImGui::GetMainViewport();
	ImGui::SetNextWindowPos(ImVec2(_viewport->GetCenter().x, _viewport->Pos.y + _viewport->Size.y * 0.18f), ImGuiCond_Always, ImVec2(0.5f, 0.f));
	ImGui::SetNextWindowSize(ImVec2(520.f, 0.f));
	const ImGuiWindowFlags _flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings
		| ImGuiWindowFlags_AlwaysAutoResize;
	ImGui::PushStyleVar(ImGuiStyleVar_Alpha, EditorUI::Fade(ImGui::GetID("##CommandPalette"), true, 0.12f));
	if (!ImGui::Begin("##CommandPalette", &g_open, _flags))
	{
		ImGui::End();
		ImGui::PopStyleVar();
		return;
	}

	if (g_justOpen)
	{
		g_search[0] = 0;
		g_cursor = 0;
		ImGui::SetKeyboardFocusHere();
		g_justOpen = false;
	}

	ImGui::SetNextItemWidth(-FLT_MIN);
	if (ImGui::InputTextWithHint("##palettesearch", "Type a command, a tool, an actor to add or select...", g_search, sizeof(g_search)))
		g_cursor = 0;
	EditorUI::Tooltip("Type letters of a command, a tool, or an actor to add or select, in order (\"cmp\" finds Compile), or another word for it "
		"(\"build\"). The best matches come first; with nothing typed, the ones you ran lately. Enter runs the highlighted one.");

	LoadHistory();
	const std::string _search = Lower(g_search);
	std::vector<Command> _commands = BuildCommands(_context);
	std::vector<const Command*> _shown;
	if (_search.find_first_not_of(' ') == std::string::npos)
	{
		// nothing typed: the recent ones first (those that can run now), then the list in its order
		for (const std::string& _key : state.recent)
			for (const Command& _command : _commands)
				if (HistoryKey(_command) == _key) { _shown.push_back(&_command); break; }
		for (const Command& _command : _commands)
			if (std::find(_shown.begin(), _shown.end(), &_command) == _shown.end()) _shown.push_back(&_command);
	}
	else
	{
		std::vector<std::pair<int, const Command*>> _scored;
		for (const Command& _command : _commands)
			if (const int _score = Score(_command, _search); _score >= 0) _scored.emplace_back(_score, &_command);
		std::stable_sort(_scored.begin(), _scored.end(), [](const auto& _a, const auto& _b) { return _a.first > _b.first; });
		for (const auto& [_score, _command] : _scored) _shown.push_back(_command);
	}
	if (_shown.size() > 12) _shown.resize(12);

	const int _count = static_cast<int>(_shown.size());
	if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) g_cursor = std::min(g_cursor + 1, _count - 1);
	if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) g_cursor = std::max(g_cursor - 1, 0);
	g_cursor = std::clamp(g_cursor, 0, std::max(_count - 1, 0));

	const Command* _chosen = nullptr;
	for (int _i = 0; _i < _count; ++_i)
	{
		ImGui::PushID(_i);
		const std::string _label = _shown[_i]->name;
		if (ImGui::Selectable(("##row" + std::to_string(_i)).c_str(), _i == g_cursor, 0, ImVec2(0.f, 0.f)))
			_chosen = _shown[_i];
		ImGui::SameLine(8.f);
		ImGui::TextUnformatted(_label.c_str());
		if (!_shown[_i]->key.empty())
		{
			ImGui::SameLine(ImGui::GetWindowWidth() - 230.f);
			ImGui::TextDisabled("%s", _shown[_i]->key.c_str());
		}
		ImGui::SameLine(ImGui::GetWindowWidth() - 120.f);
		ImGui::TextDisabled("%s", _shown[_i]->group.c_str());
		ImGui::PopID();
	}
	if (_count == 0) ImGui::TextDisabled("Nothing matches");
	if (ImGui::IsKeyPressed(ImGuiKey_Enter) && _count > 0) _chosen = _shown[g_cursor];

	if (_chosen)
	{
		const std::function<void()> _run = _chosen->run;	// the list is rebuilt by the command itself otherwise
		Remember(*_chosen);
		g_open = false;
		_run();
	}
	if (ImGui::IsKeyPressed(ImGuiKey_Escape) || (ImGui::IsMouseClicked(0) && !ImGui::IsWindowHovered(ImGuiHoveredFlags_RootAndChildWindows)))
		g_open = false;

	ImGui::End();
	ImGui::PopStyleVar();
}
