#include "TestFramework.h"
#include "Graph/NodeGraph.h"
#include <algorithm>

using namespace Krampus;

namespace
{
	// A tiny graph kind: events Start, a Record node writing a float into the context's list, pure Add / Greater, Sequence, Branch,
	// and a Name pin resolving "a" / "b".
	struct Log { std::vector<float> values; int counter = 0; };

	NodeLibrary TestLibrary()
	{
		NodeLibrary _l;
		_l.Add("Start", "Events", "", { { "Then", PinType::Exec, true } }, nullptr).event = true;
		_l.Add("Record", "Test", "", { { "In", PinType::Exec }, { "Then", PinType::Exec, true }, { "Value", PinType::Float, false, "0" } },
			[](NodeArgs& _a) { static_cast<Log*>(_a.context)->values.push_back(_a.In(0).f); });
		_l.Add("Count", "Test", "", { { "In", PinType::Exec }, { "Then", PinType::Exec, true }, { "Count", PinType::Float, true } },
			[](NodeArgs& _a) { _a.Out(0).f = static_cast<float>(++static_cast<Log*>(_a.context)->counter); });
		_l.Add("Add", "Math", "", { { "A", PinType::Float, false, "0" }, { "B", PinType::Float, false, "0" }, { "Result", PinType::Float, true } },
			[](NodeArgs& _a) { _a.Out(0).f = _a.In(0).f + _a.In(1).f; });
		_l.Add("Counter", "Test", "", { { "Value", PinType::Float, true } },
			[](NodeArgs& _a) { _a.Out(0).f = static_cast<float>(static_cast<Log*>(_a.context)->counter); });
		_l.Add("Greater", "Math", "", { { "A", PinType::Float, false, "0" }, { "B", PinType::Float, false, "0" }, { "Result", PinType::Bool, true } },
			[](NodeArgs& _a) { _a.Out(0).b = _a.In(0).f > _a.In(1).f; });
		_l.Add("Sequence", "Flow", "", { { "In", PinType::Exec }, { "Then 0", PinType::Exec, true }, { "Then 1", PinType::Exec, true } }, nullptr);
		_l.Add("Branch", "Flow", "", { { "In", PinType::Exec }, { "Condition", PinType::Bool, false, "0" }, { "True", PinType::Exec, true }, { "False", PinType::Exec, true } }, nullptr)
			.flow = NodeFlow::Branch;
		_l.Add("Pick", "Test", "", { { "Which", PinType::Name, false, "" }, { "Index", PinType::Float, true } },
			[](NodeArgs& _a) { _a.Out(0).f = static_cast<float>(_a.In(0).i); });
		_l.resolve = [](const PinDef&, std::string_view _text, int& _out, std::string& _error)
		{
			if (_text == "a") { _out = 1; return true; }
			if (_text == "b") { _out = 2; return true; }
			_error = std::string("no \"") + std::string(_text) + "\"";
			return false;
		};
		return _l;
	}

	std::vector<float> RunStart(const NodeGraph& _g, const NodeLibrary& _l, Log& _log)
	{
		const CompiledGraph _c = CompileGraph(_g, _l);
		std::vector<GraphValue> _slots = _c.initialSlots;
		RunGraphEvent(_c, "Start", _slots, &_log);
		return _log.values;
	}
}

TEST(Graph_RunsExecChainsWithPureValues)
{
	const NodeLibrary _l = TestLibrary();
	NodeGraph _g;
	const std::uint32_t _s = _g.AddNode("Start", {}).id, _ra = _g.AddNode("Record", {}).id, _ad = _g.AddNode("Add", {}).id, _rb = _g.AddNode("Record", {}).id;
	_g.nodes[_g.FindNode(_ad)].SetValue("A", "2");
	_g.nodes[_g.FindNode(_ad)].SetValue("B", "0.5");
	_g.nodes[_g.FindNode(_rb)].SetValue("Value", "7");
	_g.links = { { _s, "Then", _ra, "In" }, { _ad, "Result", _ra, "Value" }, { _ra, "Then", _rb, "In" } };
	Log _log;
	CHECK((RunStart(_g, _l, _log) == std::vector<float>{ 2.5f, 7.f }));

	const CompiledGraph _c = CompileGraph(_g, _l);
	CHECK(_c.valid && _c.errors.empty());
	CHECK(_c.FindEvent("Start") && !_c.FindEvent("Other"));
}

