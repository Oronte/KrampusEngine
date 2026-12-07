#pragma once
#include "Input/InputTypes.h"

namespace Krampus
{
	class InputActionInstance;

	/// <summary>
	/// Remembers for a short time the actions a player did, so the game can use them a bit later: a jump pressed just before
	/// landing, an attack during an animation. Generic: the rules of a genre (coyote time...) stay in the game code.
	///
	/// An action is buffered when its asset has bufferTime > 0 (the event recorded: bufferEvent, Started by default).
	/// The game asks: if (_buffer.Consume(_jump)) Jump(); an entry is used once and expires after its bufferTime.
	/// Bounded ring: past the capacity the oldest entry is dropped. No allocation after SetCapacity.
	/// </summary>
	class InputBuffer
	{
	public:
		struct Entry
		{
			const InputActionInstance*	action		= nullptr;
			InputTriggerEvent			event		= InputTriggerEvent::None;
			InputActionValue			value;
			double						timestamp	= 0.0;	// player time (real seconds)
			Float						lifetime	= 0.f;	// seconds it stays usable
			Bool						consumed	= false;
		};

		InputBuffer() { SetCapacity(32); }

		/// <summary>Most entries kept (clears the buffer).</summary>
		void SetCapacity(const size_t _capacity);
		[[nodiscard]] size_t GetCapacity() const { return entries.size(); }

		/// <summary>Adds an entry (the InputPlayer does it for buffered actions).</summary>
		void Push(const Entry& _entry);

		/// <returns>True, and uses it, if the action has an entry not used nor expired (the oldest one: inputs keep their order).</returns>
		bool Consume(const InputActionInstance* _action, const double _now);
		/// <returns>The oldest usable entry of the action, without using it (nullptr if none).</returns>
		[[nodiscard]] const Entry* Peek(const InputActionInstance* _action, const double _now) const;

		/// <summary>Forgets everything (a level change, a death...).</summary>
		void Clear();

		/// <summary>The usable entries, oldest first, for the debugger.</summary>
		[[nodiscard]] std::vector<Entry> GetEntries(const double _now) const;

	private:
		std::vector<Entry>	entries;	// ring
		size_t				head	= 0;	// next write
		size_t				count	= 0;

		[[nodiscard]] static Bool IsUsable(const Entry& _entry, const double _now) { return !_entry.consumed && _now - _entry.timestamp <= _entry.lifetime; }
		[[nodiscard]] size_t IndexOf(const size_t _age) const { return (head + entries.size() - count + _age) % entries.size(); }	// 0: oldest
	};

}
