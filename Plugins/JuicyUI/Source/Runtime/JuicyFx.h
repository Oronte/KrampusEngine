#pragma once
#include "JuicyCore.h"

namespace Krampus
{
	class ImageWidget;
	class TextWidget;

	/// <summary>Confetti: little squares burst out of the widget when it is clicked (and/or when the game starts).</summary>
	class JuicyBurst : public JuicyBase
	{
		KWIDGETCOMPONENT(JuicyBurst, JuicyBase)

	public:
		KPROPERTY(Bool, onClick) = true;
		KTOOLTIP(onClick, "Burst when the widget is clicked.");
		KPROPERTY(Bool, onStart) = false;
		KTOOLTIP(onStart, "Burst once when the game starts.");
		KPROPERTY(Bool, fromMouse) = true;
		KTOOLTIP(fromMouse, "Burst from the mouse when clicked (off: from the middle of the widget).");
		KPROPERTY(Int, count) = 16;
		KTOOLTIP(count, "How many pieces each burst throws.");
		KPROPERTY(FVector2, speed) = FVector2(250.f, 650.f);
		KTOOLTIP(speed, "Random speed of the pieces, min and max (pixels per second).");
		KPROPERTY(FVector2, size) = FVector2(6.f, 14.f);
		KTOOLTIP(size, "Random size of the pieces, min and max (pixels).");
		KPROPERTY(Float, lifetime) = 0.7f;
		KTOOLTIP(lifetime, "Seconds a piece lives (it shrinks and fades meanwhile).");
		KPROPERTY(Float, gravity) = 900.f;
		KTOOLTIP(gravity, "Pixels per second squared pulling the pieces down (0 = they fly straight).");
		KPROPERTY(Float, drag) = 2.f;
		KTOOLTIP(drag, "How fast the pieces slow down.");
		KPROPERTY(Float, spin) = 720.f;
		KTOOLTIP(spin, "Max degrees per second a piece turns.");
		KPROPERTY(Color, colorA) = Color(255, 220, 80);
		KTOOLTIP(colorA, "Pieces get a random color between colorA and colorB (unless rainbow is on).");
		KPROPERTY(Color, colorB) = Color(255, 120, 60);
		KTOOLTIP(colorB, "Pieces get a random color between colorA and colorB (unless rainbow is on).");
		KPROPERTY(Bool, rainbow) = false;
		KTOOLTIP(rainbow, "Pieces of every color.");
		KPROPERTY_AS(String, sound, Sound) = "";
		KTOOLTIP(sound, "Sound played with each burst (empty = silent).");
		KPROPERTY_RANGE(Float, volume, 0.f, 100.f) = 70.f;
		KTOOLTIP(volume, "Volume of the burst sound (0..100).");

		explicit JuicyBurst(Widget* _owner) : JuicyBase(_owner) { name = NAME_OF(JuicyBurst); }
		void Tick(const Float& _deltaTime) override;
		void Deconstruct() override;

		/// <summary>Throws one burst from _from (HUD coordinates).</summary>
		void Burst(const FVector2& _from);

	private:
		struct Piece
		{
			ImageWidget*	widget;
			FVector2		velocity;
			Float			spin, life, maxLife, size;
			Color			color;
		};
		std::vector<Piece>	pieces;
		Juicy::Pointer		pointer;
		Juicy::OneShot		audio;
		Bool				started = false;
	};

	/// <summary>A drop shadow (a dark copy of the picture or text) behind the widget, following everything it does.</summary>
	class JuicyShadow : public JuicyBase
	{
		KWIDGETCOMPONENT(JuicyShadow, JuicyBase)

	public:
		KPROPERTY(FVector2, offset) = FVector2(6.f, 8.f);
		KTOOLTIP(offset, "Where the shadow is, from the widget (pixels).");
		KPROPERTY(Color, color) = Color(0, 0, 0, 110);
		KTOOLTIP(color, "Color and opacity of the shadow.");
		KPROPERTY(Float, hoverLift) = 1.6f;
		KTOOLTIP(hoverLift, "The shadow goes this many times farther while the mouse is over the widget, like it rises (1 = never).");

		explicit JuicyShadow(Widget* _owner) : JuicyBase(_owner) { name = NAME_OF(JuicyShadow); }
		void Tick(const Float& _deltaTime) override;
		void Deconstruct() override;

	private:
		ImageWidget*	image	= nullptr;	// shadow of the picture (we own it)
		TextWidget*		text	= nullptr;	// shadow of the text (we own it)
		Juicy::Pointer	pointer;
		Juicy::Spring	lift;
		Bool			started	= false;
	};
}
