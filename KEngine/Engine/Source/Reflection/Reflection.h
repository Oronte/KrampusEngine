#pragma once
#include "GameFramework/Level.h"
#include "Reflection/EventList.h"
#include "GameplayTags/GameplayTag.h"
#include "Curves/CurveAssets.h"
#include "Reflection/ClassDefaults.h"

// Reflection for the editor and for scenes (.ka7). Usage, in the header of an Actor or Component:
//
//   class Spinner : public Actor
//   {
//       KACTOR(Spinner, Actor)                           // registers the class (KCLASS for a component)
//   public:
//       Spinner(Level* _level);
//       KPROPERTY(Float, speed) = 90.f;                  // shown in the Inspector, saved in scenes
//       KPROPERTY_RANGE(Float, health, 0.f, 100.f) = 100.f;
//       KPROPERTY_READONLY(Int, kills) = 0;              // shown but not editable
//       KPROPERTY(Actor*, target) = nullptr;             // another actor of the scene, picked in the Inspector
//       KPROPERTY(SpriteComponent*, sprite) = nullptr;   // a component of an actor of the scene
//   };
//
// Supported types: bool, int, float, String (std::string), FVector2, Color, CurveFloat, CurveVector, CurveLinearColor (curves of Content/Curves: curve.GetFloatValue(time)...).
// References: a pointer to Actor, Component or any class derived from them (include its header). Only objects of that class can be
// picked; the scene saves which one it is and finds it again when it loads; the pointer becomes nullptr when its target is destroyed.
// Components that scenes and the editor can add by name use KCOMPONENT(Class, Parent) with a public constructor Class(Actor*).
// KPROPERTY leaves the following members public, like a Unity public field.

namespace Krampus
{

	enum class PropertyType : std::uint8_t
	{
		Bool,
		Int,
		Float,
		String,
		Vector2,
		Color,
		Flags,		// stored as an int: one bit per name in PropertyInfo::flagNames, shown as check boxes
		Enum,		// stored as an int: index in PropertyInfo::flagNames, shown as a drop-down list
		Texture,	// stored as a string ("Folder/Name.png", relative to Content/Textures), picked from a list of pictures
		Font,		// stored as a string ("Folder/Name.ttf", relative to Content/Fonts), picked from a list
		Sound,		// stored as a string ("Folder/Name.mp3", relative to Content/Audio, empty = none), picked from a list
		Scene,		// stored as a string (name of a scene of Content/Scenes, without .ka7), picked from a list
		Events,		// stored as a string (EventList::Encode), edited as a list of function calls
		InputBindings,	// stored as a string (InputComponent::EncodeBindings): input events and their function calls
		MessageBindings,	// the same, but the names are network messages typed by the user
		GameplayTag,		// stored as a string ("Status.Debuff.Burning", empty = None), picked from the tags of the project (Tools > Gameplay Tags)
		GameplayTagContainer,	// stored as a string ("A.B;C.D"), several tags picked from the project tags
		GameplayTagQuery,	// stored as a string ("all=A;B|any=C|none=D"): all of, any of, none of
		Shape,			// stored as a string (name of a shape of Content/Shapes, without .kshape), picked from a list, edited in the Shape Editor
		ActorRef,		// a pointer to an actor of the level, stored as a string (Reflection::EncodeReference): see PropertyInfo::getObject
		ComponentRef,	// a pointer to a component of an actor of the level, stored the same way
		Curve,			// a CurveFloat: stored as a string (name of a curve of Content/Curves, without .kcurve), picked from a list, edited in the Curve Editor
		CurveVector,	// a CurveVector: stored the same way, only Vector curves are listed
		CurveColor,		// a CurveLinearColor: stored the same way, only LinearColor curves are listed
		InputContexts,	// stored as a string ("Gameplay, Menu"): input contexts of Content/Input, picked from a list
		Asset,			// stored as a string: name of a file of Content without extension, of the kind flagNames[0] (".kanim"), picked from a list
		Array			// a std::vector: stored as a string (Reflection::EncodeList of each element's text), elements of PropertyInfo::elementType
	};

	/// <summary>
	/// One reflected member: its name, type, and type-erased access. Objects are passed as IGameObject*,
	/// the common base of Actor and Component, so the cast to the owning class is always correct.
	/// </summary>
	/// <summary>When a change of a setting takes effect (shown by the Settings window).</summary>
	enum class SettingApply
	{
		Immediate,		// at once, while it is edited
		OnRelease,		// when the slider or the field is let go (costly to apply on every frame of a drag)
		Restart,		// saved now, used the next time the game or the editor starts
	};

	/// <summary>The control a property is edited with, when the one its type gives is not the right one.</summary>
	enum class PropertyWidget : std::uint8_t
	{
		Default,	// by type: a slider for a number with min < max, a drag field otherwise, a one-line text field
		Slider,		// a number: a slider from min to max (needs min < max)
		Drag,		// a number: a drag field even with limits (min / max still clamp it)
		Multiline,	// a String: a text box of several lines
	};

	/// <summary>What a property's validation found: nothing (text empty), a warning, or an error. Shown under the property.</summary>
	struct PropertyCheck
	{
		std::string	text;				// empty: the value is fine
		bool		warning	= false;	// true: a warning (it works, but probably not as wanted); false: an error
	};

