#pragma once
#include "Core/GameObject.h"
#include "Utilities/Math/Vector2D.h"
#include <map>
#include <optional>

// Engine settings: the Logger, the physics world, time, window and audio. They live in a file (Settings/EngineSettings.cfg),
// are loaded when the engine starts and applied to every level when it starts. The editor edits them in its Settings window,
// through the same reflection as the Inspector: each section is an object whose properties are described in Reflection/EngineClasses.cpp.

namespace Krampus
{

	class Engine;
	class Level;
	class WorldPhysics;
	struct PropertyInfo;

	/// <summary>
	/// A group of settings (Logger, Physics...). Properties are reflected, so a window can draw and save them without knowing them.
	/// </summary>
	class SettingsSection : public IGameObject
	{
	protected:
		Engine*		engine		= nullptr;

	private:
		std::vector<std::pair<std::string, std::string>>	defaults;	// property name, value as saved: the values before the first file read

		// Values set for this session only (console variables): the file keeps "saved". Mutable: Save drops the ones edited since.
		struct SessionValue { std::string saved, session; };
		mutable std::map<std::string, SessionValue>			sessionValues;

	public:
		/// <summary>Name shown by the settings window.</summary>
		virtual const char* Title() const = 0;

		/// <summary>One line telling what the section is for.</summary>
		virtual const char* Description() const { return ""; }

		/// <summary>Gives the engine the section applies to.</summary>
		void Attach(Engine* _engine) { engine = _engine; }

		/// <summary>Pushes the values to the running engine (and to the level in progress).</summary>
		virtual void Apply() { }

		/// <summary>Pushes the values to a level that starts.</summary>
		virtual void ApplyToLevel(Level& _level) { }

		/// <summary>
		/// Remembers the current values as the defaults: EngineSettings::LoadSections does it once, before the file is read, so the
		/// defaults are the values the code starts with (written once, where the property is declared).
		/// </summary>
		void CaptureDefaults();

		bool HasDefaults() const { return !defaults.empty(); }

		/// <returns>The default of a property as the settings file writes it, or nullptr (unknown property, defaults not captured).</returns>
		const std::string* GetDefault(const std::string& _property) const;

		/// <returns>True when the property holds its default value (or has no known default).</returns>
		bool IsDefault(const std::string& _property);

		/// <summary>Puts one property back to its default, through its setter (a live setting is applied). False if it has none.</summary>
		bool ResetProperty(const std::string& _property);

		/// <summary>Puts every property back to the values of a new project.</summary>
		void ResetToDefaults();

		/// <returns>The description of a property (Reflection), or nullptr.</returns>
		const PropertyInfo* FindProperty(const std::string& _property) const;

		/// <returns>A property's value as the settings file writes it ("0.5", "true", "0, 1000"), or nothing when unknown.</returns>
		std::optional<std::string> GetText(const std::string& _property) const;

		/// <summary>
		/// Sets a property for this session only (applied at once, like the Settings window does): saving the settings writes the value
		/// it had before, unless the property was changed again since (the Settings window), then that new value is saved.
		/// _text must be valid for the property (ConsoleCommands checks it). False when the property is unknown or read only.
		/// </summary>
		bool SetSessionText(const std::string& _property, const std::string& _text);

		/// <summary>Puts back the value the property had before SetSessionText. False when it had no session value.</summary>
		bool ClearSessionText(const std::string& _property);

		/// <returns>True while a session value is set and still the current one.</returns>
		bool HasSessionText(const std::string& _property) const;

		/// <returns>The value to write in the file for this property, given its current text (drops a session value changed since).</returns>
		std::string TextToSave(const std::string& _property, const std::string& _current) const;

		void Construct() override { }
		void Deconstruct() override { }
		void BeginPlay() override { }
		void Tick(const Float& _deltaTime) override { }
		void BeginDestroy() override { }
	};

	/// <summary>
	/// Logger. The values are the static fields of Logger; changing them takes effect at once.
	/// </summary>
	class LoggerSettings : public SettingsSection
	{
	public:
		const char* Title() const override { return "Logger"; }
		const char* Description() const override { return "What is written to the log file (Saved/Logs/log.txt) and the Console, and the sounds that go with it."; }
	};

	/// <summary>
	/// Physics world (box2d). Applied to each level when it starts and to the level in progress when changed.
	/// </summary>
	class PhysicsSettings : public SettingsSection
	{
	public:
		FVector2	gravity					= FVector2(0.f, 1000.f);	// pixels per second squared, y down
		int			subSteps				= 8;
		bool		sleeping				= true;						// resting bodies stop being simulated
		bool		continuous				= true;						// fast bodies do not go through thin ones
		bool		warmStarting			= true;
		float		maxLinearSpeed			= 400.f;					// meters per second
		float		restitutionThreshold	= 1.f;						// below this speed (m/s) nothing bounces
		float		hitEventThreshold		= 1.f;						// m/s
		float		contactHertz			= 30.f;						// contact stiffness
		float		contactDampingRatio		= 10.f;
		float		maxContactPushSpeed		= 3.f;						// m/s, how fast an overlap is pushed apart

		PhysicsSettings();

		const char* Title() const override { return "Physics"; }
		const char* Description() const override { return "The box2d world every level creates: gravity, solver quality and thresholds."; }
		void Apply() override;
		void ApplyToLevel(Level& _level) override;

	private:
		void ApplyTo(WorldPhysics& _physics) const;
	};

	/// <summary>
	/// Time of the game.
	/// </summary>
	class TimeSettings : public SettingsSection
	{
	public:
		float		timeScale		= 1.f;		// 0.5 = slow motion, 2 = twice as fast
		int			maxFrameRate	= 0;		// 0 = unlimited

