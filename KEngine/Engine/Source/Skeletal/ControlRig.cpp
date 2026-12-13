#include "ControlRig.h"
#include "Skeletal/PoseOps.h"
#include "Skeletal/SharedAsset.h"
#include "Skeletal/TextParse.h"
#include "Utilities/Debug/Logger.h"
#include <algorithm>
#include <cmath>
#include <format>
#include <unordered_set>

using namespace Krampus;
using namespace Krampus::TextParse;

const char* RigElement::KindName(RigElementKind _kind)
{
	switch (_kind)
	{
	case RigElementKind::Bone:		return "bone";
	case RigElementKind::Control:	return "control";
	case RigElementKind::Null:		return "null";
	default:						return "";
	}
}

const char* Krampus::ControlTypeName(ControlType _type)
{
	static const char* const NAMES[] = { "Transform", "Position", "Rotation", "Scale", "Float", "Integer", "Bool", "Vector" };
	return static_cast<size_t>(_type) < std::size(NAMES) ? NAMES[static_cast<size_t>(_type)] : "?";
}

const char* Krampus::ControlShapeName(ControlShape _shape)
{
	static const char* const NAMES[] = { "Circle", "Square", "Rectangle", "Diamond", "Cross", "Arrow", "Rotation ring" };
	return static_cast<size_t>(_shape) < std::size(NAMES) ? NAMES[static_cast<size_t>(_shape)] : "?";
}

BoneTransform RigControl::Filter(const BoneTransform& _t) const
{
	BoneTransform _out;
	switch (type)
	{
	case ControlType::Transform:	return _t;
	case ControlType::Position:		_out.position = _t.position; break;
	case ControlType::Rotation:		_out.rotation = _t.rotation; break;
	case ControlType::Scale:		_out.scale = _t.scale; break;
	default:						break;
	}
	return _out;
}

float RigControl::ClampValue(float _v) const
{
	if (!std::isfinite(_v)) return value;
	if (type == ControlType::Bool) return _v >= 0.5f ? 1.f : 0.f;
	if (type == ControlType::Integer) _v = std::round(_v);
	if (limited) _v = std::clamp(_v, minValue, maxValue);
	return _v;
}

// ---- Asset

int ControlRigAsset::FindControl(std::string_view _name) const
{
	for (size_t _i = 0; _i < controls.size(); ++_i) if (controls[_i].name == _name) return static_cast<int>(_i);
	return -1;
}

int ControlRigAsset::FindNull(std::string_view _name) const
{
	for (size_t _i = 0; _i < nulls.size(); ++_i) if (nulls[_i].name == _name) return static_cast<int>(_i);
	return -1;
}

int ControlRigAsset::FindVariable(std::string_view _name) const
{
	for (size_t _i = 0; _i < variables.size(); ++_i) if (variables[_i].name == _name) return static_cast<int>(_i);
	return -1;
}

namespace
{
	/// <summary>Kind and name of an element text ("bone:Arm"); None when the prefix is unknown.</summary>
	std::pair<RigElementKind, std::string_view> SplitElement(std::string_view _text)
	{
		const size_t _colon = _text.find(':');
		if (_colon == std::string_view::npos) return { RigElementKind::None, {} };
		const std::string_view _kind = _text.substr(0, _colon), _name = _text.substr(_colon + 1);
		for (const RigElementKind _k : { RigElementKind::Bone, RigElementKind::Control, RigElementKind::Null })
			if (_kind == RigElement::KindName(_k)) return { _k, _name };
		return { RigElementKind::None, {} };
	}

	/// <summary>The handle of an element text, with the bones by name (the skeleton may be absent: then any bone name is accepted as -2).</summary>
	int Resolve(const ControlRigAsset& _rig, const SkeletonAsset* _skeleton, std::string_view _text)
	{
		const auto [_kind, _name] = SplitElement(_text);
		switch (_kind)
		{
		case RigElementKind::Bone:		return _skeleton ? RigElement::Make(_kind, _skeleton->FindBone(std::string(_name))) : (_name.empty() ? -1 : -2);
		case RigElementKind::Control:	return RigElement::Make(_kind, _rig.FindControl(_name));
		case RigElementKind::Null:		return RigElement::Make(_kind, _rig.FindNull(_name));
		default:						return -1;
		}
	}

