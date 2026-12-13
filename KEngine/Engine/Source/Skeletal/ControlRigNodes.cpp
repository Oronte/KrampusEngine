#include "ControlRig.h"
#include <algorithm>
#include <cmath>

using namespace Krampus;

// The Control Rig node catalog. Every node here does what its name says; nodes of the spec not listed are not built yet.
namespace Krampus
{
	struct RigNodeAccess
	{
		static RigContext& Context(NodeArgs& _a) { return *static_cast<RigContext*>(_a.context); }
		static std::vector<GraphValue>& Variables(RigContext& _c) { return _c.rig.variables; }
		static float Value(RigContext& _c, int _control) { return _c.rig.controlValues[_control]; }
		static FVector2 Vector(RigContext& _c, int _control) { return _c.rig.controlVectors[_control]; }
		static float Time(RigContext& _c) { return _c.rig.time; }
		static float DeltaTime(RigContext& _c) { return _c.rig.deltaTime; }
	};
}

namespace
{
	using A = RigNodeAccess;
	constexpr float DEG = Affine2D::DEG;

	PinDef ExecIn() { return { "In", PinType::Exec }; }
	PinDef ExecOut(std::string _name = "Then") { return { std::move(_name), PinType::Exec, true }; }
	PinDef In(std::string _name, PinType _type, std::string _value = "", std::string _tooltip = "", std::string _filter = "")
	{
		return { std::move(_name), _type, false, std::move(_value), std::move(_tooltip), std::move(_filter) };
	}
	PinDef Out(std::string _name, PinType _type, std::string _tooltip = "") { return { std::move(_name), _type, true, "", std::move(_tooltip) }; }
	PinDef Element(std::string _name = "Element", std::string _filter = "any")
	{
		return In(std::move(_name), PinType::Element, "", _filter == "bone" ? "A bone of the skeleton." : "A bone, control or null.", std::move(_filter));
	}
	PinDef LocalPin() { return In("Local", PinType::Bool, "0", "On: in the element's parent space. Off: in the level."); }
	PinDef Weight() { return In("Weight", PinType::Float, "1", "0: no change, 1: fully applied."); }

	float Length(FVector2 _v) { return std::sqrt(_v.x * _v.x + _v.y * _v.y); }

	/// <returns>False (and a warning) when the element is not usable; bones only when _bone.</returns>
	bool Check(RigContext& _c, NodeArgs& _a, int _element, bool _bone = false)
	{
		if (_bone ? _c.IsBone(_element) : _c.Valid(_element)) return true;
		_c.Warn(_a.node, _bone ? "needs a bone" : "no element (an empty link?)");
		return false;
	}

	Affine2D Read(RigContext& _c, int _element, bool _local) { return _local ? _c.Local(_element) : _c.Global(_element); }
	void Write(RigContext& _c, int _element, bool _local, const Affine2D& _t, float _w) { _local ? _c.SetLocal(_element, _t, _w) : _c.SetGlobal(_element, _t, _w); }

	/// <summary>Set Position / Rotation / Scale: changes one part of the element's transform, keeps the rest.</summary>
	template <int PART>
	void SetPart(NodeArgs& _a)
	{
		RigContext& _c = A::Context(_a);
		const int _e = _a.In(0).i;
		if (!Check(_c, _a, _e)) return;
		const bool _local = _a.In(2).b;
		BoneTransform _t = Read(_c, _e, _local).Decompose();
		if constexpr (PART == 0) _t.position = _a.In(1).v;
		else if constexpr (PART == 1) _t.rotation = _a.In(1).f;
		else _t.scale = _a.In(1).v;
		Write(_c, _e, _local, Affine2D::FromBone(_t), _a.In(3).f);
	}

	/// <summary>The bones from _start down to _end (parents first); empty when _end is not below _start.</summary>
	std::vector<int> ChainBetween(const SkeletonAsset& _s, int _start, int _end)
	{
		std::vector<int> _chain;
		for (int _b = _end; _b >= 0; _b = _s.bones[_b].parent)
		{
			_chain.push_back(_b);
			if (_b == _start) { std::reverse(_chain.begin(), _chain.end()); return _chain; }
		}
		return {};
	}

