#include "EditorContext.h"
#include <fstream>
#include <sstream>
#include "ContentBrowser.h"

using namespace Krampus;
using namespace Krampus::ContentInternal;

// The Content browsers open and how each one looked, for the next session and after a hot reload.
// Settings/Editor/ContentBrowser.cfg: personal (each person has their own folders open), never packed.
// One "[Browser]" section per window, then "key = value" lines; an unknown key or a bad value is skipped.

namespace
{
	const std::filesystem::path FILE_PATH = EDITOR_DATA_DIRECTORY / "ContentBrowser.cfg";

	std::string Trim(const std::string& _text)
	{
		const size_t _first = _text.find_first_not_of(" \t\r");
		if (_first == std::string::npos) return "";
		return _text.substr(_first, _text.find_last_not_of(" \t\r") - _first + 1);
	}

	void Apply(BrowserState& _browser, const std::string& _key, const std::string& _value)
	{
		try
		{
			if (_key == "folder")				_browser.current = _value;
			else if (_key == "view")			_browser.view = static_cast<ContentView>(std::clamp(std::stoi(_value), 0, 2));
			else if (_key == "sort")			_browser.sort = static_cast<ContentSort>(std::clamp(std::stoi(_value), 0, 3));
			else if (_key == "descending")		_browser.descending = _value == "1";
			else if (_key == "tileSize")		_browser.tileSize = std::clamp(std::stof(_value), 56.f, 192.f);
			else if (_key == "sources")			_browser.showSources = _value == "1";
			else if (_key == "sourcesWidth")	_browser.sourcesWidth = std::clamp(std::stof(_value), 80.f, 600.f);
			else if (_key == "subfolders")		_browser.searchSubfolders = _value == "1";
			else if (_key == "preview")			_browser.showPreview = _value == "1";
			else if (_key == "height")			_browser.drawerHeight = std::clamp(std::stof(_value), 120.f, 2000.f);
			else if (_key == "pinned")			_browser.drawerPinned = _value == "1";
			else if (_key == "types")
			{
				_browser.typeFilters.clear();
				std::stringstream _list(_value);
				for (std::string _id; std::getline(_list, _id, ',');)
					if (!Trim(_id).empty()) _browser.typeFilters.push_back(Trim(_id));
			}
		}
		catch (...) { }	// a damaged value keeps the default
	}
}

void ContentInternal::LoadBrowsers(std::vector<BrowserState>& _browsers)
{
	_browsers.clear();
	std::ifstream _file(FILE_PATH);
	for (std::string _line; std::getline(_file, _line);)
	{
		_line = Trim(_line);
		if (_line.empty() || _line.front() == '#') continue;
		if (_line == "[Browser]" || _line == "[Drawer]")
		{
			_browsers.emplace_back().drawer = _line == "[Drawer]";
			continue;
		}
		const size_t _equal = _line.find('=');
		if (_equal == std::string::npos || _browsers.empty()) continue;
		Apply(_browsers.back(), Trim(_line.substr(0, _equal)), Trim(_line.substr(_equal + 1)));
	}
	// The "Content" window first (id 0, always there), the drawer once, the ids by their place.
	std::stable_partition(_browsers.begin(), _browsers.end(), [](const BrowserState& _b) { return !_b.drawer; });
	if (_browsers.empty() || _browsers.front().drawer) _browsers.insert(_browsers.begin(), BrowserState());
	const auto _drawer = std::find_if(_browsers.begin(), _browsers.end(), [](const BrowserState& _b) { return _b.drawer; });
	if (_drawer == _browsers.end()) _browsers.emplace_back().drawer = true;
	else _browsers.erase(std::remove_if(std::next(_drawer), _browsers.end(), [](const BrowserState& _b) { return _b.drawer; }), _browsers.end());
	for (std::size_t _i = 0; _i < _browsers.size(); ++_i) _browsers[_i].id = _browsers[_i].drawer ? DRAWER_ID : static_cast<int>(_i);
}

void ContentInternal::SaveBrowsers(const std::vector<BrowserState>& _browsers)
{
	std::error_code _error;
	std::filesystem::create_directories(FILE_PATH.parent_path(), _error);
	std::ofstream _file(FILE_PATH, std::ios::trunc);
	_file << "# The Content browsers open and how each one looks (written by the editor).\n";
	for (const BrowserState& _browser : _browsers)
	{
		if (!_browser.open) continue;
		_file << (_browser.drawer ? "[Drawer]\n" : "[Browser]\n")
			<< "folder = " << _browser.current.generic_string() << "\n"
			<< "view = " << static_cast<int>(_browser.view) << "\n"
			<< "sort = " << static_cast<int>(_browser.sort) << "\n"
			<< "descending = " << (_browser.descending ? 1 : 0) << "\n"
			<< "tileSize = " << _browser.tileSize << "\n"
			<< "sources = " << (_browser.showSources ? 1 : 0) << "\n"
			<< "sourcesWidth = " << _browser.sourcesWidth << "\n"
			<< "subfolders = " << (_browser.searchSubfolders ? 1 : 0) << "\n"
			<< "preview = " << (_browser.showPreview ? 1 : 0) << "\n"
			<< (_browser.drawer ? "height = " + std::to_string(static_cast<int>(_browser.drawerHeight)) + "\npinned = " + (_browser.drawerPinned ? "1" : "0") + "\n" : "")
			<< "types = ";
		for (size_t _i = 0; _i < _browser.typeFilters.size(); ++_i) _file << (_i ? "," : "") << _browser.typeFilters[_i];
		_file << "\n";
	}
}
