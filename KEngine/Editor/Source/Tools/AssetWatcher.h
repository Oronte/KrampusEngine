#pragma once
#include <chrono>
#include <filesystem>
#include <mutex>
#include <set>
#include <thread>

namespace Krampus
{
	/// <summary>
	/// Watches a folder and everything under it (ReadDirectoryChangesW on its own thread) and hands the changed paths to the main thread
	/// once they have been quiet for a moment (a copy of many files arrives as one batch). Stop() must be called before the module
	/// is unloaded (EditorLayer::OnDetach): a thread cannot be joined from a static destructor (loader lock).
	/// </summary>
	class AssetWatcher
	{
	public:
		~AssetWatcher() { Stop(); }

		bool Start(const std::filesystem::path& _folder);
		void Stop();
		[[nodiscard]] bool IsRunning() const { return thread.joinable(); }

		/// <summary>Main thread: the paths changed (added, removed, renamed: old and new, modified) once quiet for _quiet.</summary>
		/// <param name="_overflow">true when Windows lost changes (too many at once): the whole folder must be read again.</param>
		/// <returns>false when there is nothing (yet).</returns>
		bool Poll(std::set<std::filesystem::path>& _paths, bool& _overflow, std::chrono::milliseconds _quiet = std::chrono::milliseconds(200));

	private:
		void Run(std::filesystem::path _folder);

		std::thread									thread;
		void*										stopEvent	= nullptr;	// a Windows event: wakes the thread to end it
		std::mutex									mutex;
		std::set<std::filesystem::path>				changed;
		bool										overflow	= false;
		std::chrono::steady_clock::time_point		last;
	};
}
