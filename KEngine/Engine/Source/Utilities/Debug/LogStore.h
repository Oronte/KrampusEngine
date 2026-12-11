#pragma once
#include "Logger.h"

namespace Krampus
{
	/// <summary>
	/// The log entries a reader keeps (the editor Console), at most a given number: the oldest go first. Counts per level and per
	/// category follow every add and eviction, so a reader never walks the whole buffer to show them. Not thread-safe: one owner
	/// fills it from Logger::DrainEntries.
	/// Positions are absolute: the first entry ever added is 0, and a position stays the same entry until it is evicted.
	/// </summary>
	class LogStore
	{
	public:
		using Counts = std::array<uint64_t, VERBOSITY_COUNT>;

	private:
		std::deque<LogEntry>	entries;
		size_t					capacity		= 50000;
		uint64_t				evicted			= 0;		// entries dropped since the start (or the last Clear): the position of entries[0]
		uint64_t				cleared			= 0;		// entries removed by Clear
		Counts					countByType		= { };
		std::vector<Counts>		countByCategory;			// index: LogEntry::category

		void Evict();

	public:
		/// <summary>Takes the entries (oldest first), dropping the oldest ones past the capacity.</summary>
		void Add(std::vector<LogEntry>&& _entries);
		/// <summary>Removes every entry. Positions keep growing: an old position is never reused.</summary>
		void Clear();
		void SetCapacity(size_t _capacity);

		[[nodiscard]] size_t GetCapacity() const { return capacity; }
		[[nodiscard]] size_t Size() const { return entries.size(); }
		/// <summary>The position of the oldest entry kept; FirstPosition() + Size() is the position the next one gets.</summary>
		[[nodiscard]] uint64_t FirstPosition() const { return evicted + cleared; }
		[[nodiscard]] uint64_t EndPosition() const { return FirstPosition() + entries.size(); }
		[[nodiscard]] bool Contains(uint64_t _position) const { return _position >= FirstPosition() && _position < EndPosition(); }
		/// <summary>_position must be Contains.</summary>
		[[nodiscard]] const LogEntry& At(uint64_t _position) const { return entries[static_cast<size_t>(_position - FirstPosition())]; }
		/// <summary>Entries dropped because the buffer was full (not those removed by Clear).</summary>
		[[nodiscard]] uint64_t GetEvicted() const { return evicted; }

		[[nodiscard]] const Counts& GetCounts() const { return countByType; }
		/// <returns>The counts of a category index, zeros when it has no entry.</returns>
		[[nodiscard]] const Counts& GetCounts(uint16_t _category) const;
		/// <summary>One entry per category index seen so far (a category that had entries may count zeros now).</summary>
		[[nodiscard]] size_t CategorySlots() const { return countByCategory.size(); }
	};
}