	std::string FormatTransform(const BoneTransform& _t)
	{
		return std::format("{} {} {} {} {} {}", _t.position.x, _t.position.y, _t.rotation, _t.scale.x, _t.scale.y, _t.shear);
	}

	bool ParseTransform(std::string_view _text, BoneTransform& _t)
	{
		std::vector<std::string_view> _parts;
		for (std::string_view _p : Split(_text, ' ')) if (!_p.empty()) _parts.push_back(_p);
		float _f[6];
		if (_parts.size() != 6) return false;
		for (int _i = 0; _i < 6; ++_i) if (!Parse(_parts[_i], _f[_i]) || !std::isfinite(_f[_i])) return false;
		_t.position = FVector2(_f[0], _f[1]);
		_t.rotation = _f[2];
		_t.scale = FVector2(_f[3], _f[4]);
		_t.shear = _f[5];
		return true;
	}

	bool IsVariableType(PinType _type) { return _type >= PinType::Bool && _type <= PinType::Transform; }

	PinType PinTypeFromName(std::string_view _name, bool& _ok)
	{
		for (const PinType _t : { PinType::Bool, PinType::Int, PinType::Float, PinType::Vector, PinType::Transform })
			if (_name == PinTypeName(_t)) { _ok = true; return _t; }
		_ok = false;
		return PinType::Float;
	}
}

int Krampus::ResolveRigElement(const ControlRigAsset& _rig, const SkeletonAsset& _skeleton, std::string_view _text)
{
	return Resolve(_rig, &_skeleton, _text);
}

std::string Krampus::RigElementText(const ControlRigAsset& _rig, const SkeletonAsset& _skeleton, int _handle)
{
	const int _i = RigElement::Index(_handle);
	switch (RigElement::Kind(_handle))
	{
	case RigElementKind::Bone:		return _i < static_cast<int>(_skeleton.bones.size()) ? "bone:" + _skeleton.bones[_i].name : std::string();
	case RigElementKind::Control:	return _i < static_cast<int>(_rig.controls.size()) ? "control:" + _rig.controls[_i].name : std::string();
	case RigElementKind::Null:		return _i < static_cast<int>(_rig.nulls.size()) ? "null:" + _rig.nulls[_i].name : std::string();
	default:						return {};
	}
}

std::shared_ptr<const ControlRigAsset> ControlRigAsset::Shared(const std::string& _name)
{
	return SharedTextAsset<ControlRigAsset>(_name);
}

bool ControlRigAsset::Save(const std::string& _name, const ControlRigAsset& _asset)
{
	return TextAssets::Save(_name, EXTENSION, _asset.Encode());
}

std::vector<std::string> ControlRigAsset::Validate(const SkeletonAsset* _skeleton) const
{
	std::vector<std::string> _problems;
	if (skeleton.empty()) _problems.push_back("No skeleton chosen");
	const auto _names = [&](const auto& _list, const char* _what)
	{
		std::unordered_set<std::string> _seen;
		for (const auto& _e : _list)
		{
			if (_e.name.empty()) _problems.push_back(std::format("A {} has no name", _what));
			else if (!_seen.insert(_e.name).second) _problems.push_back(std::format("Two {}s are named \"{}\"", _what, _e.name));
		}
	};
	_names(controls, "control");
	_names(nulls, "null");
	_names(variables, "variable");

	// Parents: known, and no element is its own ancestor.
	const auto _parentOf = [&](RigElementKind _kind, int _index) -> const std::string& { return _kind == RigElementKind::Control ? controls[_index].parent : nulls[_index].parent; };
	const auto _checkParents = [&](RigElementKind _kind, size_t _count)
	{
		for (size_t _i = 0; _i < _count; ++_i)
		{
			const std::string& _name = _kind == RigElementKind::Control ? controls[_i].name : nulls[_i].name;
			const std::string& _parent = _parentOf(_kind, static_cast<int>(_i));
			if (_parent.empty()) continue;
			const int _handle = Resolve(*this, _skeleton, _parent);
			if (_handle == -1) { _problems.push_back(std::format("{} \"{}\": parent \"{}\" does not exist", RigElement::KindName(_kind), _name, _parent)); continue; }
			int _at = _handle;
			for (size_t _steps = 0; _at >= 0; ++_steps)
			{
				const RigElementKind _k = RigElement::Kind(_at);
				if (_k == RigElementKind::Bone) break;
				if ((_k == _kind && RigElement::Index(_at) == static_cast<int>(_i)) || _steps > controls.size() + nulls.size())
				{
					_problems.push_back(std::format("{} \"{}\" is inside itself (parent loop)", RigElement::KindName(_kind), _name));
					break;
				}
				const std::string& _next = _parentOf(_k, RigElement::Index(_at));
				_at = _next.empty() ? -1 : Resolve(*this, _skeleton, _next);
			}
		}
	};
	_checkParents(RigElementKind::Control, controls.size());
	_checkParents(RigElementKind::Null, nulls.size());

	for (const RigControl& _c : controls)
	{
		if (static_cast<int>(_c.type) > static_cast<int>(ControlType::Vector)) _problems.push_back(std::format("Control \"{}\": unknown type", _c.name));
		if (static_cast<int>(_c.shape) > static_cast<int>(ControlShape::RotationRing)) _problems.push_back(std::format("Control \"{}\": unknown shape", _c.name));
		if (!_c.offset.IsFinite() || !_c.transform.IsFinite() || !std::isfinite(_c.value) || !std::isfinite(_c.vector.x) || !std::isfinite(_c.vector.y))
			_problems.push_back(std::format("Control \"{}\": a value is not finite", _c.name));
		if (_c.limited && !(_c.minValue <= _c.maxValue)) _problems.push_back(std::format("Control \"{}\": min is above max", _c.name));
		if (!std::isfinite(_c.size) || _c.size <= 0.f) _problems.push_back(std::format("Control \"{}\": size must be above 0", _c.name));
	}
	for (const RigNull& _n : nulls)
		if (!_n.offset.IsFinite()) _problems.push_back(std::format("Null \"{}\": offset is not finite", _n.name));
	for (const RigVariable& _v : variables)
		if (!IsVariableType(_v.type)) _problems.push_back(std::format("Variable \"{}\": a variable is Bool, Int, Float, Vector or Transform", _v.name));
	return _problems;
}

