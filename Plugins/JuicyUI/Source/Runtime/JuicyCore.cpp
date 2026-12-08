#include "JuicyCore.h"

#include "Core/Engine.h"
#include "Core/AssetPack.h"
#include "Core/ContentPath.h"
#include "GameFramework/Level.h"
#include "Managers/AudioManager.h"
#include "Managers/InputManager.h"
#include "UI/Widgets/WidgetComponents/ImageWidgetComponent.h"
#include "UI/Widgets/WidgetComponents/LabelWidgetComponent.h"
#include <random>
#include <unordered_map>

namespace Krampus::Juicy
{
	namespace
	{
		// What the widget looks like without the layers, and what the layers made of it last time (to see the game change it).
		struct Stack
		{
			Transform	base, applied;
			Color		baseImage, appliedImage, baseLabel, appliedLabel;
			std::vector<std::pair<const void*, Layer>> layers;
		};

		// Keyed by widget: the components erase their layer when they die, the entry goes with the last one.
		std::unordered_map<Widget*, Stack>& Stacks()
		{
			static std::unordered_map<Widget*, Stack> stacks;
			return stacks;
		}

		Bool Same(const Transform& _a, const Transform& _b)
		{
			return _a.position.x == _b.position.x && _a.position.y == _b.position.y && _a.scale.x == _b.scale.x
				&& _a.scale.y == _b.scale.y && _a.rotation.ToRadians() == _b.rotation.ToRadians();
		}

		ImageWidgetComponent* ImageOf(Widget* _widget) { return _widget->GetComponent<ImageWidgetComponent>(); }
		LabelWidgetComponent* LabelOf(Widget* _widget) { return _widget->GetComponent<LabelWidgetComponent>(); }

		Color Combine(const Color& _base, const Color& _tint, const Color& _flashColor, const Float& _flash, const Float& _alpha)
		{
			const Color _tinted(static_cast<std::uint8_t>(_base.r * _tint.r / 255), static_cast<std::uint8_t>(_base.g * _tint.g / 255),
				static_cast<std::uint8_t>(_base.b * _tint.b / 255), static_cast<std::uint8_t>(_base.a * _tint.a / 255));
			Color _out = Lerp(_tinted, Color(_flashColor.r, _flashColor.g, _flashColor.b, _tinted.a), _flash);
			_out.a = static_cast<std::uint8_t>(std::clamp(_out.a * _alpha, 0.f, 255.f));
			return _out;
		}

		void Resolve(Widget* _widget, Stack& _stack)
		{
			// Somebody else moved or recolored the widget since our last frame: that is the new base.
			const Transform _now = _widget->GetLocalTransform();
			if (!Same(_now, _stack.applied)) _stack.base = _now;
			ImageWidgetComponent* _image = ImageOf(_widget);
			LabelWidgetComponent* _label = LabelOf(_widget);
			if (_image && _image->GetShapeObject()->GetShape()->GetFillColor().ToInteger() != _stack.appliedImage.ToInteger())
				_stack.baseImage = _image->GetShapeObject()->GetShape()->GetFillColor();
			if (_label && Color(_label->GetFillColor()).ToInteger() != _stack.appliedLabel.ToInteger())
				_stack.baseLabel = _label->GetFillColor();

			Layer _sum;
			Float _r = 255.f, _g = 255.f, _b = 255.f, _a = 255.f;
			for (const auto& [_key, _layer] : _stack.layers)
			{
				_sum.offset = _sum.offset + _layer.offset;
				_sum.scale = FVector2(_sum.scale.x * _layer.scale.x, _sum.scale.y * _layer.scale.y);
				_sum.rotation += _layer.rotation;
				_sum.alpha *= _layer.alpha;
				_r *= _layer.tint.r / 255.f; _g *= _layer.tint.g / 255.f; _b *= _layer.tint.b / 255.f; _a *= _layer.tint.a / 255.f;
				if (_layer.flash > _sum.flash) { _sum.flash = _layer.flash; _sum.flashColor = _layer.flashColor; }
			}
			_sum.tint = Color(static_cast<std::uint8_t>(_r), static_cast<std::uint8_t>(_g), static_cast<std::uint8_t>(_b), static_cast<std::uint8_t>(_a));

			Transform _out = _stack.base;
			_out.position = _stack.base.position + _sum.offset;
			_out.scale = FVector2(_stack.base.scale.x * _sum.scale.x, _stack.base.scale.y * _sum.scale.y);
			_out.rotation = Angle(_stack.base.rotation.ToRadians() + FMath::DegToRad(_sum.rotation));
			_widget->SetLocalTransform(_out);
			_stack.applied = _widget->GetLocalTransform();

			if (_image)
			{
				_stack.appliedImage = Combine(_stack.baseImage, _sum.tint, _sum.flashColor, _sum.flash, _sum.alpha);
				_image->GetShapeObject()->GetShape()->SetFillColor(_stack.appliedImage);
			}
			if (_label)
			{
				_stack.appliedLabel = Combine(_stack.baseLabel, _sum.tint, _sum.flashColor, _sum.flash, _sum.alpha);
				_label->SetFillColor(_stack.appliedLabel);
			}
		}
	}

