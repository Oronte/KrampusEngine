#include "AssetWatcher.h"
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <vector>

using namespace Krampus;

bool AssetWatcher::Start(const std::filesystem::path& _folder)
{
	Stop();
	stopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	if (!stopEvent) return false;
	thread = std::thread(&AssetWatcher::Run, this, _folder);
	return true;
}

void AssetWatcher::Stop()
{
	if (stopEvent) SetEvent(static_cast<HANDLE>(stopEvent));
	if (thread.joinable()) thread.join();
	if (stopEvent) CloseHandle(static_cast<HANDLE>(stopEvent));
	stopEvent = nullptr;
}

bool AssetWatcher::Poll(std::set<std::filesystem::path>& _paths, bool& _overflow, const std::chrono::milliseconds _quiet)
{
	std::scoped_lock _lock(mutex);
	if ((changed.empty() && !overflow) || std::chrono::steady_clock::now() - last < _quiet) return false;
	_paths = std::move(changed);
	changed.clear();
	_overflow = overflow;
	overflow = false;
	return true;
}

void AssetWatcher::Run(const std::filesystem::path _folder)
{
	const HANDLE _directory = CreateFileW(_folder.c_str(), FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
		nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, nullptr);
	if (_directory == INVALID_HANDLE_VALUE) return;
	OVERLAPPED _overlapped = { };
	_overlapped.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	std::vector<DWORD> _buffer(16 * 1024);	// 64 KB (the most a network share accepts), DWORD aligned as Windows wants

	const DWORD _filter = FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME | FILE_NOTIFY_CHANGE_SIZE | FILE_NOTIFY_CHANGE_LAST_WRITE;
	while (true)
	{
		ResetEvent(_overlapped.hEvent);
		if (!ReadDirectoryChangesW(_directory, _buffer.data(), static_cast<DWORD>(_buffer.size() * sizeof(DWORD)), TRUE, _filter, nullptr, &_overlapped, nullptr)) break;

		const HANDLE _wait[2] = { static_cast<HANDLE>(stopEvent), _overlapped.hEvent };
		if (WaitForMultipleObjects(2, _wait, FALSE, INFINITE) != WAIT_OBJECT_0 + 1)
		{
			CancelIoEx(_directory, &_overlapped);
			DWORD _ignored = 0;
			GetOverlappedResult(_directory, &_overlapped, &_ignored, TRUE);	// the buffer must not be written once the thread is gone
			break;
		}
		DWORD _bytes = 0;
		const bool _ok = GetOverlappedResult(_directory, &_overlapped, &_bytes, FALSE);

		std::scoped_lock _lock(mutex);
		last = std::chrono::steady_clock::now();
		if (!_ok || _bytes == 0) { overflow = true; continue; }	// the buffer was too small: changes are lost
		for (std::size_t _offset = 0; ; )
		{
			const auto* _info = reinterpret_cast<const FILE_NOTIFY_INFORMATION*>(reinterpret_cast<const std::byte*>(_buffer.data()) + _offset);
			changed.insert(_folder / std::wstring(_info->FileName, _info->FileNameLength / sizeof(WCHAR)));
			if (_info->NextEntryOffset == 0) break;
			_offset += _info->NextEntryOffset;
		}
	}
	CloseHandle(_overlapped.hEvent);
	CloseHandle(_directory);
}
