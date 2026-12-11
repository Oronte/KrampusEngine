#pragma once
#include "AssetRegistry.h"
#include <string>
#include <string_view>
#include <vector>

namespace Krampus
{
	/// <returns>True when every letter of _pattern is in _text, in order (both lower case): "hro" finds "hero", "plyr" "player".</returns>
	bool FuzzyMatch(std::string_view _text, std::string_view _pattern);

	/// <summary>
	/// The Content browser's search (no ImGui: EngineTests checks it). Same syntax as the Console's: words separated by spaces, all needed.
	///   hero walk            names with both words (each one fuzzy: its letters in order, "hro" finds Hero)
	///   "hero walk"          this exact text in the name
	///   -old                 not this word
	///   png,jpg              one of them (OR)
	///   type:texture         a field: type (its id or label: texture, "input action"), ext, name, path
	///   ext:png,jpg  -type:folder  path:Characters  name:"Hero Walk"
	/// </summary>
	class ContentQuery
	{
	public:
		enum class Field { Name, Type, Ext, Path };

		struct Term
		{
			Field						field	= Field::Name;
			bool						negate	= false;
			bool						exact	= false;	// quoted: a substring, not fuzzy
			std::vector<std::string>	values;				// lower case, OR
		};

		/// <summary>Reads a query. An unknown field is an error (Error()) and the query matches nothing.</summary>
		void Parse(std::string_view _text);

		[[nodiscard]] bool Empty() const { return terms.empty() && error.empty(); }
		[[nodiscard]] const std::string& Error() const { return error; }
		[[nodiscard]] const std::vector<Term>& Terms() const { return terms; }

		/// <param name="_typeId">The id of the file's type ("Texture"), empty for a file of no known type.</param>
		/// <param name="_typeLabel">Its label ("Input Action").</param>
		[[nodiscard]] bool Matches(const AssetRecord& _record, std::string_view _typeId, std::string_view _typeLabel) const;

	private:
		std::vector<Term>	terms;
		std::string			error;
	};
}