	struct PropertyInfo
	{
		std::string													name;
		PropertyType												type		= PropertyType::Float;
		std::function<PropertyValue(IGameObject*)>					get;
		std::function<void(IGameObject*, const PropertyValue&)>		set;
		float														min			= 0.f;	// min == max: no limit
		float														max			= 0.f;
		bool														readOnly	= false;
		std::vector<std::string>									flagNames;	// for Flags: name of bit 0, bit 1... ; for Enum: name of value 0, 1...
		std::function<bool(IGameObject*)>							visible;	// empty: always shown; else the Inspector hides the property when it returns false (the value is still saved)
		std::string													tooltip;	// shown when the mouse is over the property in the Inspector / Settings (English)
		// How the Inspector and the Settings window show it.
		std::string													category;	// "Body", "Body/Damping" (a sub-category after '/') ; empty: the first, unnamed group
		std::string													unit;		// "px", "s", "deg"... shown after the value
		std::string													keywords;	// other words the search finds it by ("fps framerate"), lower case, space separated
		SettingApply												apply		= SettingApply::Immediate;	// Settings only: when a change takes effect
		std::string													displayName;	// the name shown; empty: made from the C++ name (Reflection::DisplayNameOf)
		float														step		= 0.f;	// how much a drag pixel or an arrow changes a number; 0: by type
		int															precision	= -1;	// decimals shown for a float; -1: by type (3)
		PropertyWidget												widget		= PropertyWidget::Default;
		int															order		= 0;	// shown sorted by it in its category (then in declaration order)
		std::string													icon;		// the editor icon of its category or itself ("Rotate", "Sound"...: names of EditorIcons.h)
		std::function<bool(IGameObject*)>							editable;	// empty: always editable; else greyed (still shown) while it returns false
		std::function<PropertyCheck(IGameObject*)>					validate;	// empty: never wrong; else what is wrong with the value now

		// ActorRef and ComponentRef only: the pointer itself, the class it points to, and whether an object can be put in it.
		std::function<IGameObject*(IGameObject*)>					getObject;
		std::function<void(IGameObject*, IGameObject*)>				setObject;	// an object of another class is set as nullptr
		std::function<bool(IGameObject*)>							accepts;
		std::string													referenceClass;	// "Actor", "SpriteComponent"...

		// Array only: the type of its elements (min, max, step, unit... are the elements' ones). For an array of references, also the
		// pointers themselves (accepts and referenceClass are the elements').
		PropertyType												elementType	= PropertyType::Float;
		std::function<std::vector<IGameObject*>(IGameObject*)>		getObjects;
		std::function<void(IGameObject*, const std::vector<IGameObject*>&)>	setObjects;

		bool IsReference() const { return type == PropertyType::ActorRef || type == PropertyType::ComponentRef; }
		bool IsReferenceArray() const { return type == PropertyType::Array && (elementType == PropertyType::ActorRef || elementType == PropertyType::ComponentRef); }
		/// <summary>A reference or an array of references: read after every object of a scene exists, never in defaults or object assets.</summary>
		bool HasReferences() const { return IsReference() || IsReferenceArray(); }
	};

	/// <summary>
	/// A function the editor can call (KFUNCTION, or described in EngineClasses.cpp): its name and, if it takes one, the type of its argument.
	/// </summary>
	struct FunctionInfo
	{
		std::string														name;
		bool															hasArgument		= false;
		PropertyType													argumentType	= PropertyType::Bool;
		std::function<void(IGameObject*, const PropertyValue*)>			call;
	};

	/// <summary>
	/// What AddProperty / AddAccessor / AddReference return: the rest of the property's description, chained on the same line
	/// (_info.AddProperty<C, float>("radius", &C::radius, 0.f, 100.f).Tooltip("...").VisibleIf<C>(...)). Use it at once: the next
	/// Add* can move the property.
	/// </summary>
	struct PropertyBuilder
	{
		PropertyInfo& property;

