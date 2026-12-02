#pragma once
#include "Reflection/Reflection.h"
#include "UI/Widgets/Widget.h"
#include "UI/Widgets/WidgetComponents/WidgetComponent.h"
#include "Audio/Sound.h"
#include "Utilities/System/Event.h"

// JuicyUI: small widget components that add game feel. Each one only describes an offset (a "layer": move, scale, rotation,
// tint, flash, alpha) and JuicyCore adds the layers of every Juicy component of a widget on top of its own transform and colors,
// so they combine without fighting, and a game that moves the widget itself still works (the new place becomes the base).

// An Int property shown as a combo in the Inspector: JUICY_ENUM(style, "Pop", "Fade") = 0;
#define JUICY_ENUM(Name, ...) \
private: \
	static void _KDeclare_##Name(::Krampus::ClassInfo& _info) \
	{ \
		_info.AddProperty<ThisClass, Int>(#Name, &ThisClass::Name, 0.f, 0.f, false); \
		_info.SetLastPropertyType(::Krampus::PropertyType::Enum, { __VA_ARGS__ }); \
	} \
	static inline ::Krampus::PropertyRegistrar _KPropertyRegistrar_##Name{ KClassName, &_KDeclare_##Name }; \
public: \
	Int Name

namespace Krampus::Juicy
{
	/// <summary>What one component adds to its widget this frame.</summary>
	struct Layer
	{
		FVector2	offset		= FVector2(0.f, 0.f);	// pixels, added to the position
		FVector2	scale		= FVector2(1.f, 1.f);	// multiplies the scale
		Float		rotation	= 0.f;					// degrees, added
		Color		tint		= Color::White();		// multiplies the colors
		Color		flashColor	= Color::White();
		Float		flash		= 0.f;					// 0..1: how much the colors go toward flashColor (the strongest layer wins)
		Float		alpha		= 1.f;					// multiplies the opacity
	};

	/// <summary>Sets the layer of _key on _widget and applies every layer of the widget at once.</summary>
	void SetLayer(Widget* _widget, const void* _key, const Layer& _layer);
	/// <summary>Removes the layer of _key. _restore: put the widget back as it was (false when the widget is being deleted).</summary>
	void RemoveLayer(Widget* _widget, const void* _key, const Bool& _restore);

	/// <summary>Damped spring: the juicy way to reach a value (overshoots then settles).</summary>
	struct Spring
	{
		Float value		= 0.f;
		Float velocity	= 0.f;
		Float Update(const Float& _target, const Float& _stiffness, const Float& _damping, Float _deltaTime);
	};

	enum class Ease : int { Smooth, Back, Elastic, Bounce, Linear };
	/// <summary>0..1 -> 0..1 (Back and Elastic go past 1 on the way).</summary>
	Float Apply(const Ease& _ease, Float _t);
	Color Lerp(const Color& _a, const Color& _b, Float _t);
	Color Hue(const Float& _hue01, const std::uint8_t& _alpha = 255);
	Float Random(const Float& _min, const Float& _max);

	/// <summary>Mouse over / pressed on a widget (its bounds in the HUD view), checked each Tick.</summary>
	struct Pointer
	{
		Bool hovered = false, pressed = false;
		Bool entered = false, left = false, justPressed = false, justReleased = false;	// this frame only

		void Update(Widget* _widget);
		/// <summary>Last known mouse position, in HUD coordinates.</summary>
		FVector2 Mouse() const { return mouse; }

	private:
		ListenerHandle	moveHandle;
		FVector2		mouse		= FVector2(-1e9f, -1e9f);
		Bool			wasDown		= false;
		Bool			bound		= false;
	};

	/// <summary>A sound picked in the Inspector ("Name.wav" / "Name.mp3" in Content/Audio), played again and again.</summary>
	struct OneShot
	{
		void Play(const String& _file, const Float& _volume, const Float& _pitchJitter);

	private:
		Sound	sound;
		String	loaded;
		Bool	valid = false;
	};
}

namespace Krampus
{
	/// <summary>Base of the Juicy components (not addable itself): one layer on the owner widget.</summary>
	class JuicyBase : public WidgetComponent
	{
		KCLASS(JuicyBase, WidgetComponent)

	public:
		explicit JuicyBase(Widget* _owner) : WidgetComponent(_owner) { name = NAME_OF(JuicyBase); }
		~JuicyBase() override;

		void Deconstruct() override;

	protected:
		void Apply(const Juicy::Layer& _layer)	{ Juicy::SetLayer(owner, this, _layer); }
		/// <summary>Seconds since the last frame, capped (a hitch must not throw the springs away).</summary>
		Float Dt() const;
	};
}
