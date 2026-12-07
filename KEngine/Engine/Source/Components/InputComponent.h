#pragma once
#include "Component.h"
#include "Reflection/EventList.h"
#include "Input/InputPlayer.h"

namespace Krampus
{

	/// <summary>
	/// Component that facilitates binding actor methods and callbacks to input manager events.
	/// </summary>
	class InputComponent : public Component
	{
		std::vector<Event<>::ListenerHandle>			handlesVoid;
		std::vector<Event<Float>::ListenerHandle>		handlesFloat;
		std::vector<Event<FVector2>::ListenerHandle>	handlesFVector2;
		std::vector<Event<IVector2>::ListenerHandle>	handlesIVector2;
		std::vector<Event<>::ListenerHandle>			bindingHandles;	// the events of bindings
		std::vector<Event<const InputActionEventData&>::ListenerHandle>	actionHandles;	// BindAction
		std::vector<Event<const InputActionEventData&>::ListenerHandle>	actionBindingHandles;	// the action bindings
		InputPlayer*									contextPlayer	= nullptr;	// the player that got the contexts (outlives the level)
		std::vector<std::string>						acquiredContexts;

		template<typename> struct CallbackArg;
		template<typename R> struct CallbackArg<std::function<R()>> { using Type = void; };
		template<typename R, typename A> struct CallbackArg<std::function<R(A)>> { using Type = std::decay_t<A>; };

		void BindActionData(const std::string& _action, InputTriggerEvent _event, std::function<void(const InputActionEventData&)> _callback);
		void ReleaseContexts();

	public:

		/// <summary>
		/// Constructs an InputComponent attached to the specified actor.
		/// </summary>
		/// <param name="_owner">Pointer to owning Actor.</param>
		InputComponent(Actor* _owner);
		~InputComponent() override;

		/// <summary>Input contexts (Content/Input, comma separated) the player gets while this component plays: added at
		/// BeginPlay, removed when it is destroyed (another component that holds the same context keeps it).</summary>
		std::string		contexts;
		/// <summary>The local player whose actions this component listens to (0 in a solo game).</summary>
		int				playerIndex	= 0;

		void BeginPlay() override;
		void BeginDestroy() override;

		/// <returns>The local player of playerIndex.</returns>
		[[nodiscard]] InputPlayer& GetPlayer() const;

		/// <summary>
		/// Calls _callback when the action (Content/Input/Name.kinputaction) has the event, while this component is active.
		/// The callback takes nothing, a Bool, a Float, an FVector2 (the action's value) or const InputActionEventData&.
		/// Unbound when the component is destroyed. BindAction("Jump", InputTriggerEvent::Started, [this]() { Jump(); });
		/// </summary>
		template<typename F>
		void BindAction(const std::string& _action, const InputTriggerEvent _event, F _callback)
		{
			using A = typename CallbackArg<decltype(std::function{ _callback })>::Type;
			static_assert(std::is_void_v<A> || std::is_same_v<A, InputActionEventData> || std::is_same_v<A, Bool>
				|| std::is_same_v<A, Float> || std::is_same_v<A, FVector2>, "BindAction: the callback takes nothing, Bool, Float, FVector2 or const InputActionEventData&");
			BindActionData(_action, _event, [_callback](const InputActionEventData& _data) mutable
				{
					if constexpr (std::is_void_v<A>) _callback();
					else if constexpr (std::is_same_v<A, InputActionEventData>) _callback(_data);
					else _callback(_data.value.Get<A>());
				});
		}

		/// <summary>BindAction with a member function: BindAction("Move", InputTriggerEvent::Triggered, this, &Player::Move).</summary>
		template<typename T, typename R, typename... A>
		void BindAction(const std::string& _action, const InputTriggerEvent _event, T* _instance, R(T::*_function)(A...))
		{
			BindAction(_action, _event, std::function<R(A...)>([_instance, _function](A... _args) { return (_instance->*_function)(_args...); }));
		}
		template<typename T, typename R, typename... A>
		void BindAction(const std::string& _action, const InputTriggerEvent _event, const T* _instance, R(T::*_function)(A...) const)
		{
			BindAction(_action, _event, std::function<R(A...)>([_instance, _function](A... _args) { return (_instance->*_function)(_args...); }));
		}

		/// <summary>Removes every BindAction of this component (not the bindings of the Inspector).</summary>
		void UnbindActions() { actionHandles.clear(); }

		/// <summary>The source of a binding on an action ("Action:Jump:Started") and back. False: not an action source.</summary>
		static std::string ActionSource(const std::string& _action, InputTriggerEvent _event);
		static bool ParseActionSource(const std::string& _source, std::string& _action, InputTriggerEvent& _event);
		/// <summary>
		/// One input event ("A.Press", "MouseWheelScroll"...) or action event ("Action:Jump:Started") and the functions to call when
		/// it happens (chosen in the Inspector). For an action, calls with useEventValue get the action's value.
		/// </summary>
		struct Binding
		{
			std::string		source;
			EventList		calls;
		};

		/// <summary>
		/// The input events this component reacts to. Call ApplyBindings after changing the list.
		/// </summary>
		std::vector<Binding>	bindings;

