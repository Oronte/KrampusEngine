#pragma once
#include <filesystem>
#include <fstream>
#include <string>

namespace Krampus
{
	/// <summary>
	/// Writes _text to _path through a temporary file (_path.tmp) renamed over it: a crash or a full disk while writing leaves the old
	/// file whole. Text mode, like a plain std::ofstream (CRLF on Windows).
	/// </summary>
	/// <returns>False if the new file could not be written; the old one, if any, is then untouched.</returns>
	inline bool WriteFileAtomic(const std::filesystem::path& _path, const std::string& _text)
	{
		std::error_code _error;
		if (_path.has_parent_path()) std::filesystem::create_directories(_path.parent_path(), _error);

		std::filesystem::path _temp = _path;
		_temp += ".tmp";
		{
			std::ofstream _file(_temp, std::ios::trunc);
			if (!_file) return false;
			_file << _text;
			_file.flush();
			if (!_file)
			{
				_file.close();
				std::filesystem::remove(_temp, _error);
				return false;
			}
		}

		std::filesystem::rename(_temp, _path, _error);	// replaces the old file in one step (MoveFileExW, MOVEFILE_REPLACE_EXISTING)
		if (_error)
		{
			std::filesystem::remove(_temp, _error);
			return false;
		}
		return true;
	}
}