		/// <summary>The help shown when the mouse is over the property in the Inspector / Settings (English). Every engine property has one.</summary>
		PropertyBuilder& Tooltip(std::string _text) { property.tooltip = std::move(_text); return *this; }
		/// <summary>The group it is shown in (Inspector, Settings window); "Body/Damping" for a sub-group.</summary>
		PropertyBuilder& Category(std::string _category) { property.category = std::move(_category); return *this; }
		/// <summary>Unit shown after the value ("px", "s", "deg"). Only shown: the value is not converted.</summary>
		PropertyBuilder& Unit(std::string _unit) { property.unit = std::move(_unit); return *this; }
		/// <summary>Other words the search finds it by, lower case, space separated.</summary>
		PropertyBuilder& Keywords(std::string _keywords) { property.keywords = std::move(_keywords); return *this; }
		/// <summary>The name shown instead of the one made from the C++ name.</summary>
		PropertyBuilder& DisplayName(std::string _name) { property.displayName = std::move(_name); return *this; }
		/// <summary>How much one pixel of drag (or one arrow press) changes the number.</summary>
		PropertyBuilder& Step(const float& _step) { property.step = _step; return *this; }
		/// <summary>Decimals shown for a float (the value keeps its full precision).</summary>
		PropertyBuilder& Precision(const int& _decimals) { property.precision = _decimals; return *this; }
		/// <summary>The control it is edited with (a slider, a drag field, a text box of several lines).</summary>
		PropertyBuilder& Widget(const PropertyWidget& _widget) { property.widget = _widget; return *this; }
		/// <summary>Its place in its category: lower first (default 0, then in declaration order).</summary>
		PropertyBuilder& Order(const int& _order) { property.order = _order; return *this; }
		/// <summary>The editor icon shown before it, or before its category when it is the first of it (a name of EditorIcons.h).</summary>
		PropertyBuilder& Icon(std::string _icon) { property.icon = std::move(_icon); return *this; }
		/// <summary>Only editable while _editable returns true: greyed otherwise, still shown and saved (a damping of a static body).</summary>
		template <typename Class>
		PropertyBuilder& EditIf(std::function<bool(Class&)> _editable)
		{
			property.editable = [_editable](IGameObject* _object) { return _editable(*static_cast<Class*>(_object)); };
			return *this;
		}
		/// <summary>
		/// What is wrong with the value, shown under it: return { } when fine, { "text" } for an error, { "text", true } for a warning.
		/// Never changes the value. Called while the property is drawn: keep it cheap, no side effect.
		/// </summary>
		template <typename Class>
		PropertyBuilder& Validate(std::function<PropertyCheck(Class&)> _validate)
		{
			property.validate = [_validate](IGameObject* _object) { return _validate(*static_cast<Class*>(_object)); };
			return *this;
		}
		/// <summary>Settings: when a change takes effect (default: at once).</summary>
		PropertyBuilder& Applied(const SettingApply& _apply) { property.apply = _apply; return *this; }
		/// <summary>How it is shown and saved: an int becomes Flags (check boxes named _names) or an Enum, a string a Texture, a Font...</summary>
		PropertyBuilder& Type(const PropertyType& _type, std::vector<std::string> _names = { })
		{
			if (property.type == PropertyType::Array) property.elementType = _type;	// KPROPERTY_AS(std::vector<String>, x, Texture): its elements
			else property.type = _type;
			property.flagNames = std::move(_names);
			return *this;
		}
		/// <summary>Only shown in the Inspector while _visible returns true (a radius only matters for a circle); still saved.</summary>
		template <typename Class>
		PropertyBuilder& VisibleIf(std::function<bool(Class&)> _visible)
		{
			property.visible = [_visible](IGameObject* _object) { return _visible(*static_cast<Class*>(_object)); };
			return *this;
		}
	};

	class ClassInfo;

	namespace Reflection
	{
		template <typename T>
		inline constexpr bool AlwaysFalse = false;

		/// <summary>The engine the event lists work for while one is being invoked (target "Game": open scene, quit).</summary>
		inline Engine*& CurrentEngine()
		{
			static Engine* _engine = nullptr;
			return _engine;
		}

		/// <summary>True for Actor*, Component* and pointers to their derived classes: a reference to another object of the level.</summary>
		template <typename T>
		inline constexpr bool IsReference = std::is_pointer_v<T>
			&& (std::is_base_of_v<Actor, std::remove_cv_t<std::remove_pointer_t<T>>> || std::is_base_of_v<Component, std::remove_cv_t<std::remove_pointer_t<T>>>);

		/// <summary>True for CurveFloat, CurveVector and CurveLinearColor: the name of a curve of Content/Curves.</summary>
		template <typename T>
		inline constexpr bool IsCurve = std::is_same_v<T, CurveFloat> || std::is_same_v<T, CurveVector> || std::is_same_v<T, CurveLinearColor>;

		/// <summary>
		/// What a scene saves for a reference: "" (nullptr), "<actor id>" for an actor, "<actor id>/<ComponentClass>" for a component.
		/// </summary>
		std::string EncodeReference(IGameObject* _target);

		/// <summary>
		/// The object EncodeReference gave _text for, in the level of _context (the object that holds the reference). nullptr when it is
		/// not there (yet: a scene sets its references once all its actors are spawned).
		/// </summary>
		IGameObject* ResolveReference(IGameObject* _context, const std::string& _text);

		/// <summary>The name of a C++ type without namespace ("SpriteComponent").</summary>
		std::string TypeName(const std::type_info& _type);

		/// <summary>
		/// The group of a class in Add Component: its category, else "Plugins" for a class declared in Plugins/, "Gameplay" for a
		/// script (Content/Scripts), "Other" for the rest.
		/// </summary>
		std::string CategoryOf(const ClassInfo& _class);

		/// <summary>
		/// A C++ name as words: "gravityScale" -> "Gravity Scale", "useCCD" -> "Use CCD", "max_speed" -> "Max Speed", "is2D" -> "Is 2D".
		/// </summary>
		std::string ReadableName(const std::string& _name);

		/// <summary>The name a property is shown with: its DisplayName, else ReadableName of its C++ name.</summary>
		inline std::string DisplayNameOf(const PropertyInfo& _property)
		{
			return _property.displayName.empty() ? ReadableName(_property.name) : _property.displayName;
		}

		/// <summary>std::vector<E>: an Array property (E: bool, int, float, std::string, FVector2, Color, or a pointer to an actor / component).</summary>
		template <typename T> struct ArrayTraits : std::false_type { };
		template <typename E, typename A> struct ArrayTraits<std::vector<E, A>> : std::true_type { using Element = E; };
		template <typename T>
		inline constexpr bool IsArray = ArrayTraits<T>::value;

		/// <summary>The text of a list: each element followed by ';' ("a;b;"; "" = no element), '\\' and ';' escaped by '\\'.</summary>
		std::string EncodeList(const std::vector<std::string>& _elements);
		std::vector<std::string> DecodeList(const std::string& _text);

