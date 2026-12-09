#include "TestFramework.h"
#include "Core/Settings.h"
#include "Reflection/Reflection.h"
#include "Utilities/System/AtomicFile.h"
#include <fstream>

using namespace Krampus;

namespace
{
	const std::filesystem::path FILE_PATH = "SettingsTest.cfg";

	void WriteText(const std::filesystem::path& _path, const std::string& _text)
	{
		std::ofstream _file(_path, std::ios::trunc);
		_file << _text;
	}

	std::string ReadText(const std::filesystem::path& _path)
	{
		std::ifstream _file(_path);
		return std::string(std::istreambuf_iterator<char>(_file), std::istreambuf_iterator<char>());
	}
}

// The defaults are the values before the first file read: a Reset puts back those, not the ones of the file.
TEST(Settings_DefaultsAreTheValuesBeforeTheFile)
{
	WriteText(FILE_PATH, "[TimeSettings]\ntimeScale = 2\nmaxFrameRate = 144\n");
	TimeSettings _time;
	CHECK(!_time.HasDefaults());
	CHECK(EngineSettings::LoadSections(FILE_PATH, { &_time }));
	CHECK(_time.HasDefaults());
	CHECK(_time.timeScale == 2.f);
	CHECK(_time.maxFrameRate == 144);
	CHECK(!_time.IsDefault("timeScale"));

	CHECK(_time.ResetProperty("timeScale"));
	CHECK(_time.timeScale == 1.f);
	CHECK(_time.IsDefault("timeScale"));
	CHECK(_time.maxFrameRate == 144);	// only that one

	_time.ResetToDefaults();
	CHECK(_time.maxFrameRate == 60);
	CHECK(!_time.ResetProperty("noSuchProperty"));

	// Read again: the defaults stay the first ones, not the file's.
	CHECK(EngineSettings::LoadSections(FILE_PATH, { &_time }));
	_time.ResetToDefaults();
	CHECK(_time.timeScale == 1.f);
}

TEST(Settings_MissingFileStillGivesDefaults)
{
	AudioSettings _audio;
	CHECK(!EngineSettings::LoadSections("NoSuchFile.cfg", { &_audio }));
	CHECK(_audio.HasDefaults());
	CHECK(_audio.GetDefault("globalVolume") != nullptr);
}

TEST(Settings_SaveRoundTripLeavesNoTemporaryFile)
{
	TimeSettings _time;
	_time.maxFrameRate = 75;
	CHECK(EngineSettings::SaveSections(FILE_PATH, { &_time }));
	CHECK(!std::filesystem::exists(std::filesystem::path(FILE_PATH).concat(".tmp")));

	TimeSettings _read;
	CHECK(EngineSettings::LoadSections(FILE_PATH, { &_read }));
	CHECK(_read.maxFrameRate == 75);
}

// A save that cannot be written keeps the old file whole.
TEST(Settings_FailedSaveKeepsTheOldFile)
{
	WriteText(FILE_PATH, "old");
	const std::filesystem::path _temp = std::filesystem::path(FILE_PATH).concat(".tmp");
	std::filesystem::create_directory(_temp);	// the temporary file cannot be made
	CHECK(!WriteFileAtomic(FILE_PATH, "new"));
	CHECK(ReadText(FILE_PATH) == "old");
	std::filesystem::remove(_temp);

	CHECK(WriteFileAtomic(FILE_PATH, "new"));
	CHECK(ReadText(FILE_PATH) == "new");
}

TEST(Settings_MetadataOnProperties)
{
	const ClassInfo* _ship = ClassRegistry::Find("ShipSettings");
	CHECK(_ship != nullptr);
	if (!_ship) return;
	for (const PropertyInfo* _property : _ship->GetProperties())
	{
		if (_property->name == "windowMode") CHECK(_property->apply == SettingApply::Restart);
		if (_property->name == "windowWidth") CHECK(_property->unit == "px");
		if (_property->name == "startScene") CHECK(_property->apply == SettingApply::Immediate);
	}
}
