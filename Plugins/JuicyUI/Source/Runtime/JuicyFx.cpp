#include "JuicyFx.h"

#include "GameFramework/Level.h"
#include "UI/Widgets/BasicWidgets.h"

namespace
{
	constexpr Float PI = 3.14159265f;

	// Draw order of the widget's own picture/text, to put the shadow under it and the confetti over it.
	std::uint8_t ZOf(Krampus::Widget* _widget)
	{
		if (const Krampus::ImageWidgetComponent* _image = _widget->GetComponent<Krampus::ImageWidgetComponent>()) return _image->GetZOrder();
		if (const Krampus::LabelWidgetComponent* _label = _widget->GetComponent<Krampus::LabelWidgetComponent>()) return _label->GetZOrder();
		return 50;
	}
}

// ---- Burst

void Krampus::JuicyBurst::Burst(const FVector2& _from)
{
	const std::uint8_t _z = static_cast<std::uint8_t>(std::min(255, ZOf(owner) + 5));
	for (Int _i = 0; _i < count; ++_i)
	{
		const Float _size = Juicy::Random(size.x, size.y);
		ImageWidget* _widget = owner->GetLevel()->SpawnWidget<ImageWidget>(RectangleShapeData(FVector2(_size, _size)));
		_widget->SetName(owner->GetName() + "_JuicyBurst");
		Shape* _shape = _widget->GetImage()->GetShapeObject()->GetShape();
		_shape->ClearTexture();
		_shape->SetOriginAtMiddle();
		_widget->GetImage()->SetZOrder(_z);
		_widget->SetPosition(_from);

		const Float _angle = Juicy::Random(0.f, 2.f * PI);
		const Float _speed = Juicy::Random(speed.x, speed.y);
		const Color _color = rainbow ? Juicy::Hue(Juicy::Random(0.f, 1.f)) : Juicy::Lerp(colorA, colorB, Juicy::Random(0.f, 1.f));
		_shape->SetFillColor(_color);
		const Float _life = lifetime * Juicy::Random(0.7f, 1.3f);
		pieces.push_back({ _widget, FVector2(std::cos(_angle) * _speed, std::sin(_angle) * _speed), Juicy::Random(-spin, spin), _life, _life, _size, _color });
	}
	audio.Play(sound, volume, 0.1f);
}

void Krampus::JuicyBurst::Tick(const Float& _deltaTime)
{
	JuicyBase::Tick(_deltaTime);
	const Float _dt = Dt();
	pointer.Update(owner);
	const FVector2 _center = owner->GetBounds().GetCenter();
	if (!started) { started = true; if (onStart) Burst(_center); }
	if (onClick && pointer.justPressed) Burst(fromMouse ? pointer.Mouse() : _center);

	const Float _slow = std::exp(-drag * _dt);
	for (Piece& _piece : pieces)
	{
		_piece.life -= _dt;
		_piece.velocity = FVector2(_piece.velocity.x * _slow, (_piece.velocity.y + gravity * _dt) * _slow);
		_piece.widget->SetPosition(_piece.widget->GetPosition() + FVector2(_piece.velocity.x * _dt, _piece.velocity.y * _dt));
		_piece.widget->SetRotation(Angle(_piece.widget->GetRotation().ToRadians() + _piece.spin * _dt * PI / 180.f));
		const Float _left = std::max(0.f, _piece.life / _piece.maxLife);
		_piece.widget->SetScale(FVector2(std::max(0.01f, _left), std::max(0.01f, _left)));
		Color _color = _piece.color;
		_color.a = static_cast<std::uint8_t>(_color.a * std::min(1.f, _left * 2.f));
		_piece.widget->GetImage()->GetShapeObject()->GetShape()->SetFillColor(_color);
		if (_piece.life <= 0.f) _piece.widget->Destroy();
	}
	std::erase_if(pieces, [](const Piece& _piece) { return _piece.life <= 0.f; });
}