		/// <summary>The text of one element of an array (exact for floats), and back. A reference element is its EncodeReference text.</summary>
		std::string ElementText(const PropertyValue& _value);
		/// <returns>The element of type _type the text gives (its default value when the text is not one).</returns>
		PropertyValue ElementValue(const PropertyType& _type, const std::string& _text);

		template <typename T>
		constexpr PropertyType TypeOf()
		{
			static_assert(!std::is_base_of_v<IGameObject, T>, "KPROPERTY: an actor or a component is reflected as a pointer: KPROPERTY(Actor*, name) = nullptr;");
			if constexpr (IsReference<T>)
				return std::is_base_of_v<Actor, std::remove_cv_t<std::remove_pointer_t<T>>> ? PropertyType::ActorRef : PropertyType::ComponentRef;
			else if constexpr (std::is_same_v<T, bool>)									return PropertyType::Bool;
			else if constexpr (std::is_same_v<T, int>)								return PropertyType::Int;
			else if constexpr (std::is_same_v<T, float>)								return PropertyType::Float;
			else if constexpr (std::is_same_v<T, std::string>)							return PropertyType::String;
			else if constexpr (std::is_same_v<T, FVector2>)								return PropertyType::Vector2;
			else if constexpr (std::is_same_v<T, Color>)								return PropertyType::Color;
			else if constexpr (std::is_same_v<T, EventList>)							return PropertyType::Events;
			else if constexpr (std::is_same_v<T, GameplayTag>)						return PropertyType::GameplayTag;
			else if constexpr (std::is_same_v<T, GameplayTagContainer>)				return PropertyType::GameplayTagContainer;
			else if constexpr (std::is_same_v<T, GameplayTagQuery>)					return PropertyType::GameplayTagQuery;
			else if constexpr (IsCurve<T>)									return T::TYPE == CurveType::Float ? PropertyType::Curve : T::TYPE == CurveType::Vector ? PropertyType::CurveVector : PropertyType::CurveColor;
			else if constexpr (IsArray<T>)
			{
				using E = typename ArrayTraits<T>::Element;
				static_assert(IsReference<E> || std::is_same_v<E, bool> || std::is_same_v<E, int> || std::is_same_v<E, float> || std::is_same_v<E, std::string>
					|| std::is_same_v<E, FVector2> || std::is_same_v<E, Color>,
					"KPROPERTY: a std::vector holds bool, int, float, std::string, FVector2, Color or pointers to actors / components");
				return PropertyType::Array;
			}
			else static_assert(AlwaysFalse<T>, "KPROPERTY: unsupported type");
		}

		/// <returns>The type of the elements of an array type, else T's own type.</returns>
		template <typename T>
		constexpr PropertyType ElementTypeOf()
		{
			if constexpr (IsArray<T>) return TypeOf<typename ArrayTraits<T>::Element>();
			else return TypeOf<T>();
		}

		template <typename T>
		PropertyValue ToValue(const T& _value)
		{
			if constexpr (std::is_same_v<T, EventList>)			return _value.Encode();
			else if constexpr (std::is_same_v<T, GameplayTag>)	return _value.GetName();
			else if constexpr (std::is_same_v<T, GameplayTagContainer> || std::is_same_v<T, GameplayTagQuery>)	return _value.Encode();
			else if constexpr (IsCurve<T>)					return _value.name;
			else if constexpr (IsArray<T>)
			{
				static_assert(!IsReference<typename ArrayTraits<T>::Element>, "an array of references is reflected by AddProperty only (KPROPERTY)");
				std::vector<std::string> _texts;
				_texts.reserve(_value.size());
				for (const auto& _element : _value) _texts.push_back(ElementText(PropertyValue(static_cast<typename ArrayTraits<T>::Element>(_element))));	// the cast: std::vector<bool> gives proxies
				return EncodeList(_texts);
			}
			else											return _value;
		}

		template <typename T>
		T FromValue(const PropertyValue& _value)
		{
			if constexpr (std::is_same_v<T, EventList>)						return EventList::Decode(std::get<std::string>(_value));
			else if constexpr (std::is_same_v<T, GameplayTag>)				return GameplayTag::Request(std::get<std::string>(_value));
			else if constexpr (std::is_same_v<T, GameplayTagContainer>)		return GameplayTagContainer::Decode(std::get<std::string>(_value));
			else if constexpr (std::is_same_v<T, GameplayTagQuery>)			return GameplayTagQuery::Decode(std::get<std::string>(_value));
			else if constexpr (IsCurve<T>)							return T{ std::get<std::string>(_value) };
			else if constexpr (IsArray<T>)
			{
				using E = typename ArrayTraits<T>::Element;
				T _result;
				const std::string* _text = std::get_if<std::string>(&_value);
				if (!_text) return _result;
				for (const std::string& _element : DecodeList(*_text))
					_result.push_back(std::get<E>(ElementValue(TypeOf<E>(), _element)));
				return _result;
			}
			else															return std::get<T>(_value);
		}
	}

	/// <summary>
	/// What the registry knows about a class: its parent, its reflected members and, for actors, how to spawn it.
	/// </summary>
	class ClassInfo
	{
		mutable bool											built		= false;
		mutable std::vector<PropertyInfo>						properties;
		mutable std::vector<FunctionInfo>						functions;

