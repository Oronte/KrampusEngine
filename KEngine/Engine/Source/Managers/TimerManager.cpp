#include "TimerManager.h"

using namespace Krampus;

Krampus::TimerManager::TimerManager(Engine* _engine)
    : KrampusObject(_engine) { }

Krampus::TimerManager::~TimerManager()
{
	timers.clear();
}

String Krampus::TimerManager::GetCurrentRealTime()
{
	const time_t& _now = std::time(nullptr);

	std::tm _ltm;

#ifdef _MSC_VER
	localtime_s(&_ltm, &_now);
#else
	localtime_r(&_now, &_ltm);
#endif

	const std::string& _date = TwoDigitsTime(_ltm.tm_mday) + "/" + TwoDigitsTime(1 + _ltm.tm_mon) + "/" + TwoDigitsTime(1900 + _ltm.tm_year);
	const std::string& _time = TwoDigitsTime(_ltm.tm_hour) + ":" + TwoDigitsTime(_ltm.tm_min) + ":" + TwoDigitsTime(_ltm.tm_sec);

	return _date + " " + _time;
}

Timer* Krampus::TimerManager::CreateTimer(const std::function<void()> _callback, const Float& _duration, const Bool& _isLoop, const Bool& _startRunning)
{
    return timers.emplace_back(
        std::make_unique<Timer>(_callback, _duration, _isLoop, _startRunning)
    ).get();
}

void Krampus::TimerManager::DestroyTimer(Timer* _toDelete)
{
	// Only marked: UpdateTimers removes it. Erasing here would delete a timer that may be running its own callback right now.
	for (const std::unique_ptr<Timer>& _timer : timers)
		if (_timer.get() == _toDelete)
			_timer->Stop();
}

Float Krampus::TimerManager::Update()
{
	float _currentTime = GetTime(clock.getElapsedTime());

    // First frame initialization
    if (lastTimeStamp < 0.0f)
    {
        lastTimeStamp = _currentTime;
        lastFrameDuration = 0.0f;
    }
    else
    {
        lastFrameDuration = _currentTime - lastTimeStamp;
        if (lastFrameDuration < 0.0f)
            lastFrameDuration = 0.0f;
    }


    if (maxFrameRate > 0)
    {
        float _targetFrameTime = 1.0f / static_cast<float>(maxFrameRate);

        if (lastFrameDuration > 0.0f && lastFrameDuration < _targetFrameTime)
        {
            float _sleepTime = _targetFrameTime - lastFrameDuration;
            sf::sleep(sf::seconds(_sleepTime));

            // Recalculate correct timing after sleep
            float _newTime = GetTime(clock.getElapsedTime());
            lastFrameDuration = _newTime - lastTimeStamp;
            if (lastFrameDuration < 0.0f) lastFrameDuration = 0.0f;

            _currentTime = _newTime;
        }
    }


    lastTimeStamp = _currentTime;
    elapsedTime = lastFrameDuration;
    // A long frame (a breakpoint, the window dragged, a load) slows the game down for a moment instead of making it jump: the
    // physics, the timers and the movements never get a huge step.
    const float _frame = lastFrameDuration > MaxDeltaTime ? MaxDeltaTime : static_cast<float>(lastFrameDuration);
    deltaTime = _frame * timeScale;
    framesCount++;


    if (lastFrameDuration > 0.0f)
    {
        fps = 1.0f / lastFrameDuration;
        constexpr float _smoothingFactor = 0.1f;
        smoothedFPS = (1.0f - _smoothingFactor) * smoothedFPS + _smoothingFactor * fps;
    }

    if (!GetWorld()->IsGamePaused()) UpdateTimers();

    return deltaTime;
}

void Krampus::TimerManager::UpdateTimers()
{
    const size_t _count = timers.size();

    for (size_t _i = 0; _i < _count; ++_i)
    {
        if (!timers[_i] || timers[_i]->IsToDelete()) continue;
        timers[_i]->Update(deltaTime);
    }

    timers.erase(
        std::remove_if(timers.begin(), timers.end(),
            [](const std::unique_ptr<Timer>& _timer)
            {
                return !_timer || _timer->IsToDelete();
            }),
        timers.end());
}

void Krampus::TimerManager::Pause()
{
	onPauseTimer.Broadcast();

	for (const std::unique_ptr<Timer>& _timer : timers) _timer->Pause();
}

void Krampus::TimerManager::Resume()
{
	onResumeTimer.Broadcast();

	for (const std::unique_ptr<Timer>& _timer : timers) _timer->Resume();
}

void Krampus::TimerManager::Stop()
{
	onStopTimer.Broadcast();

	for (const std::unique_ptr<Timer>& _timer : timers) _timer->Stop();
}