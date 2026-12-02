#pragma once
#include "JuicyCore.h"

namespace Krampus
{
	/// <summary>Mouse over the widget: it grows with a spring, tints, wobbles, plays a sound.</summary>
	class JuicyHover : public JuicyBase
	{
		KWIDGETCOMPONENT(JuicyHover, JuicyBase)

	public:
		KPROPERTY(Float, scale) = 1.12f;
		KTOOLTIP(scale, "Size multiplier while the mouse is over the widget (1 = no change).");
		KPROPERTY(Color, tint) = Color(255, 240, 200);
		KTOOLTIP(tint, "Color multiplied on the widget while hovered (white = no change).");
		KPROPERTY(Float, wobble) = 4.f;
		KTOOLTIP(wobble, "Degrees the widget sways left and right while hovered (0 = none).");
		KPROPERTY(Float, wobbleSpeed) = 9.f;
		KTOOLTIP(wobbleSpeed, "How fast the hover wobble sways.");
		KPROPERTY(FVector2, lift) = FVector2(0.f, -4.f);
		KTOOLTIP(lift, "Pixels the widget moves while hovered (negative y = up).");
		KPROPERTY_RANGE(Float, bounciness, 0.f, 1.f) = 0.5f;
		KTOOLTIP(bounciness, "0 = smooth, 1 = very springy (overshoots and wiggles before settling).");
		KPROPERTY_AS(String, sound, Sound) = "";
		KTOOLTIP(sound, "Sound played when the mouse enters the widget (empty = silent).");
		KPROPERTY_RANGE(Float, volume, 0.f, 100.f) = 60.f;
		KTOOLTIP(volume, "Volume of the hover sound (0..100).");

		explicit JuicyHover(Widget* _owner) : JuicyBase(_owner) { name = NAME_OF(JuicyHover); }
		void Tick(const Float& _deltaTime) override;

	private:
		Juicy::Pointer	pointer;
		Juicy::Spring	spring;
		Juicy::OneShot	audio;
		Float			time = 0.f;
	};

	/// <summary>Clicking the widget: it squashes while held, pops back with a stretch, flashes, kicks, plays a sound.</summary>
	class JuicyClick : public JuicyBase
	{
		KWIDGETCOMPONENT(JuicyClick, JuicyBase)

	public:
		KPROPERTY(FVector2, squash) = FVector2(1.12f, 0.85f);
		KTOOLTIP(squash, "Scale while the button is held down (x wide, y flat = squash).");
		KPROPERTY(Float, punch) = 0.25f;
		KTOOLTIP(punch, "Strength of the stretch bounce on release (0 = none).");
		KPROPERTY(Float, kick) = 6.f;
		KTOOLTIP(kick, "Random rotation kick in degrees on release (0 = none).");
		KPROPERTY(Color, flashColor) = Color::White();
		KTOOLTIP(flashColor, "Color the widget flashes to when clicked.");
		KPROPERTY_RANGE(Float, flash, 0.f, 1.f) = 0.7f;
		KTOOLTIP(flash, "How strong the click flash is (0 = no flash).");
		KPROPERTY(Float, flashTime) = 0.15f;
		KTOOLTIP(flashTime, "Seconds the flash takes to fade.");
		KPROPERTY_AS(String, sound, Sound) = "";
		KTOOLTIP(sound, "Sound played on press (empty = silent).");
		KPROPERTY_RANGE(Float, volume, 0.f, 100.f) = 80.f;
		KTOOLTIP(volume, "Volume of the click sound (0..100).");
		KPROPERTY_RANGE(Float, pitchVariation, 0.f, 0.5f) = 0.1f;
		KTOOLTIP(pitchVariation, "Random pitch change of the sound, so repeated clicks do not sound the same.");

		explicit JuicyClick(Widget* _owner) : JuicyBase(_owner) { name = NAME_OF(JuicyClick); springX.value = springY.value = 1.f; }
		void Tick(const Float& _deltaTime) override;

	private:
		Juicy::Pointer	pointer;
		Juicy::Spring	springX, springY, springRotation;
		Juicy::OneShot	audio;
		Float			flashLeft = 0.f;
	};

	/// <summary>The widget enters the screen when the game starts (or when the component is added): pop, slide, fade, spin, drop.</summary>
	class JuicyAppear : public JuicyBase
	{
		KWIDGETCOMPONENT(JuicyAppear, JuicyBase)

