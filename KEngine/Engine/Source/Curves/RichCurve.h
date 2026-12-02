#pragma once
#include <string>
#include <vector>
#include <cstdint>

namespace Krampus
{

	/// <summary>How the curve goes from a key to the next one (the mode of the key on the left of the segment).</summary>
	enum class CurveInterp : std::uint8_t
	{
		Constant,	// keeps the value of the key until the next one (steps)
		Linear,		// a straight line to the next key
		Cubic		// a smooth curve shaped by the tangents
	};

	/// <summary>How the tangents of a Cubic key are set.</summary>
	enum class CurveTangentMode : std::uint8_t
	{
		Auto,		// computed from the neighbours: smooth, and flat on a peak or a valley (no overshoot)
		User,		// set by hand, the same on both sides (the curve stays smooth)
		Break		// set by hand, each side on its own (a sharp corner)
	};

	/// <summary>What the curve gives before its first key (pre) or after its last one (post).</summary>
	enum class CurveExtrapolation : std::uint8_t
	{
		Constant,			// the value of the first / last key
		Linear,				// goes on with the slope at the first / last key
		Cycle,				// repeats the curve
		CycleWithOffset,	// repeats it, each repeat shifted by (last value - first value): a staircase that keeps rising
		Oscillate			// plays it forward, then backward, then forward...
	};

	struct CurveKey
	{
		float				time			= 0.f;
		float				value			= 0.f;
		CurveInterp			interp			= CurveInterp::Cubic;
		CurveTangentMode	tangentMode		= CurveTangentMode::Auto;
		float				arriveTangent	= 0.f;		// slope (value per unit of time) coming into the key
		float				leaveTangent	= 0.f;		// slope going out of it

		bool operator==(const CurveKey&) const = default;
	};

	/// <summary>
	/// A curve of floats made of keys, like Unreal's FRichCurve: each key has a time, a value, an interpolation (Constant, Linear,
	/// Cubic) and tangents; before the first key and after the last one the curve is extrapolated. Kept in Content/Curves (CurveAssets),
	/// edited in Tools > Curve Editor, used through a CurveFloat property.
	///
	///   Text (the lines of a .kcurve file): "pre = Constant", "post = Cycle", one "key = time, value, Cubic, Auto, arrive, leave" per key.
	/// </summary>
	struct RichCurve
	{
		std::vector<CurveKey>	keys;									// sorted by time (call Sort after changing times)
		CurveExtrapolation		preInfinity		= CurveExtrapolation::Constant;
		CurveExtrapolation		postInfinity	= CurveExtrapolation::Constant;

		/// <returns>The value of the curve at _time (0 when it has no key).</returns>
		float Eval(float _time) const;

		/// <summary>Adds a key (sorted in), sets the Auto tangents. Returns its index.</summary>
		int AddKey(float _time, float _value, CurveInterp _interp = CurveInterp::Cubic);

		/// <summary>Sorts the keys by time (stable: two keys at the same time keep their order) and sets the Auto tangents.</summary>
		void Sort();

		/// <summary>Computes the tangents of the Auto keys from their neighbours. Call it after moving keys.</summary>
		void AutoSetTangents();

		/// <returns>False when the curve has no key; else the time of the first and last keys.</returns>
		bool GetTimeRange(float& _min, float& _max) const;

		/// <returns>False when the curve has no key; else the lowest and highest values the curve reaches between its first and last keys.</returns>
		bool GetValueRange(float& _min, float& _max) const;

		/// <summary>The lines of the file (see above).</summary>
		std::string Encode() const;

		/// <summary>Reads what Encode wrote (unknown lines and # comments are skipped). False when no line was understood.</summary>
		static bool Decode(const std::string& _text, RichCurve& _out);

		static const char* NameOf(CurveInterp _interp);
		static const char* NameOf(CurveTangentMode _mode);
		static const char* NameOf(CurveExtrapolation _extrapolation);

		bool operator==(const RichCurve&) const = default;
	};

	/// <summary>What a curve asset gives, like Unreal's UCurveFloat, UCurveVector and UCurveLinearColor.</summary>
	enum class CurveType : std::uint8_t
	{
		Float,			// one channel
		Vector,			// X, Y (an FVector2: the engine is 2D)
		LinearColor		// R, G, B, A, from 0 to 1
	};

	/// <summary>
	/// The content of a .kcurve file: its type and one RichCurve per channel (1, 2 or 4).
	///
	///   Text: "type = Vector", then for each channel "channel = X" followed by the lines of RichCurve::Encode.
	///   A Float curve has no "channel" line; lines before the first "channel" line go to the first channel.
	/// </summary>
	struct CurveAsset
	{
		CurveType				type		= CurveType::Float;
		std::vector<RichCurve>	channels	= std::vector<RichCurve>(1);

		/// <returns>An empty curve of that type, with its channels.</returns>
		static CurveAsset Make(CurveType _type);

		static int ChannelCount(CurveType _type);
		static const char* ChannelName(CurveType _type, int _channel);
		static const char* NameOf(CurveType _type);

		/// <returns>The value of a channel at _time; a channel the curve does not have gives _missing.</returns>
		float Eval(int _channel, float _time, float _missing = 0.f) const;

		std::string Encode() const;

		/// <summary>Reads what Encode wrote. False when no line was understood. The channels always match the type.</summary>
		static bool Decode(const std::string& _text, CurveAsset& _out);

		bool operator==(const CurveAsset&) const = default;
	};

}