std::string ControlRigAsset::Encode() const
{
	std::string _text = "version = 1\n";
	_text += std::format("skeleton = {}\n", CleanName(skeleton));
	for (const RigNull& _n : nulls)
		_text += std::format("null = {} | {} | {}\n", CleanName(_n.name), CleanName(_n.parent), FormatTransform(_n.offset));
	for (const RigControl& _c : controls)
		_text += std::format("control = {} | {} | {} | {} | {} | {} {} {} {} | {} {} | {} {} {:08X} | {} {} | {}\n",
			CleanName(_c.name), static_cast<int>(_c.type), CleanName(_c.parent), FormatTransform(_c.offset), FormatTransform(_c.transform),
			_c.value, _c.minValue, _c.maxValue, _c.limited ? 1 : 0, _c.vector.x, _c.vector.y,
			static_cast<int>(_c.shape), _c.size, _c.color, _c.visible ? 1 : 0, _c.locked ? 1 : 0, CleanName(_c.category));
	for (const RigVariable& _v : variables)
		_text += std::format("variable = {} | {} | {}\n", CleanName(_v.name), PinTypeName(_v.type), FormatValue(_v.type, _v.value));
	graph.Encode(_text);
	return _text;
}

bool ControlRigAsset::Decode(std::string_view _text, ControlRigAsset& _out, std::vector<std::string>* _errors)
{
	ControlRigAsset _rig;
	std::vector<std::string> _problems;
	bool _version = false;
	int _lineNumber = 0;
	size_t _start = 0;
	while (_start <= _text.size())
	{
		size_t _end = _text.find('\n', _start);
		if (_end == std::string_view::npos) _end = _text.size();
		const std::string_view _line = Trim(_text.substr(_start, _end - _start));
		_start = _end + 1;
		++_lineNumber;
		if (_line.empty() || _line[0] == '#') continue;
		const size_t _equal = _line.find('=');
		const std::string _where = std::format("line {}", _lineNumber);
		if (_equal == std::string_view::npos) { _problems.push_back(_where + ": no '='"); continue; }
		const std::string_view _key = Trim(_line.substr(0, _equal)), _value = Trim(_line.substr(_equal + 1));
		const std::vector<std::string_view> _f = Split(_value, '|');
		if (_key == "version")
		{
			int _v = 0;
			if (!Parse(_value, _v) || _v != 1) _problems.push_back(_where + ": unknown version");
			_version = true;
		}
		else if (_key == "skeleton") _rig.skeleton = std::string(_value);
		else if (_key == "null")
		{
			RigNull _n;
			if (_f.size() != 3 || _f[0].empty() || !ParseTransform(_f[2], _n.offset)) { _problems.push_back(_where + ": broken null"); continue; }
			_n.name = std::string(_f[0]);
			_n.parent = std::string(_f[1]);
			_rig.nulls.push_back(std::move(_n));
		}
		else if (_key == "control")
		{
			RigControl _c;
			int _type = 0, _shape = 0, _limited = 0, _visible = 1, _locked = 0;
			std::vector<std::string_view> _values, _vector, _look, _flags;
			const auto _words = [](std::string_view _s)
			{
				std::vector<std::string_view> _w;
				for (std::string_view _p : Split(_s, ' ')) if (!_p.empty()) _w.push_back(_p);
				return _w;
			};
			bool _ok = _f.size() == 10 && !_f[0].empty() && Parse(_f[1], _type) && _type >= 0 && _type <= static_cast<int>(ControlType::Vector)
				&& ParseTransform(_f[3], _c.offset) && ParseTransform(_f[4], _c.transform);
			if (_ok)
			{
				_values = _words(_f[5]); _vector = _words(_f[6]); _look = _words(_f[7]); _flags = _words(_f[8]);
				_ok = _values.size() == 4 && Parse(_values[0], _c.value) && Parse(_values[1], _c.minValue) && Parse(_values[2], _c.maxValue) && Parse(_values[3], _limited)
					&& _vector.size() == 2 && Parse(_vector[0], _c.vector.x) && Parse(_vector[1], _c.vector.y)
					&& _look.size() == 3 && Parse(_look[0], _shape) && _shape >= 0 && _shape <= static_cast<int>(ControlShape::RotationRing)
					&& Parse(_look[1], _c.size) && Parse(_look[2], _c.color, 16)
					&& _flags.size() == 2 && Parse(_flags[0], _visible) && Parse(_flags[1], _locked);
			}
			if (!_ok) { _problems.push_back(_where + ": broken control"); continue; }
			_c.name = std::string(_f[0]);
			_c.type = static_cast<ControlType>(_type);
			_c.parent = std::string(_f[2]);
			_c.limited = _limited != 0;
			_c.shape = static_cast<ControlShape>(_shape);
			_c.visible = _visible != 0;
			_c.locked = _locked != 0;
			_c.category = std::string(_f[9]);
			_rig.controls.push_back(std::move(_c));
		}
		else if (_key == "variable")
		{
			RigVariable _v;
			bool _typeOk = false;
			if (_f.size() == 3) _v.type = PinTypeFromName(_f[1], _typeOk);
			if (!_typeOk || _f[0].empty() || !ParseValue(_v.type, _f[2], _v.value)) { _problems.push_back(_where + ": broken variable"); continue; }
			_v.name = std::string(_f[0]);
			_rig.variables.push_back(std::move(_v));
		}
		else if (_key == "node" || _key == "link" || _key == "comment")
		{
			std::string _problem;
			if (!_rig.graph.DecodeLine(_key, _value, _problem)) _problems.push_back(_where + ": " + _problem);
		}
		else _problems.push_back(std::format("{}: unknown key \"{}\"", _where, _key));
	}
	if (!_version) _problems.push_back("No version line");
	_rig.graph.FinishDecode(_problems);
	if (_errors) _errors->insert(_errors->end(), _problems.begin(), _problems.end());
	if (!_problems.empty()) return false;
	_out = std::move(_rig);
	return true;
}