		void Build() const;
		std::vector<void(*)(ClassInfo&)>						declarers;	// one per KPROPERTY, run on first use

	public:
		std::string												name;
		std::string												parentName;
		// How the editor presents the class (Add Component, Inspector header): KCLASSMETA for scripts, EngineClassesCategories.cpp for the engine.
		std::string												category;		// "Rendering", "Physics"... ; empty: Reflection::CategoryOf decides
		std::string												description;	// one short sentence (English)
		std::string												icon;			// a name of EditorIcons.h ("Sprite", "Sound")
		std::string												keywords;		// other words a search finds it by ("rigidbody collider"), lower case
		std::string												sourceFile;		// the file that declared it with KCLASS (absolute, '/'), empty for the engine's described classes
		std::function<Actor*(Level*)>							factory;					// set for actors only
		std::function<Component*(Actor*)>						componentFactory;			// set for actor components
		std::function<Widget*(Level*)>							widgetFactory;				// set for HUD widgets
		std::function<WidgetComponent*(Widget*)>				widgetComponentFactory;		// set for widget components

		/// <summary>
		/// Reflects a value that is not a plain member: read and written through functions (Get/Set methods of the engine classes).
		/// T must be bool, int, float, std::string, FVector2 or Color.
		/// </summary>
		template <typename Class, typename T>
		PropertyBuilder AddAccessor(const char* _name, std::function<T(Class&)> _get, std::function<void(Class&, const T&)> _set,
			float _min = 0.f, float _max = 0.f, bool _readOnly = false)
		{
			if constexpr (Reflection::IsReference<T>)
			{
				using Target = std::remove_cv_t<std::remove_pointer_t<T>>;
				return AddReference<Class, Target>(_name,
					[_get](Class& _object) -> Target* { return _get(_object); },
					[_set](Class& _object, Target* _target) { _set(_object, _target); }, _readOnly);
			}
			else
			{
				PropertyInfo _property;
				_property.name = _name;
				_property.type = Reflection::TypeOf<T>();
				_property.min = _min;
				_property.max = _max;
				_property.readOnly = _readOnly;
				_property.elementType = Reflection::ElementTypeOf<T>();
				_property.get = [_get](IGameObject* _object)
				{
					return Reflection::ToValue<T>(_get(*static_cast<Class*>(_object)));
				};
				_property.set = [_set](IGameObject* _object, const PropertyValue& _value)
				{
					_set(*static_cast<Class*>(_object), Reflection::FromValue<T>(_value));
				};
				properties.push_back(std::move(_property));
				return { properties.back() };
			}
		}

		/// <summary>
		/// The help of a property declared by this class (not by its parents). False when this class has no property of that name.
		/// Used by KTOOLTIP, and by an engine class that changes the tooltip of a shared helper's property.
		/// </summary>
		bool SetPropertyTooltip(const std::string& _name, std::string _text, const bool _onlyIfEmpty = false)
		{
			for (PropertyInfo& _property : properties)
				if (_property.name == _name)
				{
					if (!_onlyIfEmpty || _property.tooltip.empty()) _property.tooltip = std::move(_text);
					return true;
				}
			return false;
		}

		/// <returns>A property declared by this class (not by its parents), to complete its description (KMETA), or nullptr.</returns>
		PropertyInfo* FindOwnProperty(const std::string& _name)
		{
			for (PropertyInfo& _property : properties)
				if (_property.name == _name) return &_property;
			return nullptr;
		}

		/// <summary>True for a class with KPROPERTY / KFUNCTION / KTOOLTIP (a script, or a reflected editor class).</summary>
		bool HasDeclarers() const { return !declarers.empty(); }

		/// <summary>The properties declared by this class itself (GetProperties adds the parents' ones).</summary>
		const std::vector<PropertyInfo>& GetOwnProperties() const
		{
			Build();
			return properties;
		}

		/// <summary>
		/// Reflects a std::vector of pointers to other objects of the level (Target: Actor, Component or derived). Its value is the list
		/// (EncodeList) of the EncodeReference texts; getObjects / setObjects reach the pointers. A destroyed target leaves nullptr in its place.
		/// </summary>
		template <typename Class, typename Target, typename T>
		PropertyBuilder AddReferenceArray(const char* _name, T Class::* _member, bool _readOnly)
		{
			PropertyInfo _property;
			_property.name = _name;
			_property.type = PropertyType::Array;
			_property.elementType = std::is_base_of_v<Actor, Target> ? PropertyType::ActorRef : PropertyType::ComponentRef;
			_property.readOnly = _readOnly;
			_property.referenceClass = Reflection::TypeName(typeid(Target));
			_property.accepts = [](IGameObject* _object) { return dynamic_cast<Target*>(_object) != nullptr; };
			_property.getObjects = [_member](IGameObject* _object)
			{
				std::vector<IGameObject*> _objects;
				for (Target* _target : static_cast<Class*>(_object)->*_member) _objects.push_back(_target);
				return _objects;
			};
			_property.setObjects = [_member](IGameObject* _object, const std::vector<IGameObject*>& _targets)
			{
				T& _list = static_cast<Class*>(_object)->*_member;
				_list.clear();
				for (IGameObject* _target : _targets) _list.push_back(dynamic_cast<Target*>(_target));
			};
			_property.get = [_member](IGameObject* _object)
			{
				std::vector<std::string> _texts;
				for (Target* _target : static_cast<Class*>(_object)->*_member) _texts.push_back(Reflection::EncodeReference(_target));
				return PropertyValue(Reflection::EncodeList(_texts));
			};
			_property.set = [_member](IGameObject* _object, const PropertyValue& _value)
			{
				T& _list = static_cast<Class*>(_object)->*_member;
				_list.clear();
				if (const std::string* _text = std::get_if<std::string>(&_value))
					for (const std::string& _element : Reflection::DecodeList(*_text))
						_list.push_back(dynamic_cast<Target*>(Reflection::ResolveReference(_object, _element)));
			};
			properties.push_back(std::move(_property));
			return { properties.back() };
		}

