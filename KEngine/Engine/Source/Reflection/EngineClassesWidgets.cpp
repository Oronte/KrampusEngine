#include "EngineClassHelpers.h"

using namespace Krampus;
using namespace Krampus::EngineClassHelpers;

namespace Krampus::EngineClassHelpers
{
	void RegisterWidgetClasses()
	{
	// ================= Settings (the Settings window of the editor) =================
	{
		ClassInfo& _info = Describe("LoggerSettings", "IGameObject");
		AddLoggerFlag(_info, "verboseLogging", Logger::verboseLogging).Tooltip("Logs the Verbose messages (repeated details: component added, property edited...).");
		AddLoggerFlag(_info, "veryVerboseLogging", Logger::veryVerboseLogging).Tooltip("Logs the VeryVerbose messages too (very frequent: collision exits, drags...).");
		AddLoggerFlag(_info, "colorText", Logger::canColorText).Tooltip("Colors the lines of the console window by importance.");
		AddLoggerFlag(_info, "playSounds", Logger::canPlaySound).Tooltip("Plays a sound for the messages below.");
		AddLoggerFlag(_info, "messageSound", Logger::canPlayMsgSound).Tooltip("A sound for each Display message.");
		AddLoggerFlag(_info, "warningSound", Logger::canPlayWarningSound).Tooltip("A sound for each warning.");
		AddLoggerFlag(_info, "errorSound", Logger::canPlayErrorSound).Tooltip("A sound for each error.");
		AddLoggerFlag(_info, "fatalSound", Logger::canPlayFatalSound).Tooltip("A sound for a fatal error.");
	}

	{
		ClassInfo& _info = Describe("PhysicsSettings", "IGameObject");
		AddLive(_info, "gravity", &PhysicsSettings::gravity).Tooltip("Gravity of the world, pixels per second per second (positive y: down).").Unit("px/s^2");
		AddLive(_info, "subSteps", &PhysicsSettings::subSteps, 1.f, 32.f).Tooltip("Box2D sub-steps per step: more is more stable (stacks, joints) and slower.");
		AddLive(_info, "sleeping", &PhysicsSettings::sleeping).Tooltip("Bodies at rest fall asleep (not simulated) until touched. Saves time.");
		AddLive(_info, "continuous", &PhysicsSettings::continuous).Tooltip("Fast bodies cannot go through static bodies (walls).");
		AddLive(_info, "warmStarting", &PhysicsSettings::warmStarting).Tooltip("Reuses the last step's contact forces: more stable stacks. Leave on.");
		AddLive(_info, "maxLinearSpeed", &PhysicsSettings::maxLinearSpeed, 1.f, 2000.f).Tooltip("Speed limit of every body, meters per second (1 m = 100 px).").Unit("m/s");
		AddLive(_info, "restitutionThreshold", &PhysicsSettings::restitutionThreshold, 0.f, 20.f).Tooltip("Slower than this (m/s), a hit does not bounce (stops jitter).").Unit("m/s");
		AddLive(_info, "hitEventThreshold", &PhysicsSettings::hitEventThreshold, 0.f, 20.f).Tooltip("A hit faster than this (m/s) fires onHit.").Unit("m/s");
		AddLive(_info, "contactHertz", &PhysicsSettings::contactHertz, 1.f, 120.f).Tooltip("Stiffness of the contacts (higher: harder, less overlap).").Unit("Hz");
		AddLive(_info, "contactDampingRatio", &PhysicsSettings::contactDampingRatio, 0.f, 50.f).Tooltip("Bounciness damping of the contacts (higher: less bounce when pushed apart).");
		AddLive(_info, "maxContactPushSpeed", &PhysicsSettings::maxContactPushSpeed, 0.f, 20.f).Tooltip("Fastest speed (m/s) overlapping bodies are pushed apart at.").Unit("m/s");
	}

	{
		ClassInfo& _info = Describe("TimeSettings", "IGameObject");
		AddLive(_info, "timeScale", &TimeSettings::timeScale, 0.f, 5.f).Tooltip("Speed of the game time (0.5: slow motion, 2: twice as fast).");
		AddLive(_info, "maxFrameRate", &TimeSettings::maxFrameRate, 0.f, 1000.f).Tooltip("Frames per second at most (0: no limit).").Unit("fps").Keywords("framerate fps limit cap");	// 0 = unlimited
	}

	{
		ClassInfo& _info = Describe("WindowSettings", "IGameObject");
		AddLive(_info, "verticalSync", &WindowSettings::verticalSync).Tooltip("Waits for the screen refresh: no tearing, frame rate capped at the screen's.").Keywords("vsync tearing");
	}

	{
		ClassInfo& _info = Describe("AudioSettings", "IGameObject");
		AddLive(_info, "globalVolume", &AudioSettings::globalVolume, 0.f, 100.f).Tooltip("Volume of every sound and music, 0 to 100.").Unit("%").Keywords("sound music master");
	}

	{
		ClassInfo& _info = Describe("InputSettings", "IGameObject");
		AddLive(_info, "defaultContexts", &InputSettings::defaultContexts).Tooltip("Input contexts of Content/Input (.kinputcontext) the game always has, comma separated: \"Gameplay, Global\".");
		AddLive(_info, "localPlayers", &InputSettings::localPlayers, 1.f, 4.f).Tooltip("Players on this machine. 1: the keyboard and every gamepad. More: player i reads gamepad i, player 0 the keyboard and mouse too.");
		AddLive(_info, "useXInput", &InputSettings::useXInput).Tooltip("Read the Xbox pads through XInput: separate triggers and vibration. Off: SFML reads every pad.");
		AddLive(_info, "vibration", &InputSettings::vibration).Tooltip("Gamepads may vibrate (XInput pads only). A player may want it off.");
		AddLive(_info, "vibrationStrength", &InputSettings::vibrationStrength, 0.f, 1.f).Tooltip("Strength of every vibration, times what the game asks (1: as asked).");
	}

	{
		ClassInfo& _info = Describe("ShipSettings", "IGameObject");
		_info.AddProperty<ShipSettings, std::string>("startScene", &ShipSettings::startScene).Tooltip("The scene the game (and the editor) opens first.").Type(PropertyType::Scene);
		_info.AddProperty<ShipSettings, std::string>("gameName", &ShipSettings::gameName).Tooltip("Name of the game: the window title and the name of the packaged files.");
		_info.AddProperty<ShipSettings, int>("windowMode", &ShipSettings::windowMode, 0.f, 2.f).Tooltip("How the packaged game opens: borderless at the desktop size, in a window, or fullscreen.").Type(PropertyType::Enum, { "Borderless (desktop size)", "Windowed", "Fullscreen" }).Applied(SettingApply::Restart).Keywords("fullscreen borderless windowed");
		_info.AddProperty<ShipSettings, int>("windowWidth", &ShipSettings::windowWidth, 320.f, 7680.f).Tooltip("Width of the window (Windowed / Fullscreen), in pixels.").Applied(SettingApply::Restart).Unit("px").Keywords("resolution");
		_info.AddProperty<ShipSettings, int>("windowHeight", &ShipSettings::windowHeight, 240.f, 4320.f).Tooltip("Height of the window (Windowed / Fullscreen), in pixels.").Applied(SettingApply::Restart).Unit("px").Keywords("resolution");
		_info.AddProperty<ShipSettings, bool>("showSplash", &ShipSettings::showSplash).Tooltip("Shows the splash screen when the packaged game starts.").Applied(SettingApply::Restart);
		_info.AddProperty<ShipSettings, std::string>("icon", &ShipSettings::icon).Tooltip("Icon of the game's exe and window (Content/Textures; none: the Krampus logo).").Type(PropertyType::Texture, { "(Krampus logo)" }).Applied(SettingApply::Restart);
		_info.AddProperty<ShipSettings, std::string>("packageFolder", &ShipSettings::packageFolder).Tooltip("Where File > Package Game writes the game (empty: Bin/windows-x64/Ship/Package).");
	}

	// ================= HUD widgets =================
	{
		ClassInfo& _info = Describe("ButtonWidget", "Widget");
		_info.widgetFactory = [](Level* _level) -> Widget*
		{
			return _level->GetHUD().CreateWidget<ButtonWidget>(_level, RectangleShapeData());
		};
		_info.AddProperty<ButtonWidget, Int>("action", &ButtonWidget::action, 0.f, 2.f).Tooltip("What a click does without code: nothing, open a scene, or quit the game.").Type(PropertyType::Enum, { "Nothing", "Open scene", "Quit game" });	// 0 nothing, 1 open scene, 2 quit
		_info.AddProperty<ButtonWidget, String>("targetScene", &ButtonWidget::targetScene).Tooltip("The scene opened by a click (action: Open scene).");
	}

	// ================= Layout and input widgets (ControlWidget.h) =================
	{
		ClassInfo& _info = Describe("ControlWidget", "Widget");
		_info.AddProperty<ControlWidget, FVector2>("size", &ControlWidget::size).Tooltip("Width and height in HUD pixels (1920 x 1080), before the scale.");	// before the scale
		_info.AddProperty<ControlWidget, Color>("backgroundColor", &ControlWidget::backgroundColor).Tooltip("Color of the background (alpha 0: none).");
		_info.AddProperty<ControlWidget, Color>("outlineColor", &ControlWidget::outlineColor).Tooltip("Color of the outline.");
		_info.AddProperty<ControlWidget, Float>("outlineThickness", &ControlWidget::outlineThickness, 0.f, 20.f).Tooltip("Thickness of the outline, in pixels (0: none).");
		_info.AddAccessor<ControlWidget, int>("zOrder",		// 0 behind, 255 in front
			[](ControlWidget& _w) { return static_cast<int>(_w.GetZOrder()); },
			[](ControlWidget& _w, const int& _v) { _w.SetZOrder(static_cast<uint8_t>(std::clamp(_v, 0, 255))); }, 0.f, 255.f).Tooltip("Draw order: 0 is drawn behind, 255 in front. Same value: the order of creation.");
	}
	{
		ClassInfo& _info = Describe("PanelWidget", "ControlWidget");
		_info.AddProperty<PanelWidget, Float>("padding", &PanelWidget::padding, 0.f, 500.f).Tooltip("Space between the edge of the panel and its children, in pixels.");
		_info.AddProperty<PanelWidget, Float>("spacing", &PanelWidget::spacing, 0.f, 500.f).Tooltip("Space between two children, in pixels.");
		_info.AddProperty<PanelWidget, Int>("alignment", &PanelWidget::alignment, 0.f, 2.f).Tooltip("Where the children are placed across the panel: start, center or end.").Type(PropertyType::Enum, { "Start", "Center", "End" });	// across the box
		_info.AddProperty<PanelWidget, Bool>("fitContent", &PanelWidget::fitContent).Tooltip("The size follows the children (with the padding) instead of the size property.");
	}
	Describe("CanvasWidget", "PanelWidget").widgetFactory = [](Level* _level) -> Widget* { return _level->GetHUD().CreateWidget<CanvasWidget>(_level); };
	{
		ClassInfo& _info = Describe("BoxWidget", "PanelWidget");
		_info.AddProperty<BoxWidget, Int>("justify", &BoxWidget::justify, 0.f, 2.f).Tooltip("Where the children are placed along the box: start, center or end.").Type(PropertyType::Enum, { "Start", "Center", "End" });	// along the box
	}
	Describe("HorizontalBoxWidget", "BoxWidget").widgetFactory = [](Level* _level) -> Widget* { return _level->GetHUD().CreateWidget<HorizontalBoxWidget>(_level); };
	Describe("VerticalBoxWidget", "BoxWidget").widgetFactory = [](Level* _level) -> Widget* { return _level->GetHUD().CreateWidget<VerticalBoxWidget>(_level); };
	{
		ClassInfo& _info = Describe("GridWidget", "PanelWidget");
		_info.widgetFactory = [](Level* _level) -> Widget* { return _level->GetHUD().CreateWidget<GridWidget>(_level); };
		_info.AddProperty<GridWidget, Int>("columns", &GridWidget::columns, 1.f, 64.f).Tooltip("Number of cells in a row.");
		_info.AddProperty<GridWidget, FVector2>("cellSize", &GridWidget::cellSize).Tooltip("Size of a cell in pixels (0: the size of the biggest child).");	// 0: the biggest child
	}
	{
		ClassInfo& _info = Describe("ScrollBoxWidget", "PanelWidget");
		_info.widgetFactory = [](Level* _level) -> Widget* { return _level->GetHUD().CreateWidget<ScrollBoxWidget>(_level); };
		_info.AddProperty<ScrollBoxWidget, Float>("scroll", &ScrollBoxWidget::scroll, 0.f, 0.f).Tooltip("How far the content is scrolled, in pixels.");
		_info.AddProperty<ScrollBoxWidget, Float>("scrollSpeed", &ScrollBoxWidget::scrollSpeed, 0.f, 500.f).Tooltip("Pixels scrolled per turn of the mouse wheel.");
		_info.AddProperty<ScrollBoxWidget, Bool>("showScrollBar", &ScrollBoxWidget::showScrollBar).Tooltip("Shows a scroll bar when the content is longer than the box.");
		_info.AddProperty<ScrollBoxWidget, Color>("scrollBarColor", &ScrollBoxWidget::scrollBarColor).Tooltip("Color of the scroll bar.");
	}
	Describe("SpacerWidget", "ControlWidget").widgetFactory = [](Level* _level) -> Widget* { return _level->GetHUD().CreateWidget<SpacerWidget>(_level); };
	Describe("ImageWidget", "Widget").widgetFactory = [](Level* _level) -> Widget* { return _level->GetHUD().CreateWidget<ImageWidget>(_level, RectangleShapeData()); };
	Describe("TextWidget", "Widget").widgetFactory = [](Level* _level) -> Widget* { return _level->GetHUD().CreateWidget<TextWidget>(_level, TextData("Text")); };
	{
		ClassInfo& _info = Describe("SliderWidget", "ControlWidget");
		_info.widgetFactory = [](Level* _level) -> Widget* { return _level->GetHUD().CreateWidget<SliderWidget>(_level); };
		// The range before the value: a loaded value is clamped to it.
		_info.AddProperty<SliderWidget, Float>("minValue", &SliderWidget::minValue).Tooltip("Value at the start of the track.");
		_info.AddProperty<SliderWidget, Float>("maxValue", &SliderWidget::maxValue).Tooltip("Value at the end of the track.");
		_info.AddProperty<SliderWidget, Float>("step", &SliderWidget::step, 0.f, 0.f).Tooltip("The value moves by this much (0: any value).");
		_info.AddAccessor<SliderWidget, float>("value",
			[](SliderWidget& _w) { return static_cast<float>(_w.GetValue()); },
			[](SliderWidget& _w, const float& _v) { _w.SetValue(_v); }).Tooltip("The current value.");
		_info.AddProperty<SliderWidget, Bool>("vertical", &SliderWidget::vertical).Tooltip("A vertical slider (bottom = minValue).");
		_info.AddProperty<SliderWidget, Color>("trackColor", &SliderWidget::trackColor).Tooltip("Color of the track.");
		_info.AddProperty<SliderWidget, Color>("fillColor", &SliderWidget::fillColor).Tooltip("Color of the track up to the handle.");
		_info.AddProperty<SliderWidget, Color>("handleColor", &SliderWidget::handleColor).Tooltip("Color of the handle.");
		_info.AddProperty<SliderWidget, Float>("handleSize", &SliderWidget::handleSize, 1.f, 200.f).Tooltip("Size of the handle, in pixels.");
		_info.AddProperty<SliderWidget, EventList>("onValueChanged", &SliderWidget::onValueChangedCalls).Tooltip("Functions called when the value changes.");
	}
	{
		ClassInfo& _info = Describe("ProgressBarWidget", "ControlWidget");
		_info.widgetFactory = [](Level* _level) -> Widget* { return _level->GetHUD().CreateWidget<ProgressBarWidget>(_level); };
		_info.AddAccessor<ProgressBarWidget, float>("value",	// 0 to 1
			[](ProgressBarWidget& _w) { return static_cast<float>(_w.GetValue()); },
			[](ProgressBarWidget& _w, const float& _v) { _w.SetValue(_v); }, 0.f, 1.f).Tooltip("How full the bar is, from 0 to 1.");
		_info.AddProperty<ProgressBarWidget, Color>("fillColor", &ProgressBarWidget::fillColor).Tooltip("Color of the filled part.");
		_info.AddProperty<ProgressBarWidget, Int>("direction", &ProgressBarWidget::direction, 0.f, 3.f).Tooltip("The side the bar fills from.").Type(PropertyType::Enum, { "Left to right", "Right to left", "Bottom to top", "Top to bottom" });
		_info.AddProperty<ProgressBarWidget, Bool>("showText", &ProgressBarWidget::showText).Tooltip("Writes the percentage on the bar.");
		_info.AddProperty<ProgressBarWidget, Color>("textColor", &ProgressBarWidget::textColor).Tooltip("Color of the text.");
		_info.AddProperty<ProgressBarWidget, Int>("characterSize", &ProgressBarWidget::characterSize, 1.f, 200.f).Tooltip("Height of the letters, in pixels.");
	}
	{
		ClassInfo& _info = Describe("CheckBoxWidget", "ControlWidget");
		_info.widgetFactory = [](Level* _level) -> Widget* { return _level->GetHUD().CreateWidget<CheckBoxWidget>(_level); };
		_info.AddProperty<CheckBoxWidget, String>("text", &CheckBoxWidget::text).Tooltip("The text next to the box.");
		_info.AddProperty<CheckBoxWidget, String>("group", &CheckBoxWidget::group).Tooltip("Not empty: a radio button. Checking one unchecks the others of the same group.");	// not empty: a radio button
		_info.AddAccessor<CheckBoxWidget, bool>("checked",
			[](CheckBoxWidget& _w) { return static_cast<bool>(_w.IsChecked()); },
			[](CheckBoxWidget& _w, const bool& _v) { _w.SetChecked(_v); }).Tooltip("Whether the box is checked.");
		_info.AddProperty<CheckBoxWidget, Color>("boxColor", &CheckBoxWidget::boxColor).Tooltip("Color of the box.");
		_info.AddProperty<CheckBoxWidget, Color>("checkColor", &CheckBoxWidget::checkColor).Tooltip("Color of the check mark.");
		_info.AddProperty<CheckBoxWidget, Color>("textColor", &CheckBoxWidget::textColor).Tooltip("Color of the text.");
		_info.AddProperty<CheckBoxWidget, Int>("characterSize", &CheckBoxWidget::characterSize, 1.f, 200.f).Tooltip("Height of the letters, in pixels.");
		_info.AddProperty<CheckBoxWidget, EventList>("onChecked", &CheckBoxWidget::onCheckedCalls).Tooltip("Functions called when it gets checked.");
		_info.AddProperty<CheckBoxWidget, EventList>("onUnchecked", &CheckBoxWidget::onUncheckedCalls).Tooltip("Functions called when it gets unchecked.");
	}
	{
		ClassInfo& _info = Describe("TextEntryWidget", "ControlWidget");
		_info.widgetFactory = [](Level* _level) -> Widget* { return _level->GetHUD().CreateWidget<TextEntryWidget>(_level); };
		_info.AddProperty<TextEntryWidget, Int>("maxLength", &TextEntryWidget::maxLength, 0.f, 10000.f).Tooltip("Most characters that can be typed (0: no limit).");	// before the text: it is cut to it
		_info.AddAccessor<TextEntryWidget, std::string>("text",
			[](TextEntryWidget& _w) { return _w.GetText(); },
			[](TextEntryWidget& _w, const std::string& _v) { _w.SetText(_v); }).Tooltip("The text typed.");
		_info.AddProperty<TextEntryWidget, String>("placeholder", &TextEntryWidget::placeholder).Tooltip("Grey text shown while it is empty.");
		_info.AddProperty<TextEntryWidget, Bool>("password", &TextEntryWidget::password).Tooltip("Shows * instead of the characters.");
		_info.AddProperty<TextEntryWidget, Int>("characterSize", &TextEntryWidget::characterSize, 1.f, 200.f).Tooltip("Height of the letters, in pixels.");
		_info.AddProperty<TextEntryWidget, Color>("textColor", &TextEntryWidget::textColor).Tooltip("Color of the text.");
		_info.AddProperty<TextEntryWidget, Color>("placeholderColor", &TextEntryWidget::placeholderColor).Tooltip("Color of the placeholder text.");
		_info.AddProperty<TextEntryWidget, Color>("focusColor", &TextEntryWidget::focusColor).Tooltip("Color of the outline while typing in it.");
		_info.AddProperty<TextEntryWidget, EventList>("onTextChanged", &TextEntryWidget::onTextChangedCalls).Tooltip("Functions called at each change of the text.");
		_info.AddProperty<TextEntryWidget, EventList>("onSubmit", &TextEntryWidget::onSubmitCalls).Tooltip("Functions called when Enter is pressed.");
	}
	{
		ClassInfo& _info = Describe("DropdownWidget", "ControlWidget");
		_info.widgetFactory = [](Level* _level) -> Widget* { return _level->GetHUD().CreateWidget<DropdownWidget>(_level); };
		_info.AddAccessor<DropdownWidget, std::string>("options",	// separated by ';', before the selection
			[](DropdownWidget& _w) { return _w.GetOptionsText(); },
			[](DropdownWidget& _w, const std::string& _v) { _w.SetOptions(_v); }).Tooltip("The choices, separated by ';' (Easy;Normal;Hard).");
		_info.AddAccessor<DropdownWidget, int>("selected",
			[](DropdownWidget& _w) { return static_cast<int>(_w.GetSelected()); },
			[](DropdownWidget& _w, const int& _v) { _w.SetSelected(_v); }).Tooltip("Index of the chosen option (0 = the first).");
		_info.AddProperty<DropdownWidget, Color>("itemColor", &DropdownWidget::itemColor).Tooltip("Background color of the options in the open list.");
		_info.AddProperty<DropdownWidget, Color>("hoverColor", &DropdownWidget::hoverColor).Tooltip("Color of the option under the mouse.");
		_info.AddProperty<DropdownWidget, Color>("textColor", &DropdownWidget::textColor).Tooltip("Color of the text.");
		_info.AddProperty<DropdownWidget, Int>("characterSize", &DropdownWidget::characterSize, 1.f, 200.f).Tooltip("Height of the letters, in pixels.");
		_info.AddProperty<DropdownWidget, EventList>("onSelectionChanged", &DropdownWidget::onSelectionChangedCalls).Tooltip("Functions called when another option is chosen.");
	}

	// ================= Widget components =================
	{
		ClassInfo& _info = Describe("AnimationWidgetComponent", "WidgetComponent");
		_info.widgetComponentFactory = [](Widget* _owner) -> WidgetComponent*
		{
			if (!_owner->GetComponent<ImageWidgetComponent>())
			{
				LOG_WARNING("AnimationWidgetComponent needs an ImageWidgetComponent on the same widget");
				return nullptr;
			}
			return _owner->AddComponent<AnimationWidgetComponent>();
		};
		AddAnimationProperties<AnimationWidgetComponent>(_info);
	}

	{
		ClassInfo& _info = Describe("ImageWidgetComponent", "WidgetComponent");
		_info.widgetComponentFactory = [](Widget* _owner) -> WidgetComponent* { return _owner->AddComponent<ImageWidgetComponent>(RectangleShapeData()); };
		AddShapeProperties<ImageWidgetComponent>(_info);
	}

	{
		ClassInfo& _info = Describe("LabelWidgetComponent", "WidgetComponent");
		_info.widgetComponentFactory = [](Widget* _owner) -> WidgetComponent* { return _owner->AddComponent<LabelWidgetComponent>(TextData()); };
		AddLabelProperties<LabelWidgetComponent>(_info);
	}

	{
		ClassInfo& _info = Describe("ButtonWidgetComponent", "WidgetComponent");
		_info.AddProperty<ButtonWidgetComponent, EventList>("onPress", &ButtonWidgetComponent::onPressCalls).Tooltip("Functions called when the mouse button is pressed on it.");
		_info.AddProperty<ButtonWidgetComponent, EventList>("onRelease", &ButtonWidgetComponent::onReleaseCalls).Tooltip("Functions called when the mouse button is released on it (a click).");
		_info.AddProperty<ButtonWidgetComponent, EventList>("onHover", &ButtonWidgetComponent::onHoverCalls).Tooltip("Functions called when the mouse enters it.");
		_info.AddProperty<ButtonWidgetComponent, EventList>("onUnhover", &ButtonWidgetComponent::onUnhoverCalls).Tooltip("Functions called when the mouse leaves it.");
		_info.widgetComponentFactory = [](Widget* _owner) -> WidgetComponent*
		{
			if (!_owner->GetComponent<ImageWidgetComponent>())
			{
				LOG_WARNING("ButtonWidgetComponent needs an ImageWidgetComponent on the same widget");
				return nullptr;
			}
			return _owner->AddComponent<ButtonWidgetComponent>();
		};
	}

	}
}
