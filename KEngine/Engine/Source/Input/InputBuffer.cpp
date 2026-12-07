#include "InputBuffer.h"

using namespace Krampus;

void InputBuffer::SetCapacity(const size_t _capacity)
{
	entries.assign(std::max<size_t>(_capacity, 1), Entry{});
	head = count = 0;
}

void InputBuffer::Push(const Entry& _entry)
{
	entries[head] = _entry;
	head = (head + 1) % entries.size();
	count = std::min(count + 1, entries.size());	// full: the oldest was overwritten
}

bool InputBuffer::Consume(const InputActionInstance* _action, const double _now)
{
	for (size_t _age = 0; _age < count; ++_age)
	{
		Entry& _entry = entries[IndexOf(_age)];
		if (_entry.action != _action || !IsUsable(_entry, _now)) continue;
		_entry.consumed = true;
		return true;
	}
	return false;
}

auto InputBuffer::Peek(const InputActionInstance* _action, const double _now) const -> const Entry*
{
	for (size_t _age = 0; _age < count; ++_age)
	{
		const Entry& _entry = entries[IndexOf(_age)];
		if (_entry.action == _action && IsUsable(_entry, _now)) return &_entry;
	}
	return nullptr;
}

void InputBuffer::Clear()
{
	head = count = 0;
}

std::vector<InputBuffer::Entry> InputBuffer::GetEntries(const double _now) const
{
	std::vector<Entry> _usable;
	for (size_t _age = 0; _age < count; ++_age)
		if (IsUsable(entries[IndexOf(_age)], _now)) _usable.push_back(entries[IndexOf(_age)]);
	return _usable;
}
