#pragma once
#include "EditorBridgeClient.hpp"
#include "Serialization/Json.hpp"

#include <filesystem>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

// `funke mcp`: a Model Context Protocol server (JSON-RPC 2.0, one message per line on stdio) whose
// tools drive a running editor through the Editor Bridge.
namespace Funke::Cli::Mcp {

	struct ToolOutput {
		Json::Value Content = Json::Value::MakeArray();
		bool IsError = false;
		// Sent as structuredContent when the client negotiated a protocol that has it; always an object.
		Json::Value Structured;
	};

	class ArgReader;

	struct Tool {
		std::string Name;
		std::string Title;
		std::string Description;
		Json::Value InputSchema;
		bool ReadOnly = false;
		// Tools that talk to an editor get the shared pid/project/timeoutSeconds arguments and a resolved editor.
		bool UsesEditor = true;
		std::function<ToolOutput(class Server&, ArgReader&, const EditorBridge::Instance*)> Run;
	};

	class Server {
	public:
		// defaultTarget picks the editor when a call names neither pid nor project.
		explicit Server(BridgeClient::Target defaultTarget);

		// One incoming line; the reply line, or nothing for notifications.
		std::optional<std::string> HandleLine(std::string_view line);

		const std::vector<Tool>& GetTools() const { return m_Tools; }

		// Helpers for tool implementations.
		ToolOutput Call(const EditorBridge::Instance& editor, const std::string& command, Json::Value args, int defaultTimeoutMs);
		int Timeout(int defaultMs) const;
		std::filesystem::path TempDirectory() const;
		const BridgeClient::Target& GetDefaultTarget() const { return m_DefaultTarget; }
		// Editors open_editor started; close_editor closes only these.
		std::set<uint32_t>& GetOpenedEditors() { return m_OpenedEditors; }

	private:
		std::optional<Json::Value> HandleMessage(const Json::Value& message);
		Json::Value Initialize(const Json::Value& params);
		Json::Value ListTools() const;
		Json::Value CallTool(const Json::Value& params, Json::Value& outError);

		BridgeClient::Target m_DefaultTarget;
		std::vector<Tool> m_Tools;
		std::set<uint32_t> m_OpenedEditors;
		std::string m_ProtocolVersion;
		// Set per call from timeoutSeconds; 0 = the tool's own default.
		int m_TimeoutOverrideMs = 0;
	};

	// Argument access with type checks; the first problem is kept in Error and reported as a tool error,
	// so the model can correct its call.
	class ArgReader {
	public:
		explicit ArgReader(const Json::Value& args) : m_Args(args) {}

		std::optional<double> Number(std::string_view key, double min, double max);
		std::optional<int> Integer(std::string_view key, int min, int max);
		std::optional<std::string> String(std::string_view key);
		bool Bool(std::string_view key, bool fallback);
		const Json::Value* Object(std::string_view key);
		void Require(std::string_view key);
		void Fail(std::string message) { if (m_Error.empty()) m_Error = std::move(message); }

		bool Ok() const { return m_Error.empty(); }
		const std::string& Error() const { return m_Error; }

	private:
		const Json::Value* Find(std::string_view key) const;

		const Json::Value& m_Args;
		std::string m_Error;
	};

	ToolOutput TextOutput(std::string text, bool isError = false);
	std::string Base64(const std::vector<unsigned char>& bytes);

	std::vector<Tool> CreateTools();

} // namespace Funke::Cli::Mcp
