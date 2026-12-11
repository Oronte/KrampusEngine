#include "ConsoleExport.h"
#include <ctime>
#include <regex>

using namespace Krampus;

namespace
{
	std::string TimeText(const LogEntry& _entry)
	{
		const std::time_t _seconds = std::chrono::system_clock::to_time_t(_entry.time);
		const auto _ms = std::chrono::duration_cast<std::chrono::milliseconds>(_entry.time.time_since_epoch()).count() % 1000;
		std::tm _local{ };
		localtime_s(&_local, &_seconds);
		char _text[40];
		const size_t _length = std::strftime(_text, sizeof(_text), "%Y-%m-%d %H:%M:%S", &_local);
		std::snprintf(_text + _length, sizeof(_text) - _length, ".%03d", static_cast<int>(_ms));
		return _text;
	}

	std::string FileText(const LogEntry& _entry, const ExportOptions& _options)
	{
		std::string _file = _entry.file ? _entry.file : "";
		if (!_options.fullPaths)
			if (const size_t _slash = _file.find_last_of("/\\"); _slash != std::string::npos) _file.erase(0, _slash + 1);
		return _file;
	}

	std::string Csv(std::string_view _text)
	{
		if (_text.find_first_of(",\"\r\n") == std::string_view::npos) return std::string(_text);
		std::string _out = "\"";
		for (const char _c : _text) { if (_c == '"') _out += '"'; _out += _c; }
		return _out + '"';
	}

	std::string Json(std::string_view _text)
	{
		std::string _out = "\"";
		for (const char _c : _text)
		{
			switch (_c)
			{
			case '"':	_out += "\\\""; break;
			case '\\':	_out += "\\\\"; break;
			case '\n':	_out += "\\n"; break;
			case '\r':	_out += "\\r"; break;
			case '\t':	_out += "\\t"; break;
			default:
				if (static_cast<unsigned char>(_c) < 0x20)
				{
					char _escape[8];
					std::snprintf(_escape, sizeof(_escape), "\\u%04x", static_cast<unsigned>(static_cast<unsigned char>(_c)));
					_out += _escape;
				}
				else _out += _c;	// UTF-8 bytes stay as they are
			}
		}
		return _out + '"';
	}

	void Text(std::string& _out, const ExportRow& _row, const ExportOptions& _options)
	{
		const LogEntry& _entry = *_row.entry;
		if (_options.time) _out += "[" + TimeText(_entry) + "] ";
		_out += std::string(VerbosityName(_entry.type)) + ": ";
		if (_options.category && !_row.category.empty()) _out += _row.category + ": ";
		_out += _entry.message;
		if (_options.source && _entry.line > 0) _out += " (" + FileText(_entry, _options) + ":" + std::to_string(_entry.line) + " " + (_entry.function ? _entry.function : "") + ")";
		if (_options.metadata)
		{
			_out += " {frame " + std::to_string(_entry.frame) + ", thread " + std::to_string(_entry.thread);
			if (_entry.objectId) _out += ", actor " + _entry.objectName + " #" + std::to_string(_entry.objectId);
			if (!_entry.asset.empty()) _out += ", asset " + _entry.asset;
			_out += "}";
		}
		_out += '\n';
		if (_options.stack)
			for (const std::string& _frame : _row.stack) _out += "    at " + _frame + '\n';
	}

	void Markdown(std::string& _out, const ExportRow& _row, const ExportOptions& _options)
	{
		const LogEntry& _entry = *_row.entry;
		const bool _multiLine = _entry.message.find('\n') != std::string::npos;
		_out += "- **" + std::string(VerbosityName(_entry.type)) + "**";
		if (_options.category && !_row.category.empty()) _out += " `" + _row.category + "`";
		if (_options.time) _out += " " + TimeText(_entry);
		if (_options.source && _entry.line > 0) _out += " `" + FileText(_entry, _options) + ":" + std::to_string(_entry.line) + "`";
		if (_options.metadata)
		{
			_out += " (frame " + std::to_string(_entry.frame) + ", thread " + std::to_string(_entry.thread);
			if (_entry.objectId) _out += ", actor " + _entry.objectName;
			if (!_entry.asset.empty()) _out += ", asset " + _entry.asset;
			_out += ")";
		}
		// The message in a code block: its text is never read as Markdown (*, _, # in a log stay as they are).
		if (!_multiLine) _out += "\n  ```\n  " + _entry.message + "\n  ```\n";
		else
		{
			_out += "\n  ```\n";
			size_t _start = 0;
			while (_start <= _entry.message.size())
			{
				const size_t _end = std::min(_entry.message.find('\n', _start), _entry.message.size());
				_out += "  " + _entry.message.substr(_start, _end - _start) + "\n";
				_start = _end + 1;
			}
			_out += "  ```\n";
		}
		if (_options.stack && !_row.stack.empty())
		{
			_out += "  Call stack:\n  ```\n";
			for (const std::string& _frame : _row.stack) _out += "  " + _frame + "\n";
			_out += "  ```\n";
		}
	}

