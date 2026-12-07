#pragma once
#include "Input/InputAsset.h"
#include "Utilities/System/Event.h"
#include <filesystem>

namespace Krampus
{

	/// <summary>
	/// The input actions and contexts of the game, in Content/Input (packed like every Content file):
	/// Name.kinputaction and Name.kinputcontext. A name may have folders ("Vehicle/Throttle"). Files are read once and kept;
	/// what a player holds is a shared_ptr, so a Save never leaves it with a dead pointer (it reloads on OnChanged).
	/// </summary>
	class InputAssets
	{
	public:
		static constexpr const char*	ACTION_EXTENSION	= ".kinputaction";
		static constexpr const char*	CONTEXT_EXTENSION	= ".kinputcontext";

		static std::filesystem::path Folder();
		static std::filesystem::path ActionPath(const std::string& _name);
		static std::filesystem::path ContextPath(const std::string& _name);

		/// <returns>The action, or nullptr (missing or broken file: a warning, once).</returns>
		static std::shared_ptr<const InputAction> GetAction(const std::string& _name);
		static std::shared_ptr<const InputContext> GetContext(const std::string& _name);

		static bool SaveAction(const InputAction& _action);
		static bool SaveContext(const InputContext& _context);
		static bool DeleteAction(const std::string& _name);
		static bool DeleteContext(const std::string& _name);
		/// <summary>Renames the file, and the bindings of every context that use the action follow.</summary>
		static bool RenameAction(const std::string& _from, const std::string& _to);
		static bool RenameContext(const std::string& _from, const std::string& _to);

		/// <returns>The names in Content/Input (with their folders), sorted.</returns>
		static std::vector<std::string> ListActions();
		static std::vector<std::string> ListContexts();

		/// <summary>Puts an action or context in memory only, without a file (actions made in C++, tests). Replaces a loaded one.</summary>
		static void SetAction(const InputAction& _action);
		static void SetContext(const InputContext& _context);

		/// <summary>Forgets the files read and the ones set in memory: the next Get reads the files again.</summary>
		static void ClearCache();

		/// <summary>Broadcast with the name of an action or context that was saved, renamed or deleted.</summary>
		static Event<const std::string&>& OnChanged();
	};

}
