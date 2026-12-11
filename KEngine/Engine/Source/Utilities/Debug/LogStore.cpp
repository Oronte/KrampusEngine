#include "LogStore.h"

using namespace Krampus;

void LogStore::Evict()
{
	const LogEntry& _oldest = entries.front();
	--countByType[_oldest.type];
	--countByCategory[_oldest.category][_oldest.type];
	entries.pop_front();
	++evicted;
}

void LogStore::Add(std::vector<LogEntry>&& _entries)
{
	for (LogEntry& _entry : _entries)
	{
		if (_entry.category >= countByCategory.size()) countByCategory.resize(static_cast<size_t>(_entry.category) + 1, Counts{ });
		++countByType[_entry.type];
		++countByCategory[_entry.category][_entry.type];
		entries.push_back(std::move(_entry));
		if (entries.size() > capacity) Evict();
	}
	_entries.clear();
}

void LogStore::Clear()
{
	cleared += entries.size();
	entries.clear();
	countByType = { };
	for (Counts& _counts : countByCategory) _counts = { };
}

void LogStore::SetCapacity(size_t _capacity)
{
	capacity = std::max<size_t>(_capacity, 1);
	while (entries.size() > capacity) Evict();
}

const LogStore::Counts& LogStore::GetCounts(uint16_t _category) const
{
	static const Counts NONE = { };
	return _category < countByCategory.size() ? countByCategory[_category] : NONE;
}
