#pragma once
#include <functional>
#include <string>
#include <vector>

// Notifications (EditorNotifications.cpp): short messages in the bottom right corner of the editor (Scene saved, Compile OK...).
// They live in the module: a hot reload clears them, with their actions (which may point into the old module).
namespace Krampus
{
	enum class NotifyType { Info, Success, Warning, Error };

	struct NotifyAction
	{
		std::string				label;
		std::string				tooltip;
		std::function<void()>	run;
	};

	using NotificationId = unsigned int;

	/// <summary>Shows a message for a few seconds (longer with actions; it stays while the mouse is over it).</summary>
	NotificationId Notify(const std::string& _text, const NotifyType& _type = NotifyType::Info, std::vector<NotifyAction> _actions = {});

	/// <summary>A notification that stays until FinishProgress, with a progress bar: _progress from 0 to 1, below 0 when unknown.</summary>
	NotificationId NotifyProgress(const std::string& _text, const float& _progress = -1.f);
	/// <summary>Changes the bar and, if not empty, the text of a progress notification.</summary>
	void SetProgress(const NotificationId& _id, const float& _progress, const std::string& _text = {});
	/// <summary>Turns a progress notification into a normal one, gone after a few seconds.</summary>
	void FinishProgress(const NotificationId& _id, const std::string& _text, const NotifyType& _type = NotifyType::Info, std::vector<NotifyAction> _actions = {});

	/// <summary>Once per frame, after every window (they are drawn over them).</summary>
	void DrawNotifications();
}