// ---- Runtime

RigContext::RigContext(ControlRigInstance& _rig, const SkeletonAsset& _skeleton, std::span<BoneTransform> _local, std::span<Affine2D> _world, const Affine2D& _root)
	: skeleton(_skeleton), local(_local), world(_world), root(_root), rig(_rig)
{
}

bool RigContext::Valid(int _element) const
{
	const int _i = RigElement::Index(_element);
	switch (RigElement::Kind(_element))
	{
	case RigElementKind::Bone:		return _i < static_cast<int>(skeleton.bones.size());
	case RigElementKind::Control:	return _i < static_cast<int>(rig.controlWork.size());
	case RigElementKind::Null:		return _i < static_cast<int>(rig.nullWork.size());
	default:						return false;
	}
}

int RigContext::Parent(int _element) const
{
	if (!Valid(_element)) return -1;
	const int _i = RigElement::Index(_element);
	switch (RigElement::Kind(_element))
	{
	case RigElementKind::Bone:		return RigElement::Make(RigElementKind::Bone, skeleton.bones[_i].parent);
	case RigElementKind::Control:	return rig.controlParents[_i];
	default:						return rig.nullParents[_i];
	}
}

Affine2D RigContext::ParentGlobal(int _element) const
{
	const int _parent = Parent(_element);
	return _parent >= 0 ? Global(_parent) : root;
}

