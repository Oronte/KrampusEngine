#include "TestFramework.h"
#include "Curves/RichCurve.h"

using namespace Krampus;

TEST(RichCurve_LinearAndExtrapolation)
{
	RichCurve _curve;
	_curve.AddKey(0.f, 0.f, CurveInterp::Linear);
	_curve.AddKey(2.f, 10.f, CurveInterp::Linear);

	CHECK_NEAR(_curve.Eval(1.f), 5.f, 1e-4f);
	CHECK_NEAR(_curve.Eval(-1.f), 0.f, 1e-4f);		// pre = Constant
	CHECK_NEAR(_curve.Eval(5.f), 10.f, 1e-4f);		// post = Constant

	_curve.postInfinity = CurveExtrapolation::Cycle;
	CHECK_NEAR(_curve.Eval(3.f), 5.f, 1e-4f);
}

TEST(RichCurve_EncodeDecode)
{
	RichCurve _curve;
	_curve.AddKey(0.f, 1.f, CurveInterp::Constant);
	_curve.AddKey(1.f, 3.f);
	_curve.postInfinity = CurveExtrapolation::Oscillate;

	RichCurve _read;
	CHECK(RichCurve::Decode(_curve.Encode(), _read));
	CHECK(_read == _curve);
}
