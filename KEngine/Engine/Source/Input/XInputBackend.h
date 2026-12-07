#pragma once
#include "Input/GamepadMapping.h"

namespace Krampus
{

	/// <summary>
	/// The Xbox pads through XInput (Windows): separate triggers and vibration, which SFML does not give. The DLL is loaded at
	/// run time (xinput1_4, else xinput9_1_0): without it, IsAvailable is false and SFML reads every pad.
	/// </summary>
	class XInputBackend
	{
	public:
		static constexpr unsigned int UserCount = 4;

		XInputBackend();
		~XInputBackend();
		XInputBackend(const XInputBackend&) = delete;
		XInputBackend& operator=(const XInputBackend&) = delete;

		[[nodiscard]] Bool IsAvailable() const { return getState != nullptr; }

		/// <summary>Reads a user (0 to 3). False when it is not connected. A user found disconnected is asked again only once a
		/// second: XInputGetState on an empty slot is slow.</summary>
		bool Read(unsigned int _user, GamepadMapping::XInputPad& _out, Float _deltaTime);
		/// <summary>Motor speeds in [0, 1]: low frequency (left, heavy) and high frequency (right, light).</summary>
		void SetVibration(unsigned int _user, Float _low, Float _high);

	private:
		void*	library		= nullptr;
		void*	getState	= nullptr;
		void*	setState	= nullptr;
		std::array<Float, UserCount>	retryIn{};
	};

}
