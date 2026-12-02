#include "JuicyText.h"

#include "UI/Widgets/Widget.h"
#include "UI/Widgets/WidgetComponents/LabelWidgetComponent.h"

namespace
{
	constexpr Float STIFFNESS = 500.f;
	constexpr Float DAMPING = 18.f;

	// Size of the UTF-8 character starting at _text[_at] (accents are 2 bytes: never cut one in half).
	size_t CharSize(const String& _text, const size_t& _at)
	{
		const unsigned char _c = static_cast<unsigned char>(_text[_at]);
		const size_t _size = _c < 0x80 ? 1 : (_c >> 5) == 0x6 ? 2 : (_c >> 4) == 0xE ? 3 : (_c >> 3) == 0x1E ? 4 : 1;
		return std::min(_size, _text.size() - _at);
	}

	// "500" then not a digit: the group after a thousands space.
	bool ThreeDigits(const String& _text, const size_t& _at)
	{
		const auto _digit = [&](const size_t& _i) { return _i < _text.size() && std::isdigit(static_cast<unsigned char>(_text[_i])); };
		return _digit(_at) && _digit(_at + 1) && _digit(_at + 2) && !_digit(_at + 3);
	}
}

void Krampus::JuicyTypewriter::Tick(const Float& _deltaTime)
{
	JuicyBase::Tick(_deltaTime);
	LabelWidgetComponent* _label = owner->GetComponent<LabelWidgetComponent>();
	if (!_label)
	{
		if (!warned) LOG_WARNING("JuicyTypewriter: " + owner->GetName() + " has no LabelWidgetComponent");
		warned = true;
		return;
	}
	const Float _dt = Dt();

	// The game wrote a new text (or first frame): type it again.
	// (A HUD writing the same full text every frame does not restart it.)
	if (!started || (_label->GetString() != shown && _label->GetString() != full))
	{
		full = _label->GetString();
		bytes = 0;
		letters = 0;
		wait = delay;
		started = true;
	}

	wait -= _dt;
	while (wait <= 0.f && bytes < full.size())
	{
		const size_t _size = CharSize(full, bytes);
		const char _c = full[bytes];
		bytes += _size;
		wait += lettersPerSecond > 0.f ? 1.f / lettersPerSecond : 0.f;
		if (_c == ' ' || _c == '\n') continue;
		if (std::string_view(".!?,:;").find(_c) != std::string_view::npos) wait += punctuationPause;
		if (soundEvery <= 1 || letters % soundEvery == 0) audio.Play(sound, volume, pitchVariation);
		bump.velocity += letterPop * 60.f;
		++letters;
	}
	if (bytes >= full.size()) wait = 0.f;

	time += _dt;
	shown = full.substr(0, bytes);
	if (cursor && bytes < full.size() && std::fmod(time, 0.5f) < 0.3f) shown += "_";
	_label->SetString(shown);

	bump.Update(0.f, STIFFNESS, DAMPING, _dt);
	Juicy::Layer _layer;
	_layer.scale = FVector2(1.f + bump.value, 1.f + bump.value);
	Apply(_layer);
}

Bool Krampus::JuicyCounter::Parse(const String& _text, String& _before, double& _value, Int& _decimals, String& _after)
{
	size_t _start = 0;
	while (_start < _text.size() && !std::isdigit(static_cast<unsigned char>(_text[_start]))) ++_start;
	if (_start == _text.size()) return false;
	const Bool _negative = _start > 0 && _text[_start - 1] == '-';

	size_t _end = _start;
	String _digits;
	_decimals = 0;
	Bool _point = false;
	// Digits, one decimal point, and spaces between thousands ("12 500").
	while (_end < _text.size())
	{
		const char _c = _text[_end];
		if (std::isdigit(static_cast<unsigned char>(_c))) { _digits += _c; if (_point) ++_decimals; }
		else if ((_c == '.' || _c == ',') && !_point && _end + 1 < _text.size() && std::isdigit(static_cast<unsigned char>(_text[_end + 1]))) { _digits += '.'; _point = true; }
		else if (_c == ' ' && !_point && ThreeDigits(_text, _end + 1)) {}
		else break;
		++_end;
	}
	_before = _text.substr(0, _negative ? _start - 1 : _start);
	_after = _text.substr(_end);
	_value = std::strtod(_digits.c_str(), nullptr) * (_negative ? -1.0 : 1.0);
	return true;
}

String Krampus::JuicyCounter::Format(const double& _value, const Int& _decimals, const Bool& _thousands)
{
	String _text = std::format("{:.{}f}", std::abs(_value), std::max(0, _decimals));
	if (_thousands)
	{
		const size_t _point = _text.find('.');
		for (Int _at = static_cast<Int>(_point == String::npos ? _text.size() : _point) - 3; _at > 0; _at -= 3)
			_text.insert(static_cast<size_t>(_at), " ");
	}
	const Bool _negative = _value < 0.0 && _text.find_first_not_of("0. ") != String::npos;
	return (_negative ? "-" : "") + _text;
}

void Krampus::JuicyCounter::Tick(const Float& _deltaTime)
{
	JuicyBase::Tick(_deltaTime);
	LabelWidgetComponent* _label = owner->GetComponent<LabelWidgetComponent>();
	if (!_label) return;
	const Float _dt = Dt();

	if (!started || _label->GetString() != shown)
	{
		String _before, _after;
		double _target = 0.0;
		Int _decimals = 0;
		const Bool _wasNumber = hasNumber;
		hasNumber = Parse(_label->GetString(), _before, _target, _decimals, _after);
		// A HUD that writes the same final text every frame must not restart the roll each frame.
		const Bool _same = started && _wasNumber && _target == to && _before == before && _after == after;
		if (hasNumber && !_same)
		{
			from = started ? value : (countFromZero ? 0.0 : _target);
			to = _target;
			before = _before;
			after = _after;
			decimals = _decimals;
			time = 0.f;
			if (started && to != from)
			{
				bump.velocity += punch * 40.f;
				flashColor = to > from ? upColor : downColor;
				flashLeft = 0.3f;
			}
		}
		else if (!hasNumber) before = _label->GetString();	// no number: leave the text alone
		started = true;
	}

	time += _dt;
	const Float _t = duration > 0.f ? std::clamp(time / duration, 0.f, 1.f) : 1.f;
	const double _old = value;
	value = from + (to - from) * Juicy::Apply(Juicy::Ease::Smooth, _t);
	tickWait -= _dt;
	if (std::round(value) != std::round(_old) && tickWait <= 0.f) { audio.Play(sound, volume, 0.1f); tickWait = 0.05f; }

	shown = hasNumber ? before + Format(value, decimals, thousandsSeparator) + after : before;
	if (_label->GetString() != shown) _label->SetString(shown);

	flashLeft = std::max(0.f, flashLeft - _dt);
	bump.Update(0.f, STIFFNESS, DAMPING, _dt);
	Juicy::Layer _layer;
	_layer.scale = FVector2(1.f + bump.value, 1.f + bump.value);
	_layer.flashColor = flashColor;
	_layer.flash = flash * flashLeft / 0.3f;
	Apply(_layer);
}
