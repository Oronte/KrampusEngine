#pragma once
#include "JuicyCore.h"

namespace Krampus
{
	class LabelWidgetComponent;

	/// <summary>The text of the widget's label types itself letter by letter; it starts again each time the game changes the text.</summary>
	class JuicyTypewriter : public JuicyBase
	{
		KWIDGETCOMPONENT(JuicyTypewriter, JuicyBase)

	public:
		KPROPERTY(Float, lettersPerSecond) = 30.f;
		KTOOLTIP(lettersPerSecond, "How fast the letters appear.");
		KPROPERTY(Float, delay) = 0.f;
		KTOOLTIP(delay, "Seconds before the first letter.");
		KPROPERTY(Float, punctuationPause) = 0.25f;
		KTOOLTIP(punctuationPause, "Extra seconds after . ! ? , : ; (0 = none).");
		KPROPERTY(Float, letterPop) = 0.06f;
		KTOOLTIP(letterPop, "The text bumps by this much on each letter (0 = none).");
		KPROPERTY(Bool, cursor) = true;
		KTOOLTIP(cursor, "Show a blinking _ at the end while typing.");
		KPROPERTY_AS(String, sound, Sound) = "";
		KTOOLTIP(sound, "Blip played on the letters (empty = silent).");
		KPROPERTY(Int, soundEvery) = 2;
		KTOOLTIP(soundEvery, "Play the blip every N letters (1 = each letter).");
		KPROPERTY_RANGE(Float, volume, 0.f, 100.f) = 50.f;
		KTOOLTIP(volume, "Volume of the blip (0..100).");
		KPROPERTY_RANGE(Float, pitchVariation, 0.f, 0.5f) = 0.15f;
		KTOOLTIP(pitchVariation, "Random pitch change of each blip, like a voice.");

		explicit JuicyTypewriter(Widget* _owner) : JuicyBase(_owner) { name = NAME_OF(JuicyTypewriter); }
		void Tick(const Float& _deltaTime) override;

	private:
		Juicy::OneShot	audio;
		Juicy::Spring	bump;
		String			full, shown;
		size_t			bytes		= 0;	// how much of full is shown (whole UTF-8 characters)
		Int				letters		= 0;
		Float			wait		= 0.f;
		Float			time		= 0.f;
		Bool			started		= false;
		Bool			warned		= false;
	};

	/// <summary>
	/// A number in the widget's label rolls to its new value each time the game changes it ("Score: 120" -> "Score: 450"),
	/// with a punch and a flash (one color going up, another going down). The text around the number stays.
	/// </summary>
	class JuicyCounter : public JuicyBase
	{
		KWIDGETCOMPONENT(JuicyCounter, JuicyBase)

	public:
		KPROPERTY(Float, duration) = 0.6f;
		KTOOLTIP(duration, "Seconds the number takes to roll to its new value.");
		KPROPERTY(Bool, countFromZero) = true;
		KTOOLTIP(countFromZero, "At the start, roll from 0 to the first value.");
		KPROPERTY(Float, punch) = 0.3f;
		KTOOLTIP(punch, "How much the text bumps when the value changes (0 = none).");
		KPROPERTY(Color, upColor) = Color(120, 255, 120);
		KTOOLTIP(upColor, "Flash color when the value goes up.");
		KPROPERTY(Color, downColor) = Color(255, 90, 90);
		KTOOLTIP(downColor, "Flash color when the value goes down.");
		KPROPERTY_RANGE(Float, flash, 0.f, 1.f) = 0.8f;
		KTOOLTIP(flash, "How strong the flash is (0 = none).");
		KPROPERTY(Bool, thousandsSeparator) = false;
		KTOOLTIP(thousandsSeparator, "Write 12 500 instead of 12500.");
		KPROPERTY_AS(String, sound, Sound) = "";
		KTOOLTIP(sound, "Tick sound played while the number rolls (empty = silent).");
		KPROPERTY_RANGE(Float, volume, 0.f, 100.f) = 40.f;
		KTOOLTIP(volume, "Volume of the tick (0..100).");

		explicit JuicyCounter(Widget* _owner) : JuicyBase(_owner) { name = NAME_OF(JuicyCounter); }
		void Tick(const Float& _deltaTime) override;

		/// <summary>The number in _text ("Score: -12.5 pts" -> -12.5), with what is before and after it. False when there is none.</summary>
		static Bool Parse(const String& _text, String& _before, double& _value, Int& _decimals, String& _after);
		/// <summary>_value written with _decimals digits after the point (and spaces between thousands).</summary>
		static String Format(const double& _value, const Int& _decimals, const Bool& _thousands);

	private:
		Juicy::OneShot	audio;
		Juicy::Spring	bump;
		String			before, after, shown;
		double			from = 0.0, to = 0.0, value = 0.0;
		Int				decimals	= 0;
		Float			time		= 0.f;
		Float			flashLeft	= 0.f;
		Float			tickWait	= 0.f;
		Color			flashColor;
		Bool			started		= false;
		Bool			hasNumber	= false;
	};
}