		/// <summary>
		/// Reflects a pointer to another object of the level (Target: Actor, Component or a class derived from them).
		/// Its value is the text of Reflection::EncodeReference; getObject / setObject reach the pointer itself.
		/// </summary>
		template <typename Class, typename Target>
		PropertyBuilder AddReference(const char* _name, std::function<Target*(Class&)> _get, std::function<void(Class&, Target*)> _set, bool _readOnly = false)
		{
			PropertyInfo _property;
			_property.name = _name;
			_property.type = std::is_base_of_v<Actor, Target> ? PropertyType::ActorRef : PropertyType::ComponentRef;
			_property.readOnly = _readOnly;
			_property.referenceClass = Reflection::TypeName(typeid(Target));
			_property.accepts = [](IGameObject* _object) { return dynamic_cast<Target*>(_object) != nullptr; };
			_property.getObject = [_get](IGameObject* _object) -> IGameObject*
			{
				return _get(*static_cast<Class*>(_object));
			};
			_property.setObject = [_set](IGameObject* _object, IGameObject* _target)
			{
				_set(*static_cast<Class*>(_object), dynamic_cast<Target*>(_target));
			};
			_property.get = [_get](IGameObject* _object)
			{
				return PropertyValue(Reflection::EncodeReference(_get(*static_cast<Class*>(_object))));
			};
			_property.set = [_set](IGameObject* _object, const PropertyValue& _value)
			{
				const std::string* _text = std::get_if<std::string>(&_value);
				_set(*static_cast<Class*>(_object), _text ? dynamic_cast<Target*>(Reflection::ResolveReference(_object, *_text)) : nullptr);
			};
			properties.push_back(std::move(_property));
			return { properties.back() };
		}

		template <typename Class, typename T>
		PropertyBuilder AddProperty(const char* _name, T Class::* _member, float _min = 0.f, float _max = 0.f, bool _readOnly = false)
		{
			if constexpr (Reflection::IsReference<T>)
			{
				using Target = std::remove_cv_t<std::remove_pointer_t<T>>;
				return AddReference<Class, Target>(_name,
					[_member](Class& _object) -> Target* { return _object.*_member; },
					[_member](Class& _object, Target* _target) { _object.*_member = _target; }, _readOnly);
			}
			else if constexpr (Reflection::IsArray<T>)
			{
				if constexpr (Reflection::IsReference<typename Reflection::ArrayTraits<T>::Element>)
					return AddReferenceArray<Class, std::remove_cv_t<std::remove_pointer_t<typename Reflection::ArrayTraits<T>::Element>>>(_name, _member, _readOnly);
				else return AddValue<Class, T>(_name, _member, _min, _max, _readOnly);
			}
			else return AddValue<Class, T>(_name, _member, _min, _max, _readOnly);
		}

		/// <summary>A plain member (not a reference, not an array of references): AddProperty.</summary>
		template <typename Class, typename T>
		PropertyBuilder AddValue(const char* _name, T Class::* _member, float _min, float _max, bool _readOnly)
		{
			{
				PropertyInfo _property;
				_property.name = _name;
				_property.type = Reflection::TypeOf<T>();
				_property.elementType = Reflection::ElementTypeOf<T>();
				_property.min = _min;
				_property.max = _max;
				_property.readOnly = _readOnly;
				_property.get = [_member](IGameObject* _object)
				{
					return Reflection::ToValue<T>(static_cast<Class*>(_object)->*_member);
				};
				_property.set = [_member](IGameObject* _object, const PropertyValue& _value)
				{
					static_cast<Class*>(_object)->*_member = Reflection::FromValue<T>(_value);
				};
				properties.push_back(std::move(_property));
				return { properties.back() };
			}
		}

		void AddDeclarer(void(*_declare)(ClassInfo&))
		{
			declarers.push_back(_declare);
		}

		/// <summary>
		/// Reflected members of this class, parents' first.
		/// </summary>
		std::vector<const PropertyInfo*> GetProperties() const;

		/// <summary>
		/// Makes a function callable from the editor (event lists): no argument.
		/// </summary>
		template <typename Class>
		void AddFunction(const char* _name, std::function<void(Class&)> _call)
		{
			FunctionInfo _function;
			_function.name = _name;
			_function.call = [_call](IGameObject* _object, const PropertyValue*)
			{
				_call(*static_cast<Class*>(_object));
			};
			functions.push_back(std::move(_function));
		}