TEST(Graph_PureNodesSeeTheLatestState)
{
	// Count then Record(Counter) twice: the pure Counter is evaluated again before each Record.
	const NodeLibrary _l = TestLibrary();
	NodeGraph _g;
	const std::uint32_t _start = _g.AddNode("Start", {}).id, _c1 = _g.AddNode("Count", {}).id, _r1 = _g.AddNode("Record", {}).id,
		_c2 = _g.AddNode("Count", {}).id, _r2 = _g.AddNode("Record", {}).id, _counter = _g.AddNode("Counter", {}).id;
	_g.links = { { _start, "Then", _c1, "In" }, { _c1, "Then", _r1, "In" }, { _r1, "Then", _c2, "In" }, { _c2, "Then", _r2, "In" } };
	// One pure node may feed two inputs: allowed for outputs.
	_g.links.push_back({ _counter, "Value", _r1, "Value" });
	_g.links.push_back({ _counter, "Value", _r2, "Value" });
	Log _log;
	CHECK((RunStart(_g, _l, _log) == std::vector<float>{ 1.f, 2.f }));
}

TEST(Graph_SequenceAndBranch)
{
	const NodeLibrary _l = TestLibrary();
	for (const char* _a : { "3", "1" })
	{
		NodeGraph _g;
		const std::uint32_t _start = _g.AddNode("Start", {}).id, _seq = _g.AddNode("Sequence", {}).id, _branch = _g.AddNode("Branch", {}).id,
			_yes = _g.AddNode("Record", {}).id, _no = _g.AddNode("Record", {}).id, _after = _g.AddNode("Record", {}).id, _greater = _g.AddNode("Greater", {}).id;
		_g.nodes[_g.FindNode(_yes)].SetValue("Value", "10");
		_g.nodes[_g.FindNode(_no)].SetValue("Value", "20");
		_g.nodes[_g.FindNode(_after)].SetValue("Value", "30");
		_g.nodes[_g.FindNode(_greater)].SetValue("A", _a);
		_g.nodes[_g.FindNode(_greater)].SetValue("B", "2");
		_g.links = { { _start, "Then", _seq, "In" }, { _seq, "Then 0", _branch, "In" }, { _branch, "True", _yes, "In" }, { _branch, "False", _no, "In" },
			{ _seq, "Then 1", _after, "In" }, { _greater, "Result", _branch, "Condition" } };
		Log _log;
		const std::vector<float> _expected = std::string(_a) == "3" ? std::vector<float>{ 10.f, 30.f } : std::vector<float>{ 20.f, 30.f };
		CHECK(RunStart(_g, _l, _log) == _expected);
	}
}