	void ChainIK(NodeArgs& _a, IkSolver _solver)
	{
		RigContext& _c = A::Context(_a);
		if (!Check(_c, _a, _a.In(0).i, true) || !Check(_c, _a, _a.In(1).i, true)) return;
		const std::vector<int> _chain = ChainBetween(_c.skeleton, RigElement::Index(_a.In(0).i), RigElement::Index(_a.In(1).i));
		if (_chain.size() < 2) { _c.Warn(_a.node, "End must be a bone below Start"); return; }
		SolveIK(_c.skeleton, _c.local, _c.world, _c.root, _solver, _chain, _a.In(2).v, _a.In(4).f, true, _a.In(3).i);
	}

	NodeLibrary Build()
	{
		NodeLibrary _l;
		const auto _pure = [&](std::string _name, std::string _category, std::string _tooltip, std::vector<PinDef> _pins, NodeFunction _run)
		{
			_l.Add(std::move(_name), std::move(_category), std::move(_tooltip), std::move(_pins), _run);
		};
		const auto _exec = [&](std::string _name, std::string _category, std::string _tooltip, std::vector<PinDef> _pins, NodeFunction _run)
		{
			_pins.insert(_pins.begin(), { ExecIn(), ExecOut() });
			_l.Add(std::move(_name), std::move(_category), std::move(_tooltip), std::move(_pins), _run);
		};

		// ---- Events
		_l.Add("Setup", "Events", "Runs once, before the first Forward Solve (and after Reset).", { ExecOut() }, nullptr).event = true;
		_l.Add("Forward Solve", "Events", "Runs every frame after the animation: builds the pose from the controls.", { ExecOut() }, nullptr).event = true;

		// ---- Flow
		_l.Add("Sequence", "Flow", "Runs A, then B, then C, then D.", { ExecIn(), ExecOut("A"), ExecOut("B"), ExecOut("C"), ExecOut("D") }, nullptr);
		_l.Add("Branch", "Flow", "Runs True or False.", { ExecIn(), In("Condition", PinType::Bool, "0"), ExecOut("True"), ExecOut("False") }, nullptr).flow = NodeFlow::Branch;

		// ---- Hierarchy
		_pure("Get Transform", "Hierarchy", "The element's transform.", { Element(), LocalPin(), Out("Transform", PinType::Transform) },
			[](NodeArgs& _a) { RigContext& _c = A::Context(_a); if (Check(_c, _a, _a.In(0).i)) _a.Out(0).t = Read(_c, _a.In(0).i, _a.In(1).b); });
		_pure("Get Position", "Hierarchy", "The element's position.", { Element(), LocalPin(), Out("Position", PinType::Vector) },
			[](NodeArgs& _a) { RigContext& _c = A::Context(_a); if (Check(_c, _a, _a.In(0).i)) _a.Out(0).v = Read(_c, _a.In(0).i, _a.In(1).b).Origin(); });
		_pure("Get Rotation", "Hierarchy", "The element's rotation (degrees).", { Element(), LocalPin(), Out("Rotation", PinType::Float) },
			[](NodeArgs& _a) { RigContext& _c = A::Context(_a); if (Check(_c, _a, _a.In(0).i)) _a.Out(0).f = Read(_c, _a.In(0).i, _a.In(1).b).Decompose().rotation; });
		_pure("Get Scale", "Hierarchy", "The element's scale.", { Element(), LocalPin(), Out("Scale", PinType::Vector) },
			[](NodeArgs& _a) { RigContext& _c = A::Context(_a); if (Check(_c, _a, _a.In(0).i)) _a.Out(0).v = Read(_c, _a.In(0).i, _a.In(1).b).Decompose().scale; });
		_pure("Get Parent", "Hierarchy", "The element's parent (none for a root).", { Element(), Out("Parent", PinType::Element) },
			[](NodeArgs& _a) { RigContext& _c = A::Context(_a); _a.Out(0).i = Check(_c, _a, _a.In(0).i) ? _c.Parent(_a.In(0).i) : -1; });
		_pure("Get Control Value", "Hierarchy", "The number of a Float, Integer or Bool control.",
			{ Element("Control", "control-value"), Out("Value", PinType::Float) },
			[](NodeArgs& _a) { RigContext& _c = A::Context(_a); if (Check(_c, _a, _a.In(0).i)) _a.Out(0).f = A::Value(_c, RigElement::Index(_a.In(0).i)); });
		_pure("Get Control Bool", "Hierarchy", "A Float, Integer or Bool control as on (0.5 or more) / off.",
			{ Element("Control", "control-value"), Out("Value", PinType::Bool) },
			[](NodeArgs& _a) { RigContext& _c = A::Context(_a); if (Check(_c, _a, _a.In(0).i)) _a.Out(0).b = A::Value(_c, RigElement::Index(_a.In(0).i)) >= 0.5f; });
		_pure("Get Control Vector", "Hierarchy", "The two numbers of a Vector control.", { Element("Control", "control-vector"), Out("Value", PinType::Vector) },
			[](NodeArgs& _a) { RigContext& _c = A::Context(_a); if (Check(_c, _a, _a.In(0).i)) _a.Out(0).v = A::Vector(_c, RigElement::Index(_a.In(0).i)); });

		_exec("Set Transform", "Hierarchy", "Moves the element (a bone: the pose; a control: its value; a null: its offset).",
			{ Element(), In("Transform", PinType::Transform, "0 0 0 1 1 0"), LocalPin(), Weight() },
			[](NodeArgs& _a) { RigContext& _c = A::Context(_a); if (Check(_c, _a, _a.In(0).i)) Write(_c, _a.In(0).i, _a.In(2).b, _a.In(1).t, _a.In(3).f); });
		_exec("Set Position", "Hierarchy", "Moves the element, keeping its rotation and scale.", { Element(), In("Position", PinType::Vector, "0 0"), LocalPin(), Weight() }, SetPart<0>);
		_exec("Set Rotation", "Hierarchy", "Turns the element (degrees), keeping its position and scale.", { Element(), In("Rotation", PinType::Float, "0"), LocalPin(), Weight() }, SetPart<1>);
		_exec("Set Scale", "Hierarchy", "Scales the element, keeping its position and rotation.", { Element(), In("Scale", PinType::Vector, "1 1"), LocalPin(), Weight() }, SetPart<2>);

		// ---- Transform
		_pure("Make Transform", "Transform", "A transform from its parts.",
			{ In("Position", PinType::Vector, "0 0"), In("Rotation", PinType::Float, "0"), In("Scale", PinType::Vector, "1 1"), Out("Transform", PinType::Transform) },
			[](NodeArgs& _a) { BoneTransform _t; _t.position = _a.In(0).v; _t.rotation = _a.In(1).f; _t.scale = _a.In(2).v; _a.Out(0).t = Affine2D::FromBone(_t); });
		_pure("Break Transform", "Transform", "The parts of a transform.",
			{ In("Transform", PinType::Transform, "0 0 0 1 1 0"), Out("Position", PinType::Vector), Out("Rotation", PinType::Float), Out("Scale", PinType::Vector) },
			[](NodeArgs& _a) { const BoneTransform _t = _a.In(0).t.Decompose(); _a.Out(0).v = _t.position; _a.Out(1).f = _t.rotation; _a.Out(2).v = _t.scale; });
		_pure("Compose Transform", "Transform", "Child placed in Parent's space (Parent * Child).",
			{ In("Parent", PinType::Transform, "0 0 0 1 1 0"), In("Child", PinType::Transform, "0 0 0 1 1 0"), Out("Result", PinType::Transform) },
			[](NodeArgs& _a) { _a.Out(0).t = _a.In(0).t * _a.In(1).t; });
		_pure("Inverse Transform", "Transform", "The transform that undoes this one (identity when there is none).",
			{ In("Transform", PinType::Transform, "0 0 0 1 1 0"), Out("Result", PinType::Transform) },
			[](NodeArgs& _a) { Affine2D _i; if (!_a.In(0).t.Inverse(_i)) { A::Context(_a).Warn(_a.node, "the transform has no inverse (zero scale)"); _i = {}; } _a.Out(0).t = _i; });
		_pure("Transform Point", "Transform", "A point placed by the transform.",
			{ In("Transform", PinType::Transform, "0 0 0 1 1 0"), In("Point", PinType::Vector, "0 0"), Out("Result", PinType::Vector) },
			[](NodeArgs& _a) { _a.Out(0).v = _a.In(0).t.Apply(_a.In(1).v); });
		_pure("Local To Global", "Transform", "A transform given in the element's space, in the level.",
			{ Element(), In("Transform", PinType::Transform, "0 0 0 1 1 0"), Out("Result", PinType::Transform) },
			[](NodeArgs& _a) { RigContext& _c = A::Context(_a); if (Check(_c, _a, _a.In(0).i)) _a.Out(0).t = _c.Global(_a.In(0).i) * _a.In(1).t; });
		_pure("Global To Local", "Transform", "A transform of the level, in the element's space.",
			{ Element(), In("Transform", PinType::Transform, "0 0 0 1 1 0"), Out("Result", PinType::Transform) },
			[](NodeArgs& _a)
			{
				RigContext& _c = A::Context(_a);
				Affine2D _i;
				if (Check(_c, _a, _a.In(0).i) && _c.Global(_a.In(0).i).Inverse(_i)) _a.Out(0).t = _i * _a.In(1).t;
			});

		// ---- Math (Float)
		const auto _binary = [&](const char* _name, const char* _tooltip, NodeFunction _run)
		{
			_pure(_name, "Math", _tooltip, { In("A", PinType::Float, "0"), In("B", PinType::Float, "0"), Out("Result", PinType::Float) }, _run);
		};
		_binary("Add", "A + B", [](NodeArgs& _a) { _a.Out(0).f = _a.In(0).f + _a.In(1).f; });
		_binary("Subtract", "A - B", [](NodeArgs& _a) { _a.Out(0).f = _a.In(0).f - _a.In(1).f; });
		_binary("Multiply", "A * B", [](NodeArgs& _a) { _a.Out(0).f = _a.In(0).f * _a.In(1).f; });
		_binary("Divide", "A / B (0 and a warning when B is 0)", [](NodeArgs& _a)
		{
			if (_a.In(1).f == 0.f) { A::Context(_a).Warn(_a.node, "division by 0"); _a.Out(0).f = 0.f; return; }
			_a.Out(0).f = _a.In(0).f / _a.In(1).f;
		});
		_binary("Min", "The smaller of A and B", [](NodeArgs& _a) { _a.Out(0).f = std::min(_a.In(0).f, _a.In(1).f); });
		_binary("Max", "The larger of A and B", [](NodeArgs& _a) { _a.Out(0).f = std::max(_a.In(0).f, _a.In(1).f); });
		_pure("Clamp", "Math", "Value kept within Min..Max.", { In("Value", PinType::Float, "0"), In("Min", PinType::Float, "0"), In("Max", PinType::Float, "1"), Out("Result", PinType::Float) },
			[](NodeArgs& _a) { _a.Out(0).f = std::clamp(_a.In(0).f, std::min(_a.In(1).f, _a.In(2).f), std::max(_a.In(1).f, _a.In(2).f)); });
		_pure("Lerp", "Math", "A when Alpha is 0, B when 1.", { In("A", PinType::Float, "0"), In("B", PinType::Float, "1"), In("Alpha", PinType::Float, "0.5"), Out("Result", PinType::Float) },
			[](NodeArgs& _a) { _a.Out(0).f = _a.In(0).f + (_a.In(1).f - _a.In(0).f) * _a.In(2).f; });
		_pure("SmoothStep", "Math", "0 below Edge 0, 1 above Edge 1, an S curve between.",
			{ In("Edge 0", PinType::Float, "0"), In("Edge 1", PinType::Float, "1"), In("X", PinType::Float, "0.5"), Out("Result", PinType::Float) },
			[](NodeArgs& _a)
			{
				const float _range = _a.In(1).f - _a.In(0).f;
				const float _t = _range == 0.f ? (_a.In(2).f >= _a.In(1).f ? 1.f : 0.f) : std::clamp((_a.In(2).f - _a.In(0).f) / _range, 0.f, 1.f);
				_a.Out(0).f = _t * _t * (3.f - 2.f * _t);
			});
		_pure("Remap", "Math", "Value from the In range to the Out range.",
			{ In("Value", PinType::Float, "0"), In("In Min", PinType::Float, "0"), In("In Max", PinType::Float, "1"), In("Out Min", PinType::Float, "0"),
			  In("Out Max", PinType::Float, "1"), In("Clamp", PinType::Bool, "1"), Out("Result", PinType::Float) },
			[](NodeArgs& _a)
			{
				const float _range = _a.In(2).f - _a.In(1).f;
				if (_range == 0.f) { A::Context(_a).Warn(_a.node, "In Min equals In Max"); _a.Out(0).f = _a.In(3).f; return; }
				float _t = (_a.In(0).f - _a.In(1).f) / _range;
				if (_a.In(5).b) _t = std::clamp(_t, 0.f, 1.f);
				_a.Out(0).f = _a.In(3).f + (_a.In(4).f - _a.In(3).f) * _t;
			});
		_pure("Sin", "Math", "Sine of an angle in degrees.", { In("Degrees", PinType::Float, "0"), Out("Result", PinType::Float) },
			[](NodeArgs& _a) { _a.Out(0).f = std::sin(_a.In(0).f * DEG); });
		_pure("Cos", "Math", "Cosine of an angle in degrees.", { In("Degrees", PinType::Float, "0"), Out("Result", PinType::Float) },
			[](NodeArgs& _a) { _a.Out(0).f = std::cos(_a.In(0).f * DEG); });
		_pure("Abs", "Math", "The value without its sign.", { In("Value", PinType::Float, "0"), Out("Result", PinType::Float) },
			[](NodeArgs& _a) { _a.Out(0).f = std::abs(_a.In(0).f); });

		// ---- Math (Vector)
		_pure("Make Vector", "Vector", "A vector from X and Y.", { In("X", PinType::Float, "0"), In("Y", PinType::Float, "0"), Out("Vector", PinType::Vector) },
			[](NodeArgs& _a) { _a.Out(0).v = FVector2(_a.In(0).f, _a.In(1).f); });
		_pure("Break Vector", "Vector", "X and Y of a vector.", { In("Vector", PinType::Vector, "0 0"), Out("X", PinType::Float), Out("Y", PinType::Float) },
			[](NodeArgs& _a) { _a.Out(0).f = _a.In(0).v.x; _a.Out(1).f = _a.In(0).v.y; });
		const auto _vectors = [&](const char* _name, const char* _tooltip, NodeFunction _run)
		{
			_pure(_name, "Vector", _tooltip, { In("A", PinType::Vector, "0 0"), In("B", PinType::Vector, "0 0"), Out("Result", PinType::Vector) }, _run);
		};
		_vectors("Add Vector", "A + B", [](NodeArgs& _a) { _a.Out(0).v = _a.In(0).v + _a.In(1).v; });
		_vectors("Subtract Vector", "A - B", [](NodeArgs& _a) { _a.Out(0).v = _a.In(0).v - _a.In(1).v; });
		_pure("Scale Vector", "Vector", "Vector * Factor.", { In("Vector", PinType::Vector, "0 0"), In("Factor", PinType::Float, "1"), Out("Result", PinType::Vector) },
			[](NodeArgs& _a) { _a.Out(0).v = _a.In(0).v * _a.In(1).f; });
		_pure("Lerp Vector", "Vector", "A when Alpha is 0, B when 1.", { In("A", PinType::Vector, "0 0"), In("B", PinType::Vector, "0 0"), In("Alpha", PinType::Float, "0.5"), Out("Result", PinType::Vector) },
			[](NodeArgs& _a) { _a.Out(0).v = _a.In(0).v + (_a.In(1).v - _a.In(0).v) * _a.In(2).f; });
		_pure("Distance", "Vector", "Distance between two points.", { In("A", PinType::Vector, "0 0"), In("B", PinType::Vector, "0 0"), Out("Distance", PinType::Float) },
			[](NodeArgs& _a) { _a.Out(0).f = Length(_a.In(1).v - _a.In(0).v); });
		_pure("Dot Product", "Vector", "A.x * B.x + A.y * B.y.", { In("A", PinType::Vector, "1 0"), In("B", PinType::Vector, "1 0"), Out("Result", PinType::Float) },
			[](NodeArgs& _a) { _a.Out(0).f = _a.In(0).v.x * _a.In(1).v.x + _a.In(0).v.y * _a.In(1).v.y; });
		_pure("Length", "Vector", "Length of a vector.", { In("Vector", PinType::Vector, "0 0"), Out("Length", PinType::Float) },
			[](NodeArgs& _a) { _a.Out(0).f = Length(_a.In(0).v); });
		_pure("Normalize", "Vector", "The vector at length 1 (zero stays zero).", { In("Vector", PinType::Vector, "1 0"), Out("Result", PinType::Vector) },
			[](NodeArgs& _a) { const float _l = Length(_a.In(0).v); _a.Out(0).v = _l > 0.f ? _a.In(0).v * (1.f / _l) : FVector2(0.f, 0.f); });
		_pure("Angle", "Vector", "Direction of a vector in degrees (0 = +X, 90 = +Y, down on screen).", { In("Vector", PinType::Vector, "1 0"), Out("Degrees", PinType::Float) },
			[](NodeArgs& _a) { _a.Out(0).f = std::atan2(_a.In(0).v.y, _a.In(0).v.x) / DEG; });
		_pure("Rotate Vector", "Vector", "The vector turned by an angle in degrees.", { In("Vector", PinType::Vector, "1 0"), In("Degrees", PinType::Float, "0"), Out("Result", PinType::Vector) },
			[](NodeArgs& _a)
			{
				const float _c = std::cos(_a.In(1).f * DEG), _s = std::sin(_a.In(1).f * DEG);
				const FVector2 _v = _a.In(0).v;
				_a.Out(0).v = FVector2(_c * _v.x - _s * _v.y, _s * _v.x + _c * _v.y);
			});

		// ---- Logic
		_pure("Greater", "Logic", "A > B", { In("A", PinType::Float, "0"), In("B", PinType::Float, "0"), Out("Result", PinType::Bool) },
			[](NodeArgs& _a) { _a.Out(0).b = _a.In(0).f > _a.In(1).f; });
		_pure("Less", "Logic", "A < B", { In("A", PinType::Float, "0"), In("B", PinType::Float, "0"), Out("Result", PinType::Bool) },
			[](NodeArgs& _a) { _a.Out(0).b = _a.In(0).f < _a.In(1).f; });
		_pure("And", "Logic", "A and B", { In("A", PinType::Bool, "0"), In("B", PinType::Bool, "0"), Out("Result", PinType::Bool) },
			[](NodeArgs& _a) { _a.Out(0).b = _a.In(0).b && _a.In(1).b; });
		_pure("Or", "Logic", "A or B", { In("A", PinType::Bool, "0"), In("B", PinType::Bool, "0"), Out("Result", PinType::Bool) },
			[](NodeArgs& _a) { _a.Out(0).b = _a.In(0).b || _a.In(1).b; });
		_pure("Not", "Logic", "Not A", { In("A", PinType::Bool, "0"), Out("Result", PinType::Bool) },
			[](NodeArgs& _a) { _a.Out(0).b = !_a.In(0).b; });

		// ---- Variables (one Get / Set per type; the Name pin picks a variable of that type)
		for (const PinType _type : { PinType::Bool, PinType::Int, PinType::Float, PinType::Vector, PinType::Transform })
		{
			const std::string _t = PinTypeName(_type), _filter = "variable:" + _t;
			const NodeFunction _get = [](NodeArgs& _a) { _a.Out(0) = A::Variables(A::Context(_a))[_a.In(0).i]; };
			const NodeFunction _set = [](NodeArgs& _a) { A::Variables(A::Context(_a))[_a.In(0).i] = _a.In(1); };
			_pure("Get " + _t + " Variable", "Variables", "The variable's value (kept between frames).",
				{ In("Variable", PinType::Name, "", "", _filter), Out("Value", _type) }, _get);
			_exec("Set " + _t + " Variable", "Variables", "Changes the variable (kept between frames, back to its start value on Reset).",
				{ In("Variable", PinType::Name, "", "", _filter), In("Value", _type, _type == PinType::Transform ? "0 0 0 1 1 0" : _type == PinType::Vector ? "0 0" : "0") }, _set);
		}

		// ---- IK (the solvers of the skeleton's IK constraints; joint limits apply)
		_exec("One Bone IK", "IK", "Turns the bone so its X axis points at Target.", { Element("Bone", "bone"), In("Target", PinType::Vector, "0 0"), Weight() },
			[](NodeArgs& _a)
			{
				RigContext& _c = A::Context(_a);
				if (!Check(_c, _a, _a.In(0).i, true)) return;
				const int _bone = RigElement::Index(_a.In(0).i);
				SolveIK(_c.skeleton, _c.local, _c.world, _c.root, IkSolver::OneBone, std::span<const int>(&_bone, 1), _a.In(1).v, _a.In(2).f);
			});
		_exec("Two Bone IK", "IK", "Bends Bone and its child Child so the child's tip reaches Target (exact, bend side chosen).",
			{ Element("Bone", "bone"), Element("Child", "bone"), In("Target", PinType::Vector, "0 0"), In("Bend Positive", PinType::Bool, "1"), Weight() },
			[](NodeArgs& _a)
			{
				RigContext& _c = A::Context(_a);
				if (!Check(_c, _a, _a.In(0).i, true) || !Check(_c, _a, _a.In(1).i, true)) return;
				const int _chain[2] = { RigElement::Index(_a.In(0).i), RigElement::Index(_a.In(1).i) };
				if (_c.skeleton.bones[_chain[1]].parent != _chain[0]) { _c.Warn(_a.node, "Child must be a direct child of Bone"); return; }
				SolveIK(_c.skeleton, _c.local, _c.world, _c.root, IkSolver::TwoBone, _chain, _a.In(2).v, _a.In(4).f, _a.In(3).b);
			});
		const std::vector<PinDef> _chainPins = { Element("Start", "bone"), Element("End", "bone"), In("Target", PinType::Vector, "0 0"),
			In("Iterations", PinType::Int, "10", "Passes at most (1..100)."), Weight() };
		_exec("CCD IK", "IK", "A chain Start..End of any length: each bone in turn, from the tip, aims the tip at Target.", _chainPins,
			[](NodeArgs& _a) { ChainIK(_a, IkSolver::CCD); });
		_exec("FABRIK IK", "IK", "A chain Start..End of any length: the bend is spread along the chain.", _chainPins,
			[](NodeArgs& _a) { ChainIK(_a, IkSolver::FABRIK); });

		// ---- Constraints
		_exec("Aim", "Constraints", "Turns the element about its origin so its X axis points at Target.", { Element(), In("Target", PinType::Vector, "0 0"), Weight() },
			[](NodeArgs& _a)
			{
				RigContext& _c = A::Context(_a);
				const int _e = _a.In(0).i;
				if (!Check(_c, _a, _e)) return;
				if (_c.IsBone(_e))
				{
					const int _bone = RigElement::Index(_e);
					SolveIK(_c.skeleton, _c.local, _c.world, _c.root, IkSolver::OneBone, std::span<const int>(&_bone, 1), _a.In(1).v, _a.In(2).f);
					return;
				}
				Affine2D _g = _c.Global(_e);
				const FVector2 _to = _a.In(1).v - _g.Origin();
				if (Length(_to) < 1e-6f || Length(FVector2(_g.a, _g.b)) < 1e-6f) return;
				const float _turn = std::atan2(_to.y, _to.x) - std::atan2(_g.b, _g.a);
				const float _cos = std::cos(_turn), _sin = std::sin(_turn);
				const float _a0 = _g.a, _b0 = _g.b, _c0 = _g.c, _d0 = _g.d;
				_g.a = _cos * _a0 - _sin * _b0;	_g.b = _sin * _a0 + _cos * _b0;
				_g.c = _cos * _c0 - _sin * _d0;	_g.d = _sin * _c0 + _cos * _d0;
				_c.SetGlobal(_e, _g, _a.In(2).f);
			});
		_exec("Copy Transform", "Constraints", "Puts To where From is (in the level).", { Element("From"), Element("To"), Weight() },
			[](NodeArgs& _a)
			{
				RigContext& _c = A::Context(_a);
				if (Check(_c, _a, _a.In(0).i) && Check(_c, _a, _a.In(1).i)) _c.SetGlobal(_a.In(1).i, _c.Global(_a.In(0).i), _a.In(2).f);
			});
		_exec("Limit Rotation", "Constraints", "Keeps the bone's rotation (its pose value, degrees) within Min..Max.",
			{ Element("Bone", "bone"), In("Min", PinType::Float, "-45"), In("Max", PinType::Float, "45") },
			[](NodeArgs& _a)
			{
				RigContext& _c = A::Context(_a);
				if (!Check(_c, _a, _a.In(0).i, true)) return;
				if (_a.In(1).f > _a.In(2).f) { _c.Warn(_a.node, "Min is above Max"); return; }
				BoneTransform& _t = _c.local[RigElement::Index(_a.In(0).i)];
				const float _clamped = std::clamp(_t.rotation, _a.In(1).f, _a.In(2).f);
				if (_clamped == _t.rotation) return;
				_t.rotation = _clamped;
				ComputeWorld(_c.skeleton, _c.local, _c.world, _c.root);
			});
		_exec("Distance Constraint", "Constraints", "Moves the element toward or away from Anchor to keep its distance within Min..Max.",
			{ Element(), In("Anchor", PinType::Vector, "0 0"), In("Min Distance", PinType::Float, "0"), In("Max Distance", PinType::Float, "100"), Weight() },
			[](NodeArgs& _a)
			{
				RigContext& _c = A::Context(_a);
				const int _e = _a.In(0).i;
				if (!Check(_c, _a, _e)) return;
				if (_a.In(2).f > _a.In(3).f || _a.In(2).f < 0.f) { _c.Warn(_a.node, "needs 0 <= Min Distance <= Max Distance"); return; }
				Affine2D _g = _c.Global(_e);
				const FVector2 _from = _g.Origin() - _a.In(1).v;
				const float _d = Length(_from);
				const float _wanted = std::clamp(_d, _a.In(2).f, _a.In(3).f);
				if (_wanted == _d || _d < 1e-6f) return;
				const FVector2 _at = _a.In(1).v + _from * (_wanted / _d);
				_g.tx = _at.x;
				_g.ty = _at.y;
				_c.SetGlobal(_e, _g, _a.In(4).f);
			});

		// ---- Time
		_pure("Time", "Procedural", "Seconds since the rig started (or was reset).", { Out("Seconds", PinType::Float) },
			[](NodeArgs& _a) { _a.Out(0).f = A::Time(A::Context(_a)); });
		_pure("Delta Time", "Procedural", "Seconds since the last frame.", { Out("Seconds", PinType::Float) },
			[](NodeArgs& _a) { _a.Out(0).f = A::DeltaTime(A::Context(_a)); });
		return _l;
	}
}

const NodeLibrary& ControlRigAsset::Library()
{
	static const NodeLibrary LIBRARY = Build();
	return LIBRARY;
}