		/// <summary>
		/// Makes a function callable from the editor: one argument of type T (bool, int, float, std::string, FVector2 or Color).
		/// </summary>
		template <typename Class, typename T>
		void AddFunction(const char* _name, std::function<void(Class&, const T&)> _call)
		{
			static_assert(!Reflection::IsReference<T>, "KFUNCTION_ARG: an actor or a component cannot be an argument (give the function a KPROPERTY to read instead)");
			FunctionInfo _function;
			_function.name = _name;
			_function.hasArgument = true;
			_function.argumentType = Reflection::TypeOf<T>();
			_function.call = [_call](IGameObject* _object, const PropertyValue* _value)
			{
				if (_value) _call(*static_cast<Class*>(_object), Reflection::FromValue<T>(*_value));
			};
			functions.push_back(std::move(_function));
		}

		/// <summary>Changes how the argument of the last added function is edited (a string that is the name of a scene, for example).</summary>
		void SetLastFunctionArgumentType(const PropertyType& _type)
		{
			functions.back().argumentType = _type;
		}

		/// <summary>
		/// Functions of this class that event lists can call, parents' first.
		/// </summary>
		std::vector<const FunctionInfo*> GetFunctions() const;
	};

	namespace ClassDefaults
	{
		/// <returns>The default values of a class by property name (references left out), or nullptr when no object of it was made yet.</returns>
		const std::unordered_map<std::string, PropertyValue>* Find(const std::string& _class);
	}

	class ClassRegistry
	{
	public:
		static ClassInfo& FindOrAdd(const std::string& _name);

		/// <returns>The class, or nullptr. Namespaces in the name are ignored.</returns>
		static ClassInfo* Find(const std::string& _name);

		/// <returns>Every class that can be spawned by name, sorted by name.</returns>
		static std::vector<ClassInfo*> GetActorClasses();

		/// <returns>Every actor component that can be added by name, sorted by name.</returns>
		static std::vector<ClassInfo*> GetComponentClasses();

		/// <returns>Every HUD widget that can be created by name, sorted by name.</returns>
		static std::vector<ClassInfo*> GetWidgetClasses();

		/// <returns>Every widget component that can be added by name, sorted by name.</returns>
		static std::vector<ClassInfo*> GetWidgetComponentClasses();

		/// <returns>Every class described (engine, scripts, settings sections), sorted by name.</returns>
		static std::vector<ClassInfo*> GetAllClasses();
	};

	/// <returns>The name of the object's class without compiler decoration or namespace ("SpriteComponent").</returns>
	std::string ClassNameOf(const IGameObject& _object);

	/// <summary>
	/// Describes the classes of the engine itself (actors, components, widgets) in Reflection/EngineClasses.cpp.
	/// Called by the registry the first time it is used.
	/// </summary>
	void RegisterEngineClasses();

	// Static helpers used by the macros below.
	struct ClassRegistrar
	{
		ClassRegistrar(const char* _name, const char* _parentName, const char* _file = nullptr);
	};

	struct ClassMetaRegistrar
	{
		ClassMetaRegistrar(const char* _className, const char* _category, const char* _description = "", const char* _icon = "", const char* _keywords = "");
	};

	struct PropertyRegistrar
	{
		PropertyRegistrar(const char* _className, void(*_declare)(ClassInfo&));
	};

	struct ActorRegistrar
	{
		ActorRegistrar(const char* _className, Actor*(*_spawn)(Level*));
	};

	struct ComponentRegistrar
	{
		ComponentRegistrar(const char* _className, Component*(*_add)(Actor*));
	};

	struct WidgetRegistrar
	{
		WidgetRegistrar(const char* _className, Widget*(*_spawn)(Level*));
	};

	struct WidgetComponentRegistrar
	{
		WidgetComponentRegistrar(const char* _className, WidgetComponent*(*_add)(Widget*));
	};
}

// The checks run in a member function: the class is complete there, so that is_base_of can see its bases.
#define KCLASS(Class, Parent) \
public: \
	using ThisClass = Class; \
	static constexpr const char* KClassName = #Class; \
	const char* ClassName() const override { return KClassName; } \