Affine2D RigContext::Local(int _element) const
{
	if (!Valid(_element)) return {};
	const int _i = RigElement::Index(_element);
	switch (RigElement::Kind(_element))
	{
	case RigElementKind::Bone:		return Affine2D::FromBone(local[_i]);
	case RigElementKind::Control:
	{
		const RigControl& _c = rig.asset->controls[_i];
		return Affine2D::FromBone(_c.offset) * Affine2D::FromBone(_c.Filter(rig.controlWork[_i]));
	}
	default:						return Affine2D::FromBone(rig.nullWork[_i]);
	}
}

Affine2D RigContext::Global(int _element) const
{
	if (!Valid(_element)) return {};
	if (RigElement::Kind(_element) == RigElementKind::Bone) return world[RigElement::Index(_element)];
	return ParentGlobal(_element) * Local(_element);		// parent loops are refused when binding
}

void RigContext::SetLocal(int _element, const Affine2D& _target, float _weight)
{
	if (!Valid(_element) || !(_weight > 0.f)) return;
	_weight = std::min(_weight, 1.f);
	const int _i = RigElement::Index(_element);
	switch (RigElement::Kind(_element))
	{
	case RigElementKind::Bone:
		local[_i] = BlendTransform(local[_i], _target.Decompose(), _weight);
		ComputeWorld(skeleton, local, world, root);
		break;
	case RigElementKind::Control:
	{
		const RigControl& _c = rig.asset->controls[_i];
		if (!_c.IsTransform()) return;
		Affine2D _inverse;
		if (!Affine2D::FromBone(_c.offset).Inverse(_inverse)) return;
		rig.controlWork[_i] = BlendTransform(rig.controlWork[_i], _c.Filter((_inverse * _target).Decompose()), _weight);
		break;
	}
	default:
		rig.nullWork[_i] = BlendTransform(rig.nullWork[_i], _target.Decompose(), _weight);
		break;
	}
}

void RigContext::SetGlobal(int _element, const Affine2D& _target, float _weight)
{
	if (!Valid(_element) || !(_weight > 0.f)) return;
	if (RigElement::Kind(_element) == RigElementKind::Bone)
	{
		const int _b = RigElement::Index(_element);
		const int _parent = skeleton.bones[_b].parent;
		const BoneTransform _wanted = LocalFromWorld(_parent >= 0 ? world[_parent] : root, skeleton.bones[_b].inherit, _target);
		local[_b] = BlendTransform(local[_b], _wanted, std::min(_weight, 1.f));
		ComputeWorld(skeleton, local, world, root);
		return;
	}
	Affine2D _inverse;
	if (!ParentGlobal(_element).Inverse(_inverse)) return;
	SetLocal(_element, _inverse * _target, _weight);
}

void RigContext::Warn(std::uint32_t _node, const std::string& _message)
{
	const std::string _text = std::format("Node {}: {}", _node, _message);
	if (std::find(rig.problems.begin(), rig.problems.end(), _text) != rig.problems.end()) return;
	rig.problems.push_back(_text);
	LOG_WARNING("Control Rig: " + _text);
}