		/// <summary>(Re)subscribes to the input events of bindings. The functions are called only while enabled is true.</summary>
		void ApplyBindings();

		/// <summary>The bindings written as one string (saved in scenes) and back.</summary>
		static std::string EncodeBindings(const std::vector<Binding>& _bindings);
		static std::vector<Binding> DecodeBindings(const std::string& _text);


		/// <summary>
		/// Binds a parameterless callback function to an Event.
		/// </summary>
		/// <param name="_event">Pointer to the Event.</param>
		/// <param name="_callback">Function callback to invoke.</param>
		/// <param name="_once">Whether the callback should be invoked only once.</param>
		void Bind(Event<>* _event, std::function<void()> _callback, const Bool& _once = false);

		/// <summary>
		/// Binds a Float-parameter callback function to an Event.
		/// </summary>
		/// <param name="_event">Pointer to the Event.</param>
		/// <param name="_callback">Function callback to invoke.</param>
		/// <param name="_once">Whether the callback should be invoked only once.</param>
		void Bind(Event<Float>* _event, std::function<void(Float)> _callback, const Bool& _once = false);

		/// <summary>
		/// Binds an FVector2-parameter callback function to an Event.
		/// </summary>
		/// <param name="_event">Pointer to the Event.</param>
		/// <param name="_callback">Function callback to invoke.</param>
		/// <param name="_once">Whether the callback should be invoked only once.</param>
		void Bind(Event<FVector2>* _event, std::function<void(FVector2)> _callback, const Bool& _once = false);

		/// <summary>
		/// Binds an IVector2-parameter callback function to an Event.
		/// </summary>
		/// <param name="_event">Pointer to the Event.</param>
		/// <param name="_callback">Function callback to invoke.</param>
		/// <param name="_once">Whether the callback should be invoked only once.</param>
		void Bind(Event<IVector2>* _event, std::function<void(IVector2)> _callback, const Bool& _once = false);

		/// <summary>
		/// Binds a member function without parameters to an Event.
		/// </summary>
		/// <typeparam name="T">Class type owning the member function.</typeparam>
		/// <typeparam name="MemFn">Member function pointer type.</typeparam>
		/// <param name="_event">Pointer to the Event.</param>
		/// <param name="_instance">Pointer to the object instance.</param>
		/// <param name="_memFn">Pointer to the member function.</param>
		/// <param name="_once">Whether the callback should trigger only once.</param>
		template<typename T, typename MemFn>
		void Bind(Event<>* _event, T* _instance, MemFn _memFn, const Bool& _once = false)
		{
			Bind(_event, [_instance, _memFn]() { std::invoke(_memFn, _instance); }, _once);
		}

		/// <summary>
		/// Binds a member function with a float parameter to an Event.
		/// </summary>
		/// <typeparam name="T">Class type owning the member function.</typeparam>
		/// <typeparam name="MemFn">Member function pointer type.</typeparam>
		/// <param name="_event">Pointer to the Event.</param>
		/// <param name="_instance">Pointer to the object instance.</param>
		/// <param name="_memFn">Pointer to the member function.</param>
		/// <param name="_once">Whether the callback should trigger only once.</param>
		template<typename T, typename MemFn>
		void Bind(Event<float>* _event, T* _instance, MemFn _memFn, const Bool& _once = false)
		{
			Bind(_event, [_instance, _memFn](float _arg) { std::invoke(_memFn, _instance, _arg); }, _once);
		}

		/// <summary>
		/// Binds a member function with an FVector2 parameter to an Event.
		/// </summary>
		/// <typeparam name="T">Class type owning the member function.</typeparam>
		/// <typeparam name="MemFn">Member function pointer type.</typeparam>
		/// <param name="_event">Pointer to the Event.</param>
		/// <param name="_instance">Pointer to the object instance.</param>
		/// <param name="_memFn">Pointer to the member function.</param>
		/// <param name="_once">Whether the callback should trigger only once.</param>
		template<typename T, typename MemFn>
		void Bind(Event<FVector2>* _event, T* _instance, MemFn _memFn, const Bool& _once = false)
		{
			Bind(_event, [_instance, _memFn](FVector2 _arg) { std::invoke(_memFn, _instance, _arg); }, _once);
		}

		/// <summary>
		/// Binds a member function with an IVector2 parameter to an Event.
		/// </summary>
		/// <typeparam name="T">Class type owning the member function.</typeparam>
		/// <typeparam name="MemFn">Member function pointer type.</typeparam>
		/// <param name="_event">Pointer to the Event.</param>
		/// <param name="_instance">Pointer to the object instance.</param>
		/// <param name="_memFn">Pointer to the member function.</param>
		/// <param name="_once">Whether the callback should trigger only once.</param>
		template<typename T, typename MemFn>
		void Bind(Event<IVector2>* _event, T* _instance, MemFn _memFn, const Bool& _once = false)
		{
			Bind(_event, [_instance, _memFn](IVector2 _arg) { std::invoke(_memFn, _instance, _arg); }, _once);
		}

		/// <summary>
		/// Returns a string representation of the component.
		/// </summary>
		/// <returns>String representation.</returns>
		std::string ToString() const override;
	};

}