	void SetLayer(Widget* _widget, const void* _key, const Layer& _layer)
	{
		auto [_it, _new] = Stacks().try_emplace(_widget);
		Stack& _stack = _it->second;
		if (_new)
		{
			_stack.base = _stack.applied = _widget->GetLocalTransform();
			if (ImageWidgetComponent* _image = ImageOf(_widget)) _stack.baseImage = _stack.appliedImage = _image->GetShapeObject()->GetShape()->GetFillColor();
			if (LabelWidgetComponent* _label = LabelOf(_widget)) _stack.baseLabel = _stack.appliedLabel = _label->GetFillColor();
		}
		auto _found = std::find_if(_stack.layers.begin(), _stack.layers.end(), [&](const auto& _item) { return _item.first == _key; });
		if (_found == _stack.layers.end()) _stack.layers.emplace_back(_key, _layer);
		else _found->second = _layer;
		Resolve(_widget, _stack);
	}

	void RemoveLayer(Widget* _widget, const void* _key, const Bool& _restore)
	{
		auto _it = Stacks().find(_widget);
		if (_it == Stacks().end()) return;
		std::erase_if(_it->second.layers, [&](const auto& _item) { return _item.first == _key; });
		if (_restore) Resolve(_widget, _it->second);
		if (_it->second.layers.empty()) Stacks().erase(_it);
	}

	Float Spring::Update(const Float& _target, const Float& _stiffness, const Float& _damping, Float _deltaTime)
	{
		// Small steps: a stiff spring is unstable with one big step.
		while (_deltaTime > 0.f)
		{
			const Float _step = std::min(_deltaTime, 1.f / 120.f);
			velocity += ((_target - value) * _stiffness - velocity * _damping) * _step;
			value += velocity * _step;
			_deltaTime -= _step;
		}
		return value;
	}

	Float Apply(const Ease& _ease, Float _t)
	{
		_t = std::clamp(_t, 0.f, 1.f);
		const Float _pi = 3.14159265f;
		switch (_ease)
		{
		case Ease::Back:	{ const Float _c = 1.70158f; const Float _u = _t - 1.f; return 1.f + (_c + 1.f) * _u * _u * _u + _c * _u * _u; }
		case Ease::Elastic:	return _t <= 0.f || _t >= 1.f ? _t : std::pow(2.f, -10.f * _t) * std::sin((_t * 10.f - 0.75f) * (2.f * _pi / 3.f)) + 1.f;
		case Ease::Bounce:
		{
			const Float _n = 7.5625f, _d = 2.75f;
			if (_t < 1.f / _d) return _n * _t * _t;
			if (_t < 2.f / _d) { _t -= 1.5f / _d; return _n * _t * _t + 0.75f; }
			if (_t < 2.5f / _d) { _t -= 2.25f / _d; return _n * _t * _t + 0.9375f; }
			_t -= 2.625f / _d; return _n * _t * _t + 0.984375f;
		}
		case Ease::Linear:	return _t;
		default:			return 1.f - std::pow(1.f - _t, 3.f);	// Smooth: cubic out
		}
	}

