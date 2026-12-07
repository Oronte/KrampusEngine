#include "Input/XInputBackend.h"
#include "Utilities/Debug/Logger.h"

#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <Xinput.h>

using namespace Krampus;

namespace
{
	using GetStateFn = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);
	using SetStateFn = DWORD(WINAPI*)(DWORD, XINPUT_VIBRATION*);
}

XInputBackend::XInputBackend()
{
	for (const wchar_t* _name : { L"xinput1_4.dll", L"xinput9_1_0.dll" })
		if ((library = LoadLibraryW(_name)) != nullptr) break;
	if (!library)
	{
		LOG_WARNING("Input: no XInput DLL, the Xbox pads go through SFML (shared triggers, no vibration)");
		return;
	}
	getState = reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(library), "XInputGetState"));
	setState = reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(library), "XInputSetState"));
	if (!getState || !setState)
	{
		getState = setState = nullptr;
		FreeLibrary(static_cast<HMODULE>(library));
		library = nullptr;
	}
}

XInputBackend::~XInputBackend()
{
	if (!library) return;
	for (unsigned int _user = 0; _user < UserCount; ++_user) SetVibration(_user, 0.f, 0.f);
	FreeLibrary(static_cast<HMODULE>(library));
}

bool XInputBackend::Read(const unsigned int _user, GamepadMapping::XInputPad& _out, const Float _deltaTime)
{
	if (!getState || _user >= UserCount) return false;
	if (retryIn[_user] > 0.f)
	{
		retryIn[_user] -= _deltaTime;
		return false;
	}

	XINPUT_STATE _state{};
	if (reinterpret_cast<GetStateFn>(getState)(_user, &_state) != ERROR_SUCCESS)
	{
		retryIn[_user] = 1.f;
		return false;
	}
	_out.buttons = _state.Gamepad.wButtons;
	_out.leftTrigger = _state.Gamepad.bLeftTrigger;
	_out.rightTrigger = _state.Gamepad.bRightTrigger;
	_out.thumbLX = _state.Gamepad.sThumbLX;
	_out.thumbLY = _state.Gamepad.sThumbLY;
	_out.thumbRX = _state.Gamepad.sThumbRX;
	_out.thumbRY = _state.Gamepad.sThumbRY;
	return true;
}

void XInputBackend::SetVibration(const unsigned int _user, const Float _low, const Float _high)
{
	if (!setState || _user >= UserCount) return;
	XINPUT_VIBRATION _vibration{};
	_vibration.wLeftMotorSpeed = static_cast<WORD>(std::clamp(_low, 0.f, 1.f) * 65535.f);
	_vibration.wRightMotorSpeed = static_cast<WORD>(std::clamp(_high, 0.f, 1.f) * 65535.f);
	reinterpret_cast<SetStateFn>(setState)(_user, &_vibration);
}