		const char* Title() const override { return "Time"; }
		const char* Description() const override { return "Speed of the game and frame rate cap."; }
		void Apply() override;
		void ApplyToLevel(Level& _level) override;
	};

	/// <summary>
	/// Window.
	/// </summary>
	class WindowSettings : public SettingsSection
	{
	public:
		bool		verticalSync	= false;

		const char* Title() const override { return "Window"; }
		const char* Description() const override { return "Display options of the game window."; }
		void Apply() override;
	};

	/// <summary>
	/// Audio.
	/// </summary>
	class AudioSettings : public SettingsSection
	{
	public:
		float		globalVolume	= 100.f;	// 0 - 100

		const char* Title() const override { return "Audio"; }
		const char* Description() const override { return "Volume of everything that is played."; }
		void Apply() override;
	};

	/// <summary>
	/// Input: the contexts (Content/Input/*.kinputcontext) the game always has.
	/// </summary>
	class InputSettings : public SettingsSection
	{
	public:
		std::string	defaultContexts;	// comma separated names, added to player 0 at start ("Gameplay, Global")
		int			localPlayers		= 1;		// players on this machine (1 to 4): with more than 1, player i gets gamepad i
		bool		useXInput			= true;		// Xbox pads through XInput (separate triggers, vibration)
		bool		vibration			= true;
		float		vibrationStrength	= 1.f;		// 0 to 1, times what the game asks

		const char* Title() const override { return "Input"; }
		const char* Description() const override { return "Input actions, local players and gamepads: the mapping contexts player 0 always has (Content/Input), vibration."; }
		void Apply() override;
	};

	/// <summary>
	/// Network: the defaults of Host() and Join(), the ones the "Host" and "Join" functions of event lists use.
	/// </summary>
	class NetworkSettings : public SettingsSection
	{
	public:
		int			port			= 7777;				// TCP and UDP
		std::string	address			= "127.0.0.1";		// the host that Join() goes to
		std::string	playerName		= "Player";
		int			maxClients		= 8;
		float		timeout			= 10.f;				// seconds of silence before a player is dropped
		int			discoveryPort	= 7778;				// UDP port of the LAN search (SearchLan)
		bool		lanVisible		= true;				// a host answers the LAN searches (else: join by address only)
		bool		steamEnabled	= false;			// start Steam at launch (needs the Steam client + the SDK): invitations then work from the menu
		int			steamAppId		= 480;				// 480 = Spacewar (Valve's test app). Put your own AppID once the game is on Steam
		bool		steamFriendsOnly = true;			// a Steam game is visible to friends only (else: public lobby list)

		const char* Title() const override { return "Network"; }
		const char* Description() const override { return "Hosting and joining a network game (see NetworkManager). Port, the host address to join, player name, LAN search."; }
		void Apply() override;
	};

	/// <summary>
	/// The packaged game (Ship): the scene it starts on and how its window looks. The editor also opens the start scene when it starts;
	/// the window options only matter for the exe made by File > Package Game.
	/// </summary>
	class ShipSettings : public SettingsSection
	{
	public:
		std::string	startScene		= "MainMenu";			// name of a scene of Content/Scenes (without .ka7)
		std::string	gameName		= "KrampusEngine";		// title of the window
		int			windowMode		= 0;						// 0 borderless at the desktop size, 1 window, 2 fullscreen
		int			windowWidth		= 1280;						// for the window and the fullscreen modes
		int			windowHeight	= 720;
		bool		showSplash		= true;						// the Krampus logo at the start
		std::string	icon;										// "Folder/Name.png" in Content/Textures: icon of the exe and of the window; empty: DEFAULT_ICON
		static constexpr const char* DEFAULT_ICON = "_internal/KrampusLogo.png";
		std::string	packageFolder;								// where File > Package Game writes <gameName>/; empty: Bin/windows-x64/Ship/Package

		const char* Title() const override { return "Ship"; }
		const char* Description() const override { return "The packaged game: first scene, window title and mode, splash screen, icon, output folder. Saved in the settings file, so the package carries them."; }
	};

	/// <summary>
	/// Every section of the engine, and their file.
	/// </summary>
	class EngineSettings
	{
		std::vector<SettingsSection*>	sections;

	public:
		LoggerSettings		logger;
		PhysicsSettings		physics;
		TimeSettings		time;
		WindowSettings		window;
		AudioSettings		audio;
		InputSettings		input;
		NetworkSettings		network;
		ShipSettings		ship;

	public:
		EngineSettings();

		/// <returns>The file the settings are stored in.</returns>
		static std::filesystem::path GetPath();

		const std::vector<SettingsSection*>& GetSections() const { return sections; }

		/// <summary>Gives the engine to every section.</summary>
		void Attach(Engine* _engine);

		/// <summary>Reads the file (a missing file keeps the defaults) without applying anything: the window needs the Ship values before it exists.</summary>
		void LoadFile();

		/// <summary>Reads the file (a missing file keeps the defaults) and applies the values.</summary>
		void Load();

		/// <returns>False if the file could not be written.</returns>
		bool Save() const;

		void ResetAllToDefaults();
		void Apply();
		void ApplyToLevel(Level& _level);

		/// <summary>
		/// Writes the properties of sections as "[Name]" then "property = value" lines (also used for the editor's own settings).
		/// </summary>
		static bool SaveSections(const std::filesystem::path& _path, const std::vector<SettingsSection*>& _sections);

		/// <summary>
		/// Reads such a file into sections. Unknown names are skipped. Returns false if the file does not exist.
		/// </summary>
		static bool LoadSections(const std::filesystem::path& _path, const std::vector<SettingsSection*>& _sections);
	};
}