TEST(Graph_RefusesBrokenGraphs)
{
	const NodeLibrary _l = TestLibrary();
	const auto _errors = [&](const NodeGraph& _g) { const CompiledGraph _c = CompileGraph(_g, _l); return _c.valid ? 0 : static_cast<int>(_c.errors.size()); };

	NodeGraph _unknown;
	_unknown.AddNode("Teleport", {});
	CHECK(_errors(_unknown) == 1);

	NodeGraph _types;		// Bool into Float
	const std::uint32_t _g1 = _types.AddNode("Greater", {}).id, _r = _types.AddNode("Record", {}).id;
	_types.links = { { _g1, "Result", _r, "Value" } };
	CHECK(_errors(_types) == 1);

	NodeGraph _constant;
	_constant.AddNode("Add", {}).SetValue("A", "two");
	CHECK(_errors(_constant) == 1);

	NodeGraph _name;
	_name.AddNode("Pick", {}).SetValue("Which", "c");
	CHECK(_errors(_name) == 1);
	NodeGraph _nameOk;
	_nameOk.AddNode("Pick", {}).SetValue("Which", "b");
	CHECK(_errors(_nameOk) == 0);

	NodeGraph _dataCycle;		// Add -> Add -> first Add
	const std::uint32_t _x = _dataCycle.AddNode("Add", {}).id, _y = _dataCycle.AddNode("Add", {}).id;
	_dataCycle.links = { { _x, "Result", _y, "A" }, { _y, "Result", _x, "A" } };
	CHECK(_errors(_dataCycle) > 0);

	NodeGraph _loop;		// Start -> Record -> Record -> first Record
	const std::uint32_t _s = _loop.AddNode("Start", {}).id, _r1 = _loop.AddNode("Record", {}).id, _r2 = _loop.AddNode("Record", {}).id;
	_loop.links = { { _s, "Then", _r1, "In" }, { _r1, "Then", _r2, "In" }, { _r2, "Then", _r1, "In" } };
	CHECK(_errors(_loop) > 0);
	Log _log;
	CHECK(RunStart(_loop, _l, _log).empty());		// invalid: nothing runs

	NodeGraph _twoInputs;
	const std::uint32_t _a1 = _twoInputs.AddNode("Add", {}).id, _a2 = _twoInputs.AddNode("Add", {}).id, _a3 = _twoInputs.AddNode("Add", {}).id;
	_twoInputs.links = { { _a1, "Result", _a3, "A" }, { _a2, "Result", _a3, "A" } };
	CHECK(_errors(_twoInputs) == 1);

	NodeGraph _twoStarts;
	_twoStarts.AddNode("Start", {});
	_twoStarts.AddNode("Start", {});
	CHECK(_errors(_twoStarts) == 1);
}

TEST(Graph_TextRoundTrip)
{
	NodeGraph _g;
	GraphNode& _n = _g.AddNode("Add", FVector2(10.f, -20.5f));
	_n.SetValue("A", "1.5");
	_n.SetValue("B", "x;y=z");		// separators are cleaned
	const std::uint32_t _id = _n.id, _r = _g.AddNode("Record", {}).id;
	_g.links.push_back({ _id, "Result", _r, "Value" });
	_g.comments.push_back({ FVector2(1.f, 2.f), FVector2(300.f, 80.f), "Arm | logic" });
	std::string _text;
	_g.Encode(_text);

	NodeGraph _back;
	std::string _problem;
	size_t _start = 0;
	for (size_t _end = _text.find('\n'); _end != std::string::npos; _start = _end + 1, _end = _text.find('\n', _start))
	{
		const std::string _line = _text.substr(_start, _end - _start);
		const size_t _equal = _line.find(" = ");
		CHECK(_back.DecodeLine(_line.substr(0, _equal), _line.substr(_equal + 3), _problem));
	}
	std::vector<std::string> _problems;
	CHECK(_back.FinishDecode(_problems));
	std::string _again;
	_back.Encode(_again);
	CHECK(_again == _text);
	CHECK(_back.nextId == _g.nextId && _back.nodes[0].position.y == -20.5f);
	CHECK(*_back.nodes[0].Value("B") == "x_y_z");
	CHECK(_back.comments[0].text == "Arm _ logic");

	CHECK(!_back.DecodeLine("node", "0 | Add | 0 0 | ", _problem));		// id 0
	CHECK(!_back.DecodeLine("node", std::to_string(_id) + " | Add | 0 0 | ", _problem));		// id used twice
	CHECK(!_back.DecodeLine("link", "1 | Result | 2", _problem));
	_back.links.push_back({ 99, "Result", _r, "Value" });
	CHECK(!_back.FinishDecode(_problems));

	GraphValue _v;
	CHECK(ParseValue(PinType::Transform, "10 0 90 1 1 0", _v) && std::abs(_v.t.Apply(FVector2(1.f, 0.f)).y - 1.f) < 1e-5f);
	CHECK(!ParseValue(PinType::Vector, "1", _v) && !ParseValue(PinType::Bool, "yes", _v));
	CHECK(ParseValue(PinType::Vector, FormatValue(PinType::Vector, GraphValue{ .v = FVector2(3.f, -4.f) }), _v) && _v.v.y == -4.f);
}
