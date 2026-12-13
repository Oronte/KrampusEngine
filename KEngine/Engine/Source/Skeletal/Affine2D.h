#pragma once
#include "Utilities/Math/Vector2D.h"
#include <cmath>

namespace Krampus
{

	/// <summary>
	/// The local pose of a bone: translation, rotation (degrees, never wrapped: 720 = two turns), scale and shear.
	/// shear turns the Y axis away from its right angle with X (degrees): with it, every 2D affine matrix has one exact BoneTransform
	/// (Affine2D::Decompose), so a rotation under a non-uniform scale loses nothing.
	/// </summary>
	struct BoneTransform
	{
		FVector2	position	= FVector2(0.f, 0.f);
		float		rotation	= 0.f;
		FVector2	scale		= FVector2(1.f, 1.f);
		float		shear		= 0.f;

		bool IsFinite() const
		{
			return std::isfinite(position.x) && std::isfinite(position.y) && std::isfinite(rotation)
				&& std::isfinite(scale.x) && std::isfinite(scale.y) && std::isfinite(shear);
		}
	};

	/// <summary>
	/// A 2D affine matrix (2x3): x' = a*x + c*y + tx, y' = b*x + d*y + ty. Column (a, b) is the X axis, (c, d) the Y axis.
	/// A * B applies B first, then A (world = parentWorld * local).
	/// </summary>
	struct Affine2D
	{
		float a = 1.f, b = 0.f, c = 0.f, d = 1.f, tx = 0.f, ty = 0.f;

		static constexpr float DEG = 3.14159265358979323846f / 180.f;

		static Affine2D FromBone(const BoneTransform& _t)
		{
			const float _x = _t.rotation * DEG, _y = (_t.rotation + 90.f + _t.shear) * DEG;
			return { std::cos(_x) * _t.scale.x, std::sin(_x) * _t.scale.x, std::cos(_y) * _t.scale.y, std::sin(_y) * _t.scale.y, _t.position.x, _t.position.y };
		}

		static Affine2D Translation(const FVector2& _t) { return { 1.f, 0.f, 0.f, 1.f, _t.x, _t.y }; }

		Affine2D operator*(const Affine2D& _o) const
		{
			return { a * _o.a + c * _o.b, b * _o.a + d * _o.b,
					 a * _o.c + c * _o.d, b * _o.c + d * _o.d,
					 a * _o.tx + c * _o.ty + tx, b * _o.tx + d * _o.ty + ty };
		}

		FVector2 Apply(const FVector2& _p) const { return FVector2(a * _p.x + c * _p.y + tx, b * _p.x + d * _p.y + ty); }
		FVector2 ApplyVector(const FVector2& _v) const { return FVector2(a * _v.x + c * _v.y, b * _v.x + d * _v.y); }
		FVector2 Origin() const { return FVector2(tx, ty); }
		float Determinant() const { return a * d - b * c; }

		/// <returns>False (and _out untouched) when the matrix flattens space (determinant ~0).</returns>
		bool Inverse(Affine2D& _out) const
		{
			const float _det = Determinant();
			if (!std::isfinite(_det) || std::fabs(_det) < 1e-12f) return false;
			const float _i = 1.f / _det;
			_out = { d * _i, -b * _i, -c * _i, a * _i, (c * ty - d * tx) * _i, (b * tx - a * ty) * _i };
			return true;
		}

		bool IsFinite() const
		{
			return std::isfinite(a) && std::isfinite(b) && std::isfinite(c) && std::isfinite(d) && std::isfinite(tx) && std::isfinite(ty);
		}

		/// <summary>
		/// The BoneTransform that gives this matrix (exact up to float precision). A mirrored matrix gets a negative scale.y rather
		/// than a shear near 180. A flat axis (length ~0) gets rotation / shear 0 on that axis.
		/// </summary>
		BoneTransform Decompose() const
		{
			BoneTransform _t;
			_t.position = FVector2(tx, ty);
			const float _sx = std::sqrt(a * a + b * b);
			float _sy = std::sqrt(c * c + d * d);
			_t.rotation = _sx > 1e-12f ? std::atan2(b, a) / DEG : 0.f;
			float _shear = _sy > 1e-12f ? std::atan2(d, c) / DEG - _t.rotation - 90.f : 0.f;
			_shear = std::remainder(_shear, 360.f);			// (-180, 180]
			if (_shear > 90.f) { _shear -= 180.f; _sy = -_sy; }
			else if (_shear < -90.f) { _shear += 180.f; _sy = -_sy; }
			_t.scale = FVector2(_sx, _sy);
			_t.shear = _shear;
			return _t;
		}
	};

}