	std::string LowerSlashes(std::string _text)
	{
		for (char& _c : _text) _c = _c == '\\' ? '/' : static_cast<char>(std::tolower(static_cast<unsigned char>(_c)));
		return _text;
	}
}

const char* Krampus::FormatExtension(ExportFormat _format)
{
	static constexpr const char* EXTENSIONS[] = { ".txt", ".csv", ".json", ".md" };
	return EXTENSIONS[static_cast<int>(_format)];
}

std::string Krampus::ExportLogs(const std::vector<ExportRow>& _rows, const ExportOptions& _options)
{
	std::string _out = _options.bom ? "\xEF\xBB\xBF" : "";
	switch (_options.format)
	{
	case ExportFormat::Text:
		for (const ExportRow& _row : _rows) Text(_out, _row, _options);
		break;
	case ExportFormat::Csv:
	{
		// RFC 4180: comma, a field with a comma, a quote or a line break is quoted, CRLF between records.
		std::vector<std::string> _header;
		if (_options.time) _header.push_back("Time");
		_header.push_back("Level");
		if (_options.category) _header.push_back("Category");
		_header.push_back("Message");
		if (_options.source) for (const char* _name : { "File", "Line", "Function" }) _header.push_back(_name);
		if (_options.metadata) for (const char* _name : { "Frame", "Thread", "Actor", "ActorId", "Asset", "Id" }) _header.push_back(_name);
		if (_options.stack) _header.push_back("Stack");
		for (size_t _i = 0; _i < _header.size(); ++_i) _out += (_i ? "," : "") + _header[_i];
		_out += "\r\n";
		for (const ExportRow& _row : _rows)
		{
			const LogEntry& _entry = *_row.entry;
			std::vector<std::string> _fields;
			if (_options.time) _fields.push_back(TimeText(_entry));
			_fields.push_back(VerbosityName(_entry.type));
			if (_options.category) _fields.push_back(_row.category);
			_fields.push_back(_entry.message);
			if (_options.source)
			{
				_fields.push_back(FileText(_entry, _options));
				_fields.push_back(_entry.line > 0 ? std::to_string(_entry.line) : "");
				_fields.push_back(_entry.function ? _entry.function : "");
			}
			if (_options.metadata)
			{
				_fields.push_back(std::to_string(_entry.frame));
				_fields.push_back(std::to_string(_entry.thread));
				_fields.push_back(_entry.objectName);
				_fields.push_back(_entry.objectId ? std::to_string(_entry.objectId) : "");
				_fields.push_back(_entry.asset);
				_fields.push_back(std::to_string(_entry.id));
			}
			if (_options.stack)
			{
				std::string _stack;
				for (const std::string& _frame : _row.stack) _stack += (_stack.empty() ? "" : "\n") + _frame;
				_fields.push_back(_stack);
			}
			for (size_t _i = 0; _i < _fields.size(); ++_i) _out += (_i ? "," : "") + Csv(_fields[_i]);
			_out += "\r\n";
		}
		break;
	}
	case ExportFormat::Json:
		_out += "[\n";
		for (size_t _r = 0; _r < _rows.size(); ++_r)
		{
			const LogEntry& _entry = *_rows[_r].entry;
			_out += "  { ";
			if (_options.time) _out += "\"time\": " + Json(TimeText(_entry)) + ", \"elapsed\": " + std::to_string(_entry.elapsed) + ", ";
			_out += "\"level\": " + Json(VerbosityName(_entry.type));
			if (_options.category) _out += ", \"category\": " + Json(_rows[_r].category);
			_out += ", \"message\": " + Json(_entry.message);
			if (_options.source) _out += ", \"file\": " + Json(FileText(_entry, _options)) + ", \"line\": " + std::to_string(_entry.line) + ", \"function\": " + Json(_entry.function ? _entry.function : "");
			if (_options.metadata)
			{
				_out += ", \"id\": " + std::to_string(_entry.id) + ", \"frame\": " + std::to_string(_entry.frame) + ", \"thread\": " + std::to_string(_entry.thread);
				if (_entry.objectId) _out += ", \"actor\": " + Json(_entry.objectName) + ", \"actorId\": " + std::to_string(_entry.objectId);
				if (!_entry.asset.empty()) _out += ", \"asset\": " + Json(_entry.asset);
			}
			if (_options.stack && !_rows[_r].stack.empty())
			{
				_out += ", \"stack\": [";
				for (size_t _i = 0; _i < _rows[_r].stack.size(); ++_i) _out += (_i ? ", " : "") + Json(_rows[_r].stack[_i]);
				_out += "]";
			}
			_out += _r + 1 < _rows.size() ? " },\n" : " }\n";
		}
		_out += "]\n";
		break;
	case ExportFormat::Markdown:
		_out += "# Logs (" + std::to_string(_rows.size()) + " lines)\n\n";
		for (const ExportRow& _row : _rows) Markdown(_out, _row, _options);
		break;
	}
	return _out;
}