bool ControlRigInstance::SetAsset(std::shared_ptr<const ControlRigAsset> _rig, std::shared_ptr<const SkeletonAsset> _skeleton)
{
	asset = std::move(_rig);
	skeleton = std::move(_skeleton);
	problems.clear();
	ready = false;
	compiled = {};
	if (!asset || !skeleton)
	{
		problems.push_back(asset ? "No skeleton" : "No rig");
		bindProblems = problems.size();
		ready = placeable = false;
		return false;
	}
	problems = asset->Validate(skeleton.get());
	placeable = problems.empty();

	const ControlRigAsset* _asset = asset.get();
	const SkeletonAsset* _s = skeleton.get();
	resolver = [_asset, _s](const PinDef& _pin, std::string_view _text, int& _out, std::string& _error)
	{
		if (_pin.type == PinType::Name)		// filter "variable:<Type>"
		{
			const int _v = _asset->FindVariable(_text);
			const std::string_view _type = _pin.filter.size() > 9 ? std::string_view(_pin.filter).substr(9) : std::string_view();
			if (_v < 0) { _error = _text.empty() ? "no variable chosen" : std::format("no variable \"{}\"", _text); return false; }
			if (_type != PinTypeName(_asset->variables[_v].type)) { _error = std::format("\"{}\" is a {} variable, not {}", _text, PinTypeName(_asset->variables[_v].type), _type); return false; }
			_out = _v;
			return true;
		}
		_out = Resolve(*_asset, _s, _text);
		if (_out < 0) { _error = _text.empty() ? "no element chosen" : std::format("\"{}\" does not exist", _text); return false; }
		const RigElementKind _kind = RigElement::Kind(_out);
		const std::string_view _filter = _pin.filter;
		const bool _isControl = _kind == RigElementKind::Control;
		const RigControl* _c = _isControl ? &_asset->controls[RigElement::Index(_out)] : nullptr;
		bool _fits = true;
		if (_filter == "bone") _fits = _kind == RigElementKind::Bone;
		else if (_filter == "control-value") _fits = _c && (_c->type == ControlType::Float || _c->type == ControlType::Integer || _c->type == ControlType::Bool);
		else if (_filter == "control-vector") _fits = _c && _c->type == ControlType::Vector;
		if (!_fits) { _error = std::format("\"{}\" is not a {}", _text, _filter == "bone" ? "bone" : _filter == "control-vector" ? "Vector control" : "Float, Integer or Bool control"); return false; }
		return true;
	};
	compiled = CompileGraph(asset->graph, ControlRigAsset::Library(), &resolver);
	for (const GraphError& _e : compiled.errors) problems.push_back(_e.node ? std::format("Node {}: {}", _e.node, _e.message) : _e.message);

	controlParents.assign(asset->controls.size(), -1);
	nullParents.assign(asset->nulls.size(), -1);
	for (size_t _i = 0; _i < asset->controls.size(); ++_i)
		if (!asset->controls[_i].parent.empty()) controlParents[_i] = Resolve(*asset, skeleton.get(), asset->controls[_i].parent);
	for (size_t _i = 0; _i < asset->nulls.size(); ++_i)
		if (!asset->nulls[_i].parent.empty()) nullParents[_i] = Resolve(*asset, skeleton.get(), asset->nulls[_i].parent);
	bindProblems = problems.size();
	Reset();
	ready = problems.empty() && compiled.valid;
	return ready;
}

void ControlRigInstance::Reset()
{
	if (!asset) return;
	controlTransforms.clear();
	controlValues.clear();
	controlVectors.clear();
	for (const RigControl& _c : asset->controls)
	{
		controlTransforms.push_back(_c.Filter(_c.transform));
		controlValues.push_back(_c.ClampValue(_c.value));
		controlVectors.push_back(_c.vector);
	}
	nullOffsets.clear();
	for (const RigNull& _n : asset->nulls) nullOffsets.push_back(_n.offset);
	variables.clear();
	for (const RigVariable& _v : asset->variables) variables.push_back(_v.value);
	controlGlobals.assign(asset->controls.size(), Affine2D());
	nullGlobals.assign(asset->nulls.size(), Affine2D());
	controlWork = controlTransforms;
	nullWork = nullOffsets;
	slots = compiled.initialSlots;
	setupDone = false;
	solvedFrame = ~0ull;
	time = deltaTime = 0.f;
	problems.resize(std::min(problems.size(), bindProblems));
}

bool ControlRigInstance::SetControlTransform(int _control, const BoneTransform& _value)
{
	if (_control < 0 || _control >= static_cast<int>(controlTransforms.size()) || !asset->controls[_control].IsTransform() || !_value.IsFinite()) return false;
	controlTransforms[_control] = asset->controls[_control].Filter(_value);
	return true;
}

bool ControlRigInstance::SetControlValue(int _control, float _value)
{
	if (_control < 0 || _control >= static_cast<int>(controlValues.size()) || !std::isfinite(_value)) return false;
	const RigControl& _c = asset->controls[_control];
	if (_c.type != ControlType::Float && _c.type != ControlType::Integer && _c.type != ControlType::Bool) return false;
	controlValues[_control] = _c.ClampValue(_value);
	return true;
}

