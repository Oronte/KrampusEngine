#pragma once
#include "EditorTheme.h"
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace Krampus
{
	struct EditorContext;

	/// <summary>A "New ..." entry of a type: the default name and what writes the default content of the file.</summary>
	struct AssetCreator
	{
		std::string		label;			// "Float Curve"
		std::string		defaultName;	// "NewCurve" (then NewCurve2...)
		std::string		tooltip;
		std::function<bool(const std::filesystem::path& _file, const std::string& _name)>	write;	// _name: the asset name the file gets (ContentPath)
	};

	/// <summary>
	/// What the editor knows of one kind of file of Content: its name, its color and badge, how it opens, how a new one is made.
	/// The Content browser, its filters, the Add menu and the pickers read this table instead of testing extensions.
	/// The engine's types are registered on first use; a plugin adds its own with AssetTypes::Register in EditorPlugin::OnStartup.
	/// </summary>
	struct AssetType
	{
		std::string					id;				// "Texture" (unique)
		std::string					label;			// shown to the user
		std::string					category;		// section of the Add menu and of the filters: Common, Animation, Rendering...
		std::vector<std::string>	extensions;		// lower case, with the dot; empty for the folder type
		EditorTheme::Custom			color		= EditorTheme::Custom::ContentOther;
		std::string					badge;			// short text drawn on the icon when there is no picture ("ANIM")
		std::function<void(EditorContext&, const std::filesystem::path&)>	open;	// empty: Windows opens the file
		std::vector<AssetCreator>	creators;		// empty: cannot be created from the editor (imported files)
		std::string					plugin;			// the plugin that registered it, empty for the engine
	};

	namespace AssetTypes
	{
		/// <summary>Adds a type, or replaces the one with the same id.</summary>
		void Register(AssetType _type);

		/// <returns>Every type, the engine's first, in registration order.</returns>
		const std::vector<AssetType>& All();

		const AssetType* Find(const std::string& _id);

		/// <returns>The type of a file by its extension (a directory: the folder type); nullptr for a file no type claims.</returns>
		const AssetType* Of(const std::filesystem::path& _path);

		/// <returns>The type of a file extension (lower case, with the dot), without reading the disk; nullptr for none.</returns>
		const AssetType* OfExtension(const std::string& _extension);

		const AssetType& Folder();

		/// <returns>The label of the type of a path, "File" for an unknown one.</returns>
		std::string LabelOf(const std::filesystem::path& _path);

		/// <summary>Opens the file in its editor (or with Windows when its type has no editor).</summary>
		void Open(EditorContext& _context, const std::filesystem::path& _file);
	}
}