std::vector<ImportedLine> Krampus::ParseLogFile(std::istream& _in)
{
	// shortcut: the category is the first "Word: " after the level (no space, at most 40 characters): a message that starts with
	// "Word: " and has no category reads as one. The file does not say which it was; the categories of this run could tell.
	static const std::regex LINE(R"(^\[([0-9/]+ [0-9:]+)\] (VeryVerbose|Verbose|Log|Display|Warning|Error|Fatal): (.*)$)");
	static const std::regex SOURCE(R"( \(File : (.*) \| Func : (.*) \| Line : (-?\d+)\)$)");
	static const std::regex CATEGORY(R"(^([A-Za-z_][A-Za-z0-9_.]{0,39}): )");
	std::vector<ImportedLine> _lines;
	std::string _text;
	bool _open = false;	// the last message may go on (its source part, which ends it, is not read yet)
	const auto _finish = [&]()
	{
		ImportedLine& _last = _lines.back();
		std::smatch _match;
		if (std::regex_search(_last.entry.message, _match, SOURCE))
		{
			_last.file = _match[1];
			_last.function = _match[2];
			_last.entry.line = std::stoi(_match[3]);
			_last.entry.message.erase(static_cast<size_t>(_match.position(0)));
			_open = false;
		}
	};
	bool _first = true;
	while (std::getline(_in, _text))
	{
		if (!_text.empty() && _text.back() == '\r') _text.pop_back();
		if (_first && _text.starts_with("\xEF\xBB\xBF")) _text.erase(0, 3);
		_first = false;
		std::smatch _match;
		if (std::regex_match(_text, _match, LINE))
		{
			ImportedLine& _line = _lines.emplace_back();
			_line.time = _match[1];
			for (int _level = 0; _level < VERBOSITY_COUNT; ++_level)
				if (_match[2] == VerbosityName(static_cast<VerbosityType>(_level))) _line.entry.type = static_cast<VerbosityType>(_level);
			std::string _rest = _match[3];
			std::smatch _category;
			if (std::regex_search(_rest, _category, CATEGORY))
			{
				_line.category = _category[1];
				_rest.erase(0, static_cast<size_t>(_category.length(0)));
			}
			_line.entry.message = std::move(_rest);
			_open = true;
			_finish();
		}
		else if (_open)
		{
			_lines.back().entry.message += "\n" + _text;	// a multi-line message goes on
			_finish();
		}
		else if (!_text.empty())
			_lines.emplace_back().entry.message = _text;	// another form: kept whole, as a Log line
	}
	for (size_t _i = 0; _i < _lines.size(); ++_i)	// the vector is complete: pointers into its strings stay valid
	{
		_lines[_i].entry.id = _i + 1;
		_lines[_i].entry.file = _lines[_i].file.c_str();
		_lines[_i].entry.function = _lines[_i].function.c_str();
	}
	return _lines;
}

std::string Krampus::MaskPaths(std::string _text, const std::vector<std::pair<std::string, std::string>>& _paths)
{
	for (const auto& [_path, _label] : _paths)
	{
		std::string _key = LowerSlashes(_path);
		while (!_key.empty() && _key.back() == '/') _key.pop_back();
		if (_key.size() < 3) continue;	// never mask "C:" alone
		std::string _lower = LowerSlashes(_text);
		size_t _at = 0;
		while ((_at = _lower.find(_key, _at)) != std::string::npos)
		{
			size_t _end = _at + _key.size();
			std::string _after;
			// the rest of the path, up to a space, a quote or a parenthesis, with / for \ (same text either way)
			while (_end < _text.size() && std::string_view(" \t\r\n\"'()<>|,;").find(_text[_end]) == std::string_view::npos)
				_after += _text[_end] == '\\' ? '/' : _text[_end], ++_end;
			const std::string _replacement = _label + _after;
			_text.replace(_at, _end - _at, _replacement);
			_lower.replace(_at, _end - _at, LowerSlashes(_replacement));
			_at += _replacement.size();
		}
	}
	return _text;
}
