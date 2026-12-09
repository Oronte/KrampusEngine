#pragma once
#include "EditorContext.h"
#include <imgui.h>
#include <functional>

namespace Krampus
{

	/// <summary>
	/// One action of the editor (Save Scene, Compile, Sprite Editor...), written once and used by the menus, the Command palette and
	/// the keyboard. Its id is also the name of its shortcut (Shortcuts.h) when it has one: the menus show that key.
	/// </summary>
	struct EditorCommand
	{
		std::string									id;
		std::string									category;		// group shown by the Command palette
		std::string									tooltip;		// shown by the menu item
		std::string									keywords;		// other words the Command palette finds it by ("build" for Compile)
		std::function<void(EditorContext&)>			run;
		std::function<bool(EditorContext&)>			canRun;			// empty: always
		std::function<std::string(EditorContext&)>	label;			// menu text that changes ("Undo Move"); empty: the id
		std::function<bool(EditorContext&)>			checked;		// a toggle: the menu shows a check mark when true
		bool										globalShortcut	= true;		// its key works anywhere (false: the panel it belongs to checks it)
		bool										inPalette		= true;
	};

	/// <summary>
	/// The commands of the editor (EditorCommands.cpp). Plugins keep adding theirs through EditorPlugin::AddCommands.
	/// </summary>
	namespace Commands
	{
		/// <summary>Registers the editor's commands. Call once, after Shortcuts::Initialize.</summary>
		void Initialize();

		const std::vector<EditorCommand>& All();

		/// <returns>The command, or nullptr.</returns>
		const EditorCommand* Find(const std::string& _id);

		bool CanRun(const std::string& _id, EditorContext& _context);

		/// <returns>False when the command does not exist or cannot run now.</returns>
		bool Run(const std::string& _id, EditorContext& _context);

		/// <summary>The menu item of a command: its label, its key, greyed when it cannot run, its tooltip. Runs it when clicked.</summary>
		bool MenuItem(const std::string& _id, EditorContext& _context);

		/// <summary>The toolbar button of a command: its label (or _label), greyed when it cannot run, its tooltip with its key. Runs it when clicked.</summary>
		bool Button(const std::string& _id, EditorContext& _context, const char* _label = nullptr, const ImVec2& _size = ImVec2(0.f, 0.f));

		/// <summary>Every frame: runs the commands whose key was pressed (only those with globalShortcut).</summary>
		void HandleShortcuts(EditorContext& _context);
	}
}
