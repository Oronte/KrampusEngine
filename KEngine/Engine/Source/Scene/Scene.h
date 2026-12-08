#pragma once
#include "Reflection/Reflection.h"

namespace Krampus
{

	/// <summary>
	/// Saves and loads the actors of a level as a .ka7 scene file (the SaveNode binary format).
	/// Only actors whose class is registered with KACTOR are saved, with their transform, hierarchy and KPROPERTY values
	/// (also for their components). Cameras are saved like any actor; a level that has none gets one when it starts.
	/// </summary>
	class Scene
	{
	public:
		static constexpr const char*	EXTENSION	= ".ka7";

		/// <param name="_quiet">No warnings and a log line for the file only (used for the editor history, which saves often).</param>
		/// <returns>False if the file could not be written.</returns>
		static bool Save(Level& _level, const std::filesystem::path& _path, const bool& _quiet = false);

		/// <summary>Writes a scene with nothing in it (Content browser > Create > Scene).</summary>
		static bool CreateEmpty(const std::filesystem::path& _path);

		/// <summary>
		/// Spawns the actors stored in the file into the level.
		/// </summary>
		/// <returns>False if the file could not be read.</returns>
		static bool Load(Level& _level, const std::filesystem::path& _path);

		/// <summary>
		/// Turns "MainMenu" into Content/Scenes/MainMenu.ka7 (or Content/MainMenu.ka7: see ContentPath), "Levels/Forest" into Content/Levels/Forest.ka7.
		/// A path that starts with Content is kept as it is.
		/// </summary>
		static std::filesystem::path Resolve(const std::string& _nameOrPath);

		/// <summary>
		/// Makes a scene the current level (swapped at the start of the next frame, safe to call from game code).
		/// </summary>
		static void Open(Engine& _engine, const std::string& _nameOrPath);

		/// <summary>
		/// Writes these actors, with their children and components, to a file: what the editor's Copy keeps.
		/// </summary>
		static bool CopyActors(const std::vector<Actor*>& _actors, const std::filesystem::path& _path);

		/// <summary>
		/// Spawns the actors of a CopyActors file in the level, with new ids: a reference from one pasted actor to another goes to
		/// the new copy, a reference to an actor that was not copied stays on it. Returns the new actors without a parent.
		/// </summary>
		static std::vector<Actor*> PasteActors(Level& _level, const std::filesystem::path& _path);
	};

	/// <summary>
	/// A level made only of a scene file. The editor uses it to open and create scenes.
	/// </summary>
	class SceneLevel : public Level
	{
		std::filesystem::path	scenePath;
		std::filesystem::path	templatePath;	// loaded instead when scenePath is empty: a new scene that starts as a copy of it

	public:
		SceneLevel(Engine* _engine)
			: Level(_engine) { }

		/// <param name="_path">Scene to load when the level starts. Empty = empty scene.</param>
		void SetScenePath(const std::filesystem::path& _path)
		{
			scenePath = _path;
		}

		/// <param name="_path">Scene copied into a new scene (empty scenePath): the level is not that file, saving asks for a name.</param>
		void SetTemplatePath(const std::filesystem::path& _path)
		{
			templatePath = _path;
		}

		/// <returns>The scene file this level was made from (empty for a new scene).</returns>
		const std::filesystem::path& GetScenePath() const
		{
			return scenePath;
		}

	protected:
		void InitLevel() override;
	};
}