void Krampus::JuicyBurst::Deconstruct()
{
	for (const Piece& _piece : pieces)
		if (!_piece.widget->IsPendingDestroy()) _piece.widget->Destroy();
	pieces.clear();
	JuicyBase::Deconstruct();
}

// ---- Shadow

void Krampus::JuicyShadow::Tick(const Float& _deltaTime)
{
	JuicyBase::Tick(_deltaTime);
	ImageWidgetComponent* _image = owner->GetComponent<ImageWidgetComponent>();
	LabelWidgetComponent* _label = owner->GetComponent<LabelWidgetComponent>();
	const std::uint8_t _z = static_cast<std::uint8_t>(std::max(0, ZOf(owner) - 1));

	// Children of the widget: they follow its moves, scale and rotation (the Juicy layers too) with no lag.
	if (!started)
	{
		started = true;
		if (_image)
		{
			image = owner->GetLevel()->SpawnWidget<ImageWidget>(RectangleShapeData(_image->GetSize()));
			image->SetName(owner->GetName() + "_JuicyShadow");
			owner->AddChild(image);
		}
		if (_label)
		{
			text = owner->GetLevel()->SpawnWidget<TextWidget>(TextData(_label->GetString(), _label->GetCharacterSize(), _label->GetFontFileName(), _label->GetFontType()));
			text->SetName(owner->GetName() + "_JuicyTextShadow");
			owner->AddChild(text);
		}
	}

	pointer.Update(owner);
	lift.Update(pointer.hovered ? 1.f : 0.f, 300.f, 20.f, Dt());
	Transform _local;
	_local.position = offset * (1.f + (hoverLift - 1.f) * lift.value);
	_local.rotation = Angle();
	_local.scale = FVector2(1.f, 1.f);

	if (image && _image)
	{
		image->SetLocalTransform(_local);
		Shape* _from = _image->GetShapeObject()->GetShape();
		Shape* _to = image->GetImage()->GetShapeObject()->GetShape();
		if (_image->GetShapeType() != image->GetImage()->GetShapeType()) image->GetImage()->GetShapeObject()->SetShapeType(_image->GetShapeType());
		if (_image->GetShapeType() == ShapeType::Circle) image->GetImage()->SetRadius(_image->GetRadius());
		else image->GetImage()->SetSize(_image->GetSize());
		_to->SetTexture(&_image->GetShapeObject()->GetTextureRef());
		_to->SetTextureRect(_from->GetTextureRect());
		_to->SetOrigin(_from->GetOrigin());
		Color _color = color;
		_color.a = static_cast<std::uint8_t>(color.a * Color(_from->GetFillColor()).a / 255);	// fades with the widget
		_to->SetFillColor(_color);
		if (image->GetImage()->GetZOrder() != _z) image->GetImage()->SetZOrder(_z);
	}
	if (text && _label)
	{
		text->SetLocalTransform(_local);
		LabelWidgetComponent* _to = text->GetLabel();
		if (_to->GetString() != _label->GetString()) _to->SetString(_label->GetString());
		_to->SetCharacterSize(_label->GetCharacterSize());
		_to->SetStyle(_label->GetStyle());
		_to->SetLetterSpacing(_label->GetLetterSpacing());
		_to->SetLineSpacing(_label->GetLineSpacing());
		_to->SetOrigin(_label->GetOrigin());
		_to->SetOutlineThickness(_label->GetOutlineThickness());
		Color _color = color;
		_color.a = static_cast<std::uint8_t>(color.a * Color(_label->GetFillColor()).a / 255);
		_to->SetFillColor(_color);
		_to->SetOutlineColor(_color);
		if (_to->GetZOrder() != _z) _to->SetZOrder(_z);
	}
}

void Krampus::JuicyShadow::Deconstruct()
{
	// Children are not destroyed with their parent: the shadows go with the component.
	if (image && !image->IsPendingDestroy()) image->Destroy();
	if (text && !text->IsPendingDestroy()) text->Destroy();
	image = nullptr;
	text = nullptr;
	JuicyBase::Deconstruct();
}