	public:
		JUICY_ENUM(style, "Pop", "Slide from left", "Slide from right", "Slide from top", "Slide from bottom", "Fade", "Spin", "Drop") = 0;
		KTOOLTIP(style, "How the widget arrives.");
		JUICY_ENUM(ease, "Smooth", "Back", "Elastic", "Bounce", "Linear") = 1;
		KTOOLTIP(ease, "Shape of the motion: Back overshoots a little, Elastic wiggles, Bounce lands like a ball.");
		KPROPERTY(Float, duration) = 0.5f;
		KTOOLTIP(duration, "Seconds the entrance takes.");
		KPROPERTY(Float, delay) = 0.f;
		KTOOLTIP(delay, "Seconds to wait before it starts (give each menu button a bit more to make them arrive one after the other).");
		KPROPERTY(Float, distance) = 400.f;
		KTOOLTIP(distance, "Pixels it travels for the slides and the drop.");
		KPROPERTY(Bool, fade) = true;
		KTOOLTIP(fade, "Also fade in from transparent.");
		KPROPERTY_AS(String, sound, Sound) = "";
		KTOOLTIP(sound, "Sound played when the entrance starts (empty = silent).");
		KPROPERTY_RANGE(Float, volume, 0.f, 100.f) = 60.f;
		KTOOLTIP(volume, "Volume of the entrance sound (0..100).");

		explicit JuicyAppear(Widget* _owner) : JuicyBase(_owner) { name = NAME_OF(JuicyAppear); }
		void Tick(const Float& _deltaTime) override;

	private:
		Juicy::OneShot	audio;
		Float			time	= 0.f;
		Bool			done	= false;
	};

	/// <summary>Always-on life: floats, breathes, sways or spins, blinks.</summary>
	class JuicyIdle : public JuicyBase
	{
		KWIDGETCOMPONENT(JuicyIdle, JuicyBase)

	public:
		KPROPERTY(FVector2, bob) = FVector2(0.f, 6.f);
		KTOOLTIP(bob, "Pixels it floats back and forth on x and y (0 = still).");
		KPROPERTY(Float, bobSpeed) = 2.f;
		KTOOLTIP(bobSpeed, "How fast it floats.");
		KPROPERTY(Float, pulse) = 0.04f;
		KTOOLTIP(pulse, "How much it breathes: 0.05 = grows and shrinks by 5%.");
		KPROPERTY(Float, pulseSpeed) = 3.f;
		KTOOLTIP(pulseSpeed, "How fast it breathes.");
		KPROPERTY(Float, sway) = 0.f;
		KTOOLTIP(sway, "Degrees it rocks left and right (0 = none).");
		KPROPERTY(Float, swaySpeed) = 2.f;
		KTOOLTIP(swaySpeed, "How fast it rocks.");
		KPROPERTY(Float, spin) = 0.f;
		KTOOLTIP(spin, "Degrees per second it turns forever (0 = none).");
		KPROPERTY_RANGE(Float, blink, 0.f, 1.f) = 0.f;
		KTOOLTIP(blink, "How much it fades in and out (0 = never, 1 = fully invisible at the low point).");
		KPROPERTY(Float, blinkSpeed) = 4.f;
		KTOOLTIP(blinkSpeed, "How fast it blinks.");
		KPROPERTY(Bool, randomStart) = true;
		KTOOLTIP(randomStart, "Start at a random point of the cycle, so several widgets do not move in sync.");

		explicit JuicyIdle(Widget* _owner) : JuicyBase(_owner) { name = NAME_OF(JuicyIdle); }
		void Tick(const Float& _deltaTime) override;

	private:
		Float	time	= -1.f;
	};

	/// <summary>Animated colors: rainbow, two-color gradient, or a pulse toward a color.</summary>
	class JuicyColor : public JuicyBase
	{
		KWIDGETCOMPONENT(JuicyColor, JuicyBase)

	public:
		JUICY_ENUM(mode, "Rainbow", "Gradient", "Pulse") = 0;
		KTOOLTIP(mode, "Rainbow: cycles every hue. Gradient: goes from colorA to colorB and back. Pulse: glows toward colorB.");
		KPROPERTY(Color, colorA) = Color(255, 200, 80);
		KTOOLTIP(colorA, "First color of the gradient.");
		KPROPERTY(Color, colorB) = Color(255, 80, 160);
		KTOOLTIP(colorB, "Second color of the gradient, or the glow color of Pulse.");
		KPROPERTY(Float, speed) = 0.5f;
		KTOOLTIP(speed, "Cycles per second.");
		KPROPERTY_RANGE(Float, strength, 0.f, 1.f) = 1.f;
		KTOOLTIP(strength, "How much of the effect is mixed over the widget's own color (0 = none).");

		explicit JuicyColor(Widget* _owner) : JuicyBase(_owner) { name = NAME_OF(JuicyColor); }
		void Tick(const Float& _deltaTime) override;

	private:
		Float	time	= 0.f;
	};
}
