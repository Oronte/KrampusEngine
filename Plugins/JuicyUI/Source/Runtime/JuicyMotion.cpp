#include "JuicyMotion.h"

#include "UI/Widgets/Widget.h"

namespace
{
	// bounciness 0..1 -> spring damping (high = smooth, low = wiggly), at a fixed stiffness.
	constexpr Float STIFFNESS = 400.f;
	Float Damping(const Float& _bounciness) { return 40.f - 32.f * std::clamp(_bounciness, 0.f, 1.f); }
}

void Krampus::JuicyHover::Tick(const Float& _deltaTime)
{
	JuicyBase::Tick(_deltaTime);
	const Float _dt = Dt();
	pointer.Update(owner);
	if (pointer.entered) audio.Play(sound, volume, 0.05f);

	const Float _amount = spring.Update(pointer.hovered ? 1.f : 0.f, STIFFNESS, Damping(bounciness), _dt);
	time = pointer.hovered ? time + _dt : 0.f;

	Juicy::Layer _layer;
	const Float _scale = 1.f + (scale - 1.f) * _amount;
	_layer.scale = FVector2(_scale, _scale);
	_layer.offset = FVector2(lift.x * _amount, lift.y * _amount);
	_layer.rotation = wobble * std::clamp(_amount, 0.f, 1.f) * std::sin(time * wobbleSpeed);
	_layer.tint = Juicy::Lerp(Color::White(), tint, _amount);
	Apply(_layer);
}

void Krampus::JuicyClick::Tick(const Float& _deltaTime)
{
	JuicyBase::Tick(_deltaTime);
	const Float _dt = Dt();
	pointer.Update(owner);

	if (pointer.justPressed)
	{
		audio.Play(sound, volume, pitchVariation);
		flashLeft = flashTime;
	}
	if (pointer.justReleased)
	{
		// The stretch: throw the springs the other way, they overshoot back through 1.
		springX.velocity -= punch * 30.f;
		springY.velocity += punch * 30.f;
		springRotation.velocity += Juicy::Random(-kick, kick) * 30.f;
	}

	const FVector2 _target = pointer.pressed ? squash : FVector2(1.f, 1.f);
	springX.Update(_target.x, STIFFNESS, 14.f, _dt);
	springY.Update(_target.y, STIFFNESS, 14.f, _dt);
	springRotation.Update(0.f, STIFFNESS, 14.f, _dt);
	flashLeft = std::max(0.f, flashLeft - _dt);

	Juicy::Layer _layer;
	_layer.scale = FVector2(std::max(0.01f, springX.value), std::max(0.01f, springY.value));
	_layer.rotation = springRotation.value;
	_layer.flashColor = flashColor;
	_layer.flash = flashTime > 0.f ? flash * flashLeft / flashTime : 0.f;
	Apply(_layer);
}

void Krampus::JuicyAppear::Tick(const Float& _deltaTime)
{
	JuicyBase::Tick(_deltaTime);
	if (done) return;
	const Float _before = time;
	time += Dt();
	if (_before <= delay && time > delay) audio.Play(sound, volume, 0.f);

	const Float _t = duration > 0.f ? std::clamp((time - delay) / duration, 0.f, 1.f) : 1.f;
	const Float _e = Juicy::Apply(static_cast<Juicy::Ease>(ease), _t);
	const Float _left = 1.f - _e;	// 1 at the start, 0 in place (Back/Elastic go a bit below 0: the overshoot)

	Juicy::Layer _layer;
	switch (style)
	{
	case 0: _layer.scale = FVector2(std::max(0.001f, _e), std::max(0.001f, _e)); break;				// Pop
	case 1: _layer.offset = FVector2(-distance * _left, 0.f); break;								// from left
	case 2: _layer.offset = FVector2(distance * _left, 0.f); break;								// from right
	case 3: _layer.offset = FVector2(0.f, -distance * _left); break;								// from top
	case 4: _layer.offset = FVector2(0.f, distance * _left); break;								// from bottom
	case 6: _layer.rotation = -360.f * _left; _layer.scale = FVector2(std::max(0.001f, _e), std::max(0.001f, _e)); break;	// Spin
	case 7: _layer.offset = FVector2(0.f, -distance * (1.f - Juicy::Apply(Juicy::Ease::Bounce, _t))); break;	// Drop
	default: break;																				// Fade
	}
	if (fade || style == 5) _layer.alpha = std::clamp(_t * 2.f, 0.f, 1.f);
	Apply(_layer);

	if (_t >= 1.f)
	{
		done = true;
		Juicy::RemoveLayer(owner, this, true);	// in place: nothing left to add
	}
}

void Krampus::JuicyIdle::Tick(const Float& _deltaTime)
{
	JuicyBase::Tick(_deltaTime);
	if (time < 0.f) time = randomStart ? Juicy::Random(0.f, 100.f) : 0.f;
	time += Dt();

	Juicy::Layer _layer;
	_layer.offset = FVector2(bob.x * std::sin(time * bobSpeed * 0.7f), bob.y * std::sin(time * bobSpeed));
	const Float _pulse = 1.f + pulse * std::sin(time * pulseSpeed);
	_layer.scale = FVector2(_pulse, _pulse);
	_layer.rotation = sway * std::sin(time * swaySpeed) + spin * time;
	_layer.alpha = 1.f - blink * (0.5f - 0.5f * std::cos(time * blinkSpeed));
	Apply(_layer);
}

void Krampus::JuicyColor::Tick(const Float& _deltaTime)
{
	JuicyBase::Tick(_deltaTime);
	time += Dt() * speed;
	const Float _wave = 0.5f - 0.5f * std::cos(time * 6.2831853f);	// 0..1..0 once per cycle

	Juicy::Layer _layer;
	if (mode == 0) _layer.tint = Juicy::Lerp(Color::White(), Juicy::Hue(time), strength);
	else if (mode == 1) _layer.tint = Juicy::Lerp(Color::White(), Juicy::Lerp(colorA, colorB, _wave), strength);
	else { _layer.flashColor = colorB; _layer.flash = _wave * strength * 0.8f; }
	Apply(_layer);
}
