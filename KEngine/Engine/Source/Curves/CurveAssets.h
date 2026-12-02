#pragma once
#include "Curves/RichCurve.h"
#include "Utilities/System/Event.h"
#include "Utilities/Math/Vector2D.h"
#include <filesystem>

namespace Krampus
{

	/// <summary>
	/// The curves of the game, like Unreal's UCurveFloat, UCurveVector and UCurveLinearColor assets: Content/Curves/Name.kcurve
	/// (made in Tools > Curve Editor), used by name through a CurveFloat, CurveVector or CurveLinearColor property.
	/// A name may have folders: "Enemies/JumpHeight". Files are read once and kept; Save() updates everything that reads the curve.
	///
	///   File: the text of CurveAsset::Encode (its type, then the keys of each channel), lines starting with # are comments.
	/// </summary>
	class CurveAssets
	{
	public:
		static constexpr const char*	EXTENSION	= ".kcurve";

		/// <returns>Content/Curves.</returns>
		static std::filesystem::path Folder();

		/// <returns>The file of a curve: Content/Curves/Name.kcurve.</returns>
		static std::filesystem::path PathOf(const std::string& _name);

		/// <returns>The curve. A missing or broken file gives a Float curve without keys (always 0) and a warning, once.</returns>
		static const CurveAsset& Get(const std::string& _name);

		static bool Exists(const std::string& _name);

		/// <summary>Writes the curve and tells everything that uses it (OnChanged).</summary>
		static bool Save(const std::string& _name, const CurveAsset& _curve);

		static bool Delete(const std::string& _name);

		static bool Rename(const std::string& _from, const std::string& _to);

		/// <returns>The names of every curve of Content/Curves (with their folders), sorted.</returns>
		static std::vector<std::string> List();

		/// <summary>Forgets the files read: the next Get reads them again.</summary>
		static void ClearCache();

		/// <summary>Broadcast with the name of a curve that was saved, renamed or deleted.</summary>
		static Event<const std::string&>& OnChanged();
	};

	/// <summary>
	/// A Float curve of Content/Curves picked in the Inspector (like a UCurveFloat* in Unreal). In a script:
	///
	///   KPROPERTY(CurveFloat, jumpCurve);
	///   KTOOLTIP(jumpCurve, "Height of the jump over its duration.");
	///   ...
	///   const Float _height = jumpCurve.GetFloatValue(elapsed);
	///
	/// Saved in scenes as the name of the curve. An empty name (None) or a missing file gives 0.
	/// </summary>
	struct CurveFloat
	{
		static constexpr CurveType TYPE = CurveType::Float;
		std::string		name;	// "Enemies/JumpHeight" for Content/Curves/Enemies/JumpHeight.kcurve, empty: none

		/// <returns>The value of the curve at _time (0 when no curve is set).</returns>
		[[nodiscard]] float GetFloatValue(const float _time) const { return name.empty() ? 0.f : CurveAssets::Get(name).Eval(0, _time); }

		/// <returns>The keys, the extrapolations... of the curve (for GetTimeRange, GetValueRange).</returns>
		[[nodiscard]] const RichCurve& GetCurve() const;

		/// <returns>True when a curve is set and its file exists.</returns>
		[[nodiscard]] bool IsValid() const { return CurveAssets::Exists(name); }

		bool operator==(const CurveFloat&) const = default;
	};

	/// <summary>
	/// A Vector curve of Content/Curves (like a UCurveVector*): an X and a Y curve. KPROPERTY(CurveVector, path);
	/// then path.GetVectorValue(time). A channel without keys gives 0.
	/// </summary>
	struct CurveVector
	{
		static constexpr CurveType TYPE = CurveType::Vector;
		std::string		name;

		[[nodiscard]] FVector2 GetVectorValue(const float _time) const
		{
			if (name.empty()) return FVector2(0.f, 0.f);
			const CurveAsset& _curve = CurveAssets::Get(name);
			return FVector2(_curve.Eval(0, _time), _curve.Eval(1, _time));
		}

		[[nodiscard]] bool IsValid() const { return CurveAssets::Exists(name); }

		bool operator==(const CurveVector&) const = default;
	};

	/// <summary>
	/// A LinearColor curve of Content/Curves (like a UCurveLinearColor*): R, G, B, A from 0 to 1, a gradient over time.
	/// KPROPERTY(CurveLinearColor, fade); then fade.GetColorValue(time). A channel without keys gives 0 (1 for A).
	/// </summary>
	struct CurveLinearColor
	{
		static constexpr CurveType TYPE = CurveType::LinearColor;
		std::string		name;

		/// <returns>The color at _time, each channel clamped to 0..1 (white when no curve is set).</returns>
		[[nodiscard]] Color GetColorValue(float _time) const;

		/// <returns>R, G, B, A at _time, not clamped (above 1 for a glow, for example).</returns>
		void GetLinearValues(float _time, float& _r, float& _g, float& _b, float& _a) const;

		[[nodiscard]] bool IsValid() const { return CurveAssets::Exists(name); }

		bool operator==(const CurveLinearColor&) const = default;
	};

}