private: \
	static inline ::Krampus::ClassRegistrar _KClassRegistrar{ #Class, #Parent, __FILE__ }; \
	static void _KCheckParent() \
	{ \
		static_assert(!std::is_same_v<Class, Parent>, "KCLASS/KACTOR/KCOMPONENT: a class cannot be its own parent (give it another name)"); \
		static_assert(std::is_base_of_v<Parent, Class>, "KCLASS/KACTOR/KCOMPONENT: the parent given must be a base class of this class"); \
	} \
public:

// For actors: also lets the editor and scenes create the class by name. Needs a public constructor Class(Level*).
#define KACTOR(Class, Parent) \
	KCLASS(Class, Parent) \
private: \
	static ::Krampus::Actor* _KSpawn(::Krampus::Level* _level) { return _level->SpawnActor<Class>(); } \
	static inline ::Krampus::ActorRegistrar _KActorRegistrar{ #Class, &_KSpawn }; \
public:

// For components: also lets scenes and the editor ("Add Component") create the class by name. Needs a public constructor Class(Actor*).
#define KCOMPONENT(Class, Parent) \
	KCLASS(Class, Parent) \
private: \
	static ::Krampus::Component* _KAddComponent(::Krampus::Actor* _owner) { return _owner->AddComponent<Class>(); } \
	static inline ::Krampus::ComponentRegistrar _KComponentRegistrar{ #Class, &_KAddComponent }; \
public:

// For HUD widgets: also lets scenes and the editor ("Add Widget") create the class by name. Needs a public constructor Class(Level*).
#define KWIDGET(Class, Parent) \
	KCLASS(Class, Parent) \
private: \
	static ::Krampus::Widget* _KSpawnWidget(::Krampus::Level* _level) { return _level->SpawnWidget<Class>(); } \
	static inline ::Krampus::WidgetRegistrar _KWidgetRegistrar{ #Class, &_KSpawnWidget }; \
public:

// For widget components: also lets scenes and the editor add the class by name. Needs a public constructor Class(Widget*).
#define KWIDGETCOMPONENT(Class, Parent) \
	KCLASS(Class, Parent) \
private: \
	static ::Krampus::WidgetComponent* _KAddWidgetComponent(::Krampus::Widget* _owner) { return _owner->AddComponent<Class>(); } \
	static inline ::Krampus::WidgetComponentRegistrar _KWidgetComponentRegistrar{ #Class, &_KAddWidgetComponent }; \
public:

#define KPROPERTY_IMPL(Type, Name, Min, Max, ReadOnly) \
private: \
	static void _KDeclare_##Name(::Krampus::ClassInfo& _info) { _info.AddProperty<ThisClass, Type>(#Name, &ThisClass::Name, Min, Max, ReadOnly); } \
	static inline ::Krampus::PropertyRegistrar _KPropertyRegistrar_##Name{ KClassName, &_KDeclare_##Name }; \
public: \
	Type Name

#define KPROPERTY(Type, Name)						KPROPERTY_IMPL(Type, Name, 0.f, 0.f, false)
#define KPROPERTY_RANGE(Type, Name, Min, Max)		KPROPERTY_IMPL(Type, Name, Min, Max, false)
#define KPROPERTY_READONLY(Type, Name)				KPROPERTY_IMPL(Type, Name, 0.f, 0.f, true)

// A string property edited with a picker instead of a text field: KPROPERTY_AS(String, nextLevel, Scene) = "Arena";
// Kind = a PropertyType (Scene, Texture, Font, Sound...).
#define KPROPERTY_AS(ValueType, Name, Kind) \
private: \
	static void _KDeclare_##Name(::Krampus::ClassInfo& _info) \
	{ \
		_info.AddProperty<ThisClass, ValueType>(#Name, &ThisClass::Name, 0.f, 0.f, false).Type(::Krampus::PropertyType::Kind); \
	} \
	static inline ::Krampus::PropertyRegistrar _KPropertyRegistrar_##Name{ KClassName, &_KDeclare_##Name }; \
public: \
	ValueType Name

// The help shown when the mouse is over a property in the Inspector. Put it after the KPROPERTY:
//   KPROPERTY(Float, speed) = 300.f;
//   KTOOLTIP(speed, "Pixels per second it runs at.");
#define KTOOLTIP(Name, Text) \
private: \
	static void _KDeclareTooltip_##Name(::Krampus::ClassInfo& _info) { _info.SetPropertyTooltip(#Name, Text); } \
	static inline ::Krampus::PropertyRegistrar _KTooltipRegistrar_##Name{ KClassName, &_KDeclareTooltip_##Name }; \
public:

// More about a KPROPERTY (settings: group, unit, search words, when it takes effect), chained like the engine's AddProperty.
// After the KPROPERTY: KMETA(uiScale, .Category("Interface").Applied(::Krampus::SettingApply::OnRelease));
#define KMETA(Name, Chain) private: 	static void _KDeclareMeta_##Name(::Krampus::ClassInfo& _info) 	{ 		::Krampus::PropertyInfo* _property = _info.FindOwnProperty(#Name); 		assert(_property && "KMETA: no KPROPERTY of that name declared before it"); 		if (_property) ::Krampus::PropertyBuilder{ *_property } Chain; 	} 	static inline ::Krampus::PropertyRegistrar _KMetaRegistrar_##Name{ KClassName, &_KDeclareMeta_##Name }; public:

// How Add Component presents the class (after KCOMPONENT / KCLASS): its group, one sentence, an icon of EditorIcons.h, search words.
// Only the group is required:  KCLASSMETA("Gameplay", "Spins its actor.", "Rotate", "turn rotate");
#define KCLASSMETA(...) \
private: \
	static inline ::Krampus::ClassMetaRegistrar _KClassMetaRegistrar{ KClassName, __VA_ARGS__ }; \
public:

// Makes a method callable from an event list in the editor (like a Unity event). Put it just before the method:
//   KFUNCTION(Explode) void Explode();                      // no argument
//   KFUNCTION_ARG(Float, TakeDamage) void TakeDamage(const Float& _amount);   // one argument: bool, int, float, std::string, FVector2, Color (or the engine types)
#define KFUNCTION(Name) \
private: \
	static void _KDeclareFunction_##Name(::Krampus::ClassInfo& _info) { _info.AddFunction<ThisClass>(#Name, [](ThisClass& _object) { _object.Name(); }); } \
	static inline ::Krampus::PropertyRegistrar _KFunctionRegistrar_##Name{ KClassName, &_KDeclareFunction_##Name }; \
public:

#define KFUNCTION_ARG(Type, Name) \
private: \
	static void _KDeclareFunction_##Name(::Krampus::ClassInfo& _info) { _info.AddFunction<ThisClass, Type>(#Name, [](ThisClass& _object, const Type& _value) { _object.Name(_value); }); } \
	static inline ::Krampus::PropertyRegistrar _KFunctionRegistrar_##Name{ KClassName, &_KDeclareFunction_##Name }; \
public:
