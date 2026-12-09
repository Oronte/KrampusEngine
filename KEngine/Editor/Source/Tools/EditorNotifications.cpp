#include "EditorNotifications.h"
#include "EditorTheme.h"
#include "EditorWidgets.h"
#include <imgui.h>
#include <algorithm>
#include <limits>

using namespace Krampus;

namespace
{
	constexpr double	SECONDS				= 3.5;
	constexpr double	SECONDS_WITH_ACTION	= 8.0;	// time to read it and reach a button
	constexpr size_t	MAX_SHOWN			= 5;

	struct Notification
	{
		NotificationId				id			= 0;
		std::string					text;
		NotifyType					type		= NotifyType::Info;
		double						start		= 0.0;
		bool						running		= false;	// a progress notification not finished yet: it does not expire
		float						progress	= -1.f;
		std::vector<NotifyAction>	actions;
	};

	struct NotificationState
	{
		std::vector<Notification>	shown;		// oldest first
		NotificationId				nextId		= 1;
	} state;

	Notification* Find(const NotificationId& _id)
	{
		const auto _it = std::find_if(state.shown.begin(), state.shown.end(), [&_id](const Notification& _n) { return _n.id == _id; });
		return _it == state.shown.end() ? nullptr : &*_it;
	}

	double Lifetime(const Notification& _notification)
	{
		if (_notification.running) return std::numeric_limits<double>::infinity();
		return _notification.actions.empty() ? SECONDS : SECONDS_WITH_ACTION;
	}

	NotificationId Add(Notification _notification)
	{
		_notification.id = state.nextId++;
		_notification.start = ImGui::GetTime();
		state.shown.push_back(std::move(_notification));
		// too many: the oldest finished one goes (a running build stays)
		if (state.shown.size() > MAX_SHOWN)
		{
			const auto _old = std::find_if(state.shown.begin(), state.shown.end(), [](const Notification& _n) { return !_n.running; });
			if (_old != state.shown.end()) state.shown.erase(_old);
		}
		return state.shown.back().id;
	}

}

NotificationId Krampus::Notify(const std::string& _text, const NotifyType& _type, std::vector<NotifyAction> _actions)
{
	return Add({ .text = _text, .type = _type, .actions = std::move(_actions) });
}

NotificationId Krampus::NotifyProgress(const std::string& _text, const float& _progress)
{
	return Add({ .text = _text, .running = true, .progress = _progress });
}

void Krampus::SetProgress(const NotificationId& _id, const float& _progress, const std::string& _text)
{
	Notification* _notification = Find(_id);
	if (_notification == nullptr) return;
	_notification->progress = _progress;
	if (!_text.empty()) _notification->text = _text;
}

void Krampus::FinishProgress(const NotificationId& _id, const std::string& _text, const NotifyType& _type, std::vector<NotifyAction> _actions)
{
	Notification* _notification = Find(_id);
	if (_notification == nullptr)	// gone (or never shown): the result is still worth a message
	{
		Notify(_text, _type, std::move(_actions));
		return;
	}
	_notification->text = _text;
	_notification->type = _type;
	_notification->actions = std::move(_actions);
	_notification->running = false;
	_notification->start = ImGui::GetTime() - EditorUI::MotionSeconds(0.18f);	// already faded in: its time starts now
}

void Krampus::DrawNotifications()
{
	const double _now = ImGui::GetTime();
	std::erase_if(state.shown, [_now](const Notification& _n) { return _now - _n.start > Lifetime(_n); });

	const ImGuiViewport* _viewport = ImGui::GetMainViewport();
	const float _margin = 12.f;
	float _bottom = _viewport->WorkPos.y + _viewport->WorkSize.y - _margin;
	const ImGuiWindowFlags _baseFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoFocusOnAppearing
		| ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking;

	std::function<void()> _clicked;	// run after the loop: an action may add a notification
	bool _done = false;
	for (auto _it = state.shown.rbegin(); _it != state.shown.rend(); ++_it)	// newest at the bottom
	{
		const double _age = _now - _it->start;
		const double _left = Lifetime(*_it) - _age;
		// time-based (not Fade) because a notification's age is known: in 0.18 s, out 0.13 s, both scaled by the animation speed
		const double _in = EditorUI::MotionSeconds(0.18f), _out = EditorUI::MotionSeconds(0.13f);
		const double _alphaIn = _in > 0.0 ? _age / _in : 1.0;
		const double _alphaOut = _out > 0.0 ? _left / _out : 1.0;
		const float _alpha = static_cast<float>(std::clamp(std::min(_alphaIn, _alphaOut), 0.0, 1.0));
		const float _slide = 8.f * (1.f - _alpha) * EditorUI::MotionScale();

		// without buttons, clicks go through to the windows below
		const ImGuiWindowFlags _flags = _baseFlags | (_it->actions.empty() ? ImGuiWindowFlags_NoInputs : ImGuiWindowFlags_None);
		ImGui::SetNextWindowPos(ImVec2(_viewport->WorkPos.x + _viewport->WorkSize.x - _margin + _slide, _bottom), ImGuiCond_Always, ImVec2(1.f, 1.f));
		ImGui::SetNextWindowViewport(_viewport->ID);
		ImGui::PushStyleVar(ImGuiStyleVar_Alpha, _alpha);
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.f, 8.f));
		const std::string _name = "##notification" + std::to_string(_it->id);
		if (ImGui::Begin(_name.c_str(), nullptr, _flags))
		{
			if (_it->running)
			{
				EditorUI::Spinner();
				ImGui::SameLine(0.f, 6.f);
				ImGui::TextUnformatted(_it->text.c_str());
			}
			else EditorUI::Status(_it->type, "%s", _it->text.c_str());

			if (_it->running)
			{
				// below 0 ImGui draws a moving bar; a constant one stands still (Reduced Motion)
				const float _fraction = _it->progress >= 0.f ? _it->progress
					: (EditorUI::MotionScale() > 0.f ? -static_cast<float>(_now) : -1.f);
				ImGui::ProgressBar(_fraction, ImVec2(240.f, 4.f), "");
			}

			for (size_t _i = 0; _i < _it->actions.size(); ++_i)
			{
				if (_i > 0) ImGui::SameLine();
				ImGui::PushID(static_cast<int>(_i));
				if (ImGui::SmallButton(_it->actions[_i].label.c_str()))
				{
					_clicked = _it->actions[_i].run;
					_it->start = _now - Lifetime(*_it);	// done: it goes away
					_done = true;
				}
				EditorUI::Tooltip(_it->actions[_i].tooltip.c_str());
				ImGui::PopID();
			}

			// it stays (fully shown) while the mouse is over its buttons
			if (!_done && !_it->actions.empty() && ImGui::IsWindowHovered() && _left < 1.0)
				_it->start = _now - (Lifetime(*_it) - 1.0);
			_bottom -= ImGui::GetWindowHeight() + 6.f;
		}
		ImGui::End();
		ImGui::PopStyleVar(2);
	}

	if (_clicked) _clicked();
}
