#pragma once

namespace Krampus
{
	template<typename Base> class InputRegistry;

	/// <summary>
	/// Visits the parameters of a trigger or modifier: the same code reads them from a file, writes them and shows them in
	/// the editor. A number is clamped to [min, max] when it is set (a value that is not finite is refused).
	/// </summary>
	class InputParamVisitor
	{
	public:
		virtual ~InputParamVisitor() = default;
		virtual void FloatParam(const char* _name, const char* _tooltip, Float& _value, const Float _min, const Float _max) = 0;
		virtual void IntParam(const char* _name, const char* _tooltip, int& _value, const int _min, const int _max) = 0;
		virtual void BoolParam(const char* _name, const char* _tooltip, Bool& _value) = 0;
		/// <summary>A name or a list of names ("Jump, Dash"): actions, inputs, a curve...</summary>
		virtual void TextParam(const char* _name, const char* _tooltip, std::string& _value) = 0;
	};

	/// <summary>
	/// What triggers and modifiers share: their kind (the name they were registered with) and their parameters.
	/// The object is the configuration only (shared by every player); what changes while playing is in a per-player memory.
	/// </summary>
	class InputExtension
	{
	public:
		virtual ~InputExtension() = default;

		/// <summary>The name of its kind ("Hold", "DeadZone"...), as registered.</summary>
		[[nodiscard]] const std::string& GetKindName() const { return kindName; }

		/// <returns>A new object of the same kind with the default parameters (from its registry).</returns>
		[[nodiscard]] virtual std::unique_ptr<InputExtension> CreateDefault() const = 0;

		/// <summary>Lists the parameters (override: call the visitor once per parameter, in the same order every time).</summary>
		virtual void VisitParams(InputParamVisitor&) { }

		/// <returns>" | time=0.5 | oneShot=true": the parameters that differ from a new object of the same kind.</returns>
		[[nodiscard]] std::string EncodeParams() const;
		/// <summary>Reads "time=0.5" parts. Unknown or bad ones go to _warnings.</summary>
		void ParseParams(const std::vector<std::string>& _parts, std::vector<std::string>* _warnings);
		/// <returns>Every parameter as text, by name (for comparing two objects and for the editor).</returns>
		[[nodiscard]] std::vector<std::pair<std::string, std::string>> GetParamTexts() const;

	private:
		std::string		kindName;
		template<typename> friend class InputRegistry;
	};

	/// <summary>
	/// The kinds of a family of extensions (triggers, modifiers) by name, built in or added by a script or a plugin with
	/// KRAMPUS_INPUT_TRIGGER / KRAMPUS_INPUT_MODIFIER. The registry lives in the module (the DLL in the editor): a hot reload
	/// builds it again with the new code and the assets are read again, so no object of an unloaded DLL survives.
	/// </summary>
	template<typename Base>
	class InputRegistry
	{
	public:
		struct Entry
		{
			std::string								name;
			std::string								tooltip;
			std::function<std::unique_ptr<Base>()>	create;
		};

		/// <summary>Adds a kind. A kind of a script or plugin with the name of a built-in one replaces it.</summary>
		static void Register(const std::string& _name, const std::string& _tooltip, std::function<std::unique_ptr<Base>()> _create, const Bool _builtIn = false)
		{
			for (Entry& _entry : Entries())
				if (_entry.name == _name)
				{
					if (!_builtIn) _entry = Entry{ _name, _tooltip, std::move(_create) };
					return;
				}
			Entries().push_back(Entry{ _name, _tooltip, std::move(_create) });
		}

		/// <returns>A new object of this kind with its default parameters, or nullptr for an unknown kind.</returns>
		static std::unique_ptr<Base> Create(const std::string& _name)
		{
			for (const Entry& _entry : All())
				if (_entry.name == _name)
				{
					std::unique_ptr<Base> _object = _entry.create();
					if (_object) _object->kindName = _entry.name;
					return _object;
				}
			return nullptr;
		}

		static const std::vector<Entry>& All()
		{
			static const bool _builtIns = (Base::RegisterBuiltIns(), true);
			(void)_builtIns;
			return Entries();
		}

	private:
		static std::vector<Entry>& Entries() { static std::vector<Entry> _entries; return _entries; }
	};

}
