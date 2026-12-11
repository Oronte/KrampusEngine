#pragma once
#include "EditorContext.h"
#include <functional>
#include <string>

namespace Krampus { class IGameObject; }

// Tools of the Inspector for some classes: drawn under the properties of a component (or an actor, a widget) of that class, when one
// object is selected and nothing is searched. The engine's are registered by the Inspector (InspectorComponentTools.cpp); a plugin
// editor module may add its own with Register.
namespace Krampus::InspectorTools
{
	using Accepts = std::function<bool(IGameObject&)>;
	using Draw = std::function<void(EditorContext&, IGameObject&)>;

	/// <summary>Adds a tool: _draw runs for each object _accepts takes. A second Register with the same _id replaces the first.</summary>
	void Register(const std::string& _id, Accepts _accepts, Draw _draw);

	/// <summary>A tool for the objects of class T (or derived from it).</summary>
	template <typename T>
	void Register(const std::string& _id, std::function<void(EditorContext&, T&)> _draw)
	{
		Register(_id, [](IGameObject& _object) { return dynamic_cast<T*>(&_object) != nullptr; },
			[_draw](EditorContext& _context, IGameObject& _object) { _draw(_context, *dynamic_cast<T*>(&_object)); });
	}

	/// <returns>True when some tool takes _object (to say "select one actor" in a multi-selection).</returns>
	bool HasTools(IGameObject& _object);

	/// <summary>Draws every tool that takes _object.</summary>
	void DrawFor(EditorContext& _context, IGameObject& _object);
}