bool ControlRigInstance::SetControlVector(int _control, FVector2 _value)
{
	if (_control < 0 || _control >= static_cast<int>(controlVectors.size()) || asset->controls[_control].type != ControlType::Vector
		|| !std::isfinite(_value.x) || !std::isfinite(_value.y)) return false;
	controlVectors[_control] = _value;
	return true;
}

bool ControlRigInstance::SetControlGlobal(int _control, const Affine2D& _global)
{
	if (_control < 0 || _control >= static_cast<int>(controlTransforms.size()) || !asset->controls[_control].IsTransform()) return false;
	// The control's base (parent * offset) as of the last Apply: its global matrix without its value.
	const RigControl& _c = asset->controls[_control];
	Affine2D _valueInverse, _base, _baseInverse;
	if (!Affine2D::FromBone(_c.Filter(controlWork[_control])).Inverse(_valueInverse)) return false;
	_base = controlGlobals[_control] * _valueInverse;
	if (!_base.Inverse(_baseInverse)) return false;
	return SetControlTransform(_control, _c.Filter((_baseInverse * _global).Decompose()));
}

const BoneTransform& ControlRigInstance::GetControlTransform(int _control) const
{
	static const BoneTransform IDENTITY;
	return _control >= 0 && _control < static_cast<int>(controlTransforms.size()) ? controlTransforms[_control] : IDENTITY;
}

float ControlRigInstance::GetControlValue(int _control) const
{
	return _control >= 0 && _control < static_cast<int>(controlValues.size()) ? controlValues[_control] : 0.f;
}

FVector2 ControlRigInstance::GetControlVector(int _control) const
{
	return _control >= 0 && _control < static_cast<int>(controlVectors.size()) ? controlVectors[_control] : FVector2(0.f, 0.f);
}

Affine2D ControlRigInstance::GetControlGlobal(int _control) const
{
	return _control >= 0 && _control < static_cast<int>(controlGlobals.size()) ? controlGlobals[_control] : Affine2D();
}

Affine2D ControlRigInstance::GetNullGlobal(int _null) const
{
	return _null >= 0 && _null < static_cast<int>(nullGlobals.size()) ? nullGlobals[_null] : Affine2D();
}

void ControlRigInstance::Advance(float _deltaTime)
{
	if (!std::isfinite(_deltaTime) || _deltaTime < 0.f) return;
	deltaTime = _deltaTime;
	time += _deltaTime;
	++frame;
}

void ControlRigInstance::ModifyPose(const SkeletonAsset& _skeleton, std::span<BoneTransform> _local, std::span<Affine2D> _world, const Affine2D& _root)
{
	if (!placeable || &_skeleton != skeleton.get() || _local.size() < _skeleton.bones.size() || _world.size() < _skeleton.bones.size()) return;
	if (!ready)
	{
		// The graph does not run, but the hierarchy is sound: controls and nulls are still placed (the editor draws them).
		controlWork = controlTransforms;
		nullWork = nullOffsets;
		RigContext _context(*this, _skeleton, _local, _world, _root);
		for (size_t _i = 0; _i < controlGlobals.size(); ++_i) controlGlobals[_i] = _context.Global(RigElement::Make(RigElementKind::Control, static_cast<int>(_i)));
		for (size_t _i = 0; _i < nullGlobals.size(); ++_i) nullGlobals[_i] = _context.Global(RigElement::Make(RigElementKind::Null, static_cast<int>(_i)));
		return;
	}
	if (solvedFrame == frame)
	{
		variables = variablesBefore;
		slots = slotsBefore;
		setupDone = setupBefore;
	}
	else
	{
		variablesBefore = variables;
		slotsBefore = slots;
		setupBefore = setupDone;
		solvedFrame = frame;
	}
	controlWork = controlTransforms;
	nullWork = nullOffsets;
	RigContext _context(*this, _skeleton, _local, _world, _root);
	if (!setupDone)
	{
		RunGraphEvent(compiled, "Setup", slots, &_context);
		setupDone = true;
	}
	RunGraphEvent(compiled, "Forward Solve", slots, &_context);
	for (size_t _i = 0; _i < controlGlobals.size(); ++_i) controlGlobals[_i] = _context.Global(RigElement::Make(RigElementKind::Control, static_cast<int>(_i)));
	for (size_t _i = 0; _i < nullGlobals.size(); ++_i) nullGlobals[_i] = _context.Global(RigElement::Make(RigElementKind::Null, static_cast<int>(_i)));
}
