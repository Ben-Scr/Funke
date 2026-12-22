#pragma once
#include <string>
#include <vector>

namespace Funke {
	struct FunkeProject;
}

namespace Funke::Cli {

	// Checks Data Asset and script field values against the field types of the project's built C# scripts, with the
	// parsers the game uses. Starts the .NET runtime and loads the game assembly; creates no script instance.
	class ScriptFieldChecks {
	public:
		struct Issue {
			std::string Kind; // "error", "warning", "unsupported", or "asset": Text is an asset reference to look up
			std::string At;   // "" or the place inside the value, e.g. "[2].Count"
			std::string Text;
		};
		struct Result {
			bool ClassFound = false;
			bool FieldFound = false;
			std::vector<Issue> Issues;
		};

		explicit ScriptFieldChecks(const FunkeProject& project);
		ScriptFieldChecks(const ScriptFieldChecks&) = delete;
		ScriptFieldChecks& operator=(const ScriptFieldChecks&) = delete;

		// Why no value can be checked (scripts not built, or changed since); empty when Check works.
		const std::string& GetUnavailableReason() const { return m_UnavailableReason; }
		Result Check(const std::string& className, const std::string& field, const std::string& value, bool dataAsset) const;

	private:
		using CheckFieldFn = const char* (*)(const char* className, const char* field, const char* value, int dataAsset);
		CheckFieldFn m_Check = nullptr;
		std::string m_UnavailableReason;
	};

} // namespace Funke::Cli