	Color Lerp(const Color& _a, const Color& _b, Float _t)
	{
		_t = std::clamp(_t, 0.f, 1.f);
		const auto _mix = [&](const std::uint8_t& _x, const std::uint8_t& _y) { return static_cast<std::uint8_t>(_x + (_y - _x) * _t); };
		return Color(_mix(_a.r, _b.r), _mix(_a.g, _b.g), _mix(_a.b, _b.b), _mix(_a.a, _b.a));
	}

	Color Hue(const Float& _hue01, const std::uint8_t& _alpha)
	{
		const Float _h = (_hue01 - std::floor(_hue01)) * 6.f;
		const auto _channel = [&](const Float& _shift) { return static_cast<std::uint8_t>(255.f * std::clamp(std::abs(std::fmod(_h + _shift, 6.f) - 3.f) - 1.f, 0.f, 1.f)); };
		return Color(_channel(0.f), _channel(4.f), _channel(2.f), _alpha);
	}

	Float Random(const Float& _min, const Float& _max)
	{
		static std::mt19937 generator{ std::random_device{}() };
		return _min >= _max ? _min : std::uniform_real_distribution<Float>(_min, _max)(generator);
	}

	void Pointer::Update(Widget* _widget)
	{
		Engine* _world = _widget->GetWorld();
		InputManager* _input = _world->GetInputManager();
		if (!bound)
		{
			bound = true;
			moveHandle = _input->MouseMovedScreen.AddListener([this, _widget](const IVector2& _screen)
			{
				// Widgets live in the HUD view, not in window pixels (same mapping as ButtonWidgetComponent).
				const IVector2 _pos = _widget->GetWorld()->GetWindowRef().MapPixelToCoords(_screen, _widget->GetLevel()->GetHUD().GetView());
				mouse = FVector2(static_cast<Float>(_pos.x), static_cast<Float>(_pos.y));
			});
		}

		const Bool _wasHovered = hovered;
		hovered = _widget->GetBounds().Contains(mouse);
		const Bool _down = _input->MouseLeftClick.IsPressed();
		justPressed = _down && !wasDown && hovered;
		justReleased = !_down && pressed;
		pressed = _down && (pressed || justPressed);
		entered = hovered && !_wasHovered;
		left = !hovered && _wasHovered;
		wasDown = _down;
	}

	void OneShot::Play(const String& _file, const Float& _volume, const Float& _pitchJitter)
	{
		if (_file.empty()) return;
		if (_file != loaded)
		{
			loaded = _file;
			const Bool _hasExtension = _file.size() > 4 && _file[_file.size() - 4] == '.';
			const String _ext = _hasExtension ? _file.substr(_file.size() - 4) : ".mp3";
			const String _name = _hasExtension ? _file.substr(0, _file.size() - 4) : _file;
			const Bool _wav = _ext == ".wav" || _ext == ".WAV";
			valid = AssetPack::Exists(ContentPath::Resolve("Audio", _name + (_wav ? ".wav" : ".mp3")));
			if (valid) sound = M_AUDIO.CreateSound(_name, _wav ? AudioExtensionType::WAV : AudioExtensionType::MP3);
			else LOG_WARNING("JuicyUI: sound file not found: " + _file);
		}
		if (!valid) return;
		sound.Stop();
		sound.SetVolume(_volume);
		sound.SetPitch(1.f + Random(-_pitchJitter, _pitchJitter));
		sound.Play();
	}
}

Krampus::JuicyBase::~JuicyBase()
{
	Juicy::RemoveLayer(owner, this, false);
}

void Krampus::JuicyBase::Deconstruct()
{
	Juicy::RemoveLayer(owner, this, !owner->IsPendingDestroy());
	WidgetComponent::Deconstruct();
}

Float Krampus::JuicyBase::Dt() const
{
	return std::min(GetDeltaTime(), 1.f / 20.f);
}
