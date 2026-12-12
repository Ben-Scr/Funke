#include "pch.hpp"
#include "McpServer.hpp"

#include "EditorResult.hpp"
#include "../Cli.hpp"
#include "Core/Engine.hpp"
#include "Serialization/Path.hpp"

#include <algorithm>
#include <cmath>
#include <exception>

namespace Funke::Cli::Mcp {

	namespace {
		// Newest first; a client asking for another version gets the newest.
		constexpr std::string_view k_ProtocolVersions[] = { "2025-11-25", "2025-06-18", "2025-03-26", "2024-11-05" };
		// structuredContent and tool titles arrived with this revision.
		constexpr std::string_view k_StructuredSince = "2025-06-18";

		constexpr int k_ParseError = -32700;
		constexpr int k_InvalidRequest = -32600;
		constexpr int k_MethodNotFound = -32601;
		constexpr int k_InvalidParams = -32602;
		constexpr int k_InternalError = -32603;

		constexpr std::string_view k_Instructions =
			"Drives a running Funke editor (game engine) without touching the user's desktop: no window is focused or moved, "
			"input goes straight into the game and screenshots are rendered offscreen, so the editor may be minimized.\n"
			"Typical loop: editor_status -> play (size e.g. 1080x2400 for a phone layout) -> screenshot -> tap/click/key/drag -> "
			"wait -> screenshot -> logs (level warning). After editing C# scripts call recompile and read its errors, then play again.\n"
			"Positions are 0..1 of the game surface from the top-left (pixels=true for surface pixels). "
			"Scene authoring: list_scenes -> list_entities -> inspect_entity / component_schema -> apply_changes with the tokens they return, "
			"then save_scene. Only drive editors the user opened for you or that you opened with open_editor; "
			"close the ones you opened with close_editor when you are done.";

		Json::Value Error(int code, std::string message) {
			Json::Value error = Json::Value::MakeObject();
			error.AddMember("code", code);
			error.AddMember("message", std::move(message));
			return error;
		}

		Json::Value Reply(const Json::Value& id, const char* key, Json::Value payload) {
			Json::Value reply = Json::Value::MakeObject();
			reply.AddMember("jsonrpc", "2.0");
			reply.AddMember("id", id);
			reply.AddMember(key, std::move(payload));
			return reply;
		}

		Json::Value CommonProperty(const char* type, const char* description) {
			Json::Value property = Json::Value::MakeObject();
			property.AddMember("type", type);
			property.AddMember("description", description);
			return property;
		}

		// Types, enums and required arguments from the tool's schema, checked before an editor is looked up so
		// a malformed call is reported as such even with no editor running.
		std::string ValidateArguments(const Json::Value& schema, const Json::Value& arguments, std::string_view toolName) {
			const Json::Value& properties = *schema.FindMember("properties");
			for (const auto& [key, value] : arguments.GetMembers()) {
				const Json::Value* property = properties.FindMember(key);
				if (!property) return "unknown argument '" + key + "' for " + std::string(toolName);
				if (value.IsNull()) continue;
				const std::string type = property->FindMember("type") ? property->FindMember("type")->AsStringOr() : std::string();
				const double number = value.AsDoubleOr(0.0);
				const bool matches = type == "number" ? value.IsNumber()
					: type == "integer" ? value.IsNumber() && std::isfinite(number) && std::floor(number) == number
					: type == "string" ? value.IsString()
					: type == "boolean" ? value.IsBool()
					: type == "object" ? value.IsObject()
					: true;
				if (!matches) {
					return "'" + key + "' must be " + (type == "integer" ? "a whole number" : type == "object" ? "a JSON object"
						: type == "boolean" ? "true or false" : "a " + type);
				}
				if (const Json::Value* allowed = property->FindMember("enum"); allowed && allowed->IsArray()) {
					const auto& options = allowed->GetArray();
					if (std::find(options.begin(), options.end(), value) == options.end()) {
						std::string list;
						for (const Json::Value& option : options) list += (list.empty() ? "" : ", ") + option.AsStringOr();
						return "'" + key + "' must be one of " + list;
					}
				}
			}
			if (const Json::Value* required = schema.FindMember("required"); required && required->IsArray()) {
				for (const Json::Value& key : required->GetArray()) {
					const Json::Value* value = arguments.FindMember(key.AsStringOr());
					if (!value || value->IsNull()) return "'" + key.AsStringOr() + "' is required";
				}
			}
			return {};
		}

		std::string BridgeHint(const BridgeClient::Outcome& outcome) {
			if (outcome.Unreachable) return "\nNo Funke editor answered. Call list_editors, or open_editor to start one.";
			if (outcome.Busy) return "\nThe editor is busy (still loading, building a game, or a dialog is open) or did not answer in time. Retry shortly; editor_status shows why.";
			return {};
		}
	}

	ToolOutput TextOutput(std::string text, bool isError) {
		ToolOutput output;
		Json::Value item = Json::Value::MakeObject();
		item.AddMember("type", "text");
		item.AddMember("text", std::move(text));
		output.Content.Append(std::move(item));
		output.IsError = isError;
		return output;
	}

	std::string Base64(const std::vector<unsigned char>& bytes) {
		static constexpr char k_Alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
		std::string out;
		out.reserve((bytes.size() + 2) / 3 * 4);
		size_t i = 0;
		for (; i + 2 < bytes.size(); i += 3) {
			const uint32_t triple = (uint32_t(bytes[i]) << 16) | (uint32_t(bytes[i + 1]) << 8) | bytes[i + 2];
			out += k_Alphabet[(triple >> 18) & 63];
			out += k_Alphabet[(triple >> 12) & 63];
			out += k_Alphabet[(triple >> 6) & 63];
			out += k_Alphabet[triple & 63];
		}
		if (const size_t rest = bytes.size() - i; rest > 0) {
			const uint32_t triple = (uint32_t(bytes[i]) << 16) | (rest > 1 ? uint32_t(bytes[i + 1]) << 8 : 0);
			out += k_Alphabet[(triple >> 18) & 63];
			out += k_Alphabet[(triple >> 12) & 63];
			out += rest > 1 ? k_Alphabet[(triple >> 6) & 63] : '=';
			out += '=';
		}
		return out;
	}

	// ---------------------------------------------------------------------------------------------
	// ArgReader

	const Json::Value* ArgReader::Find(std::string_view key) const {
		const Json::Value* value = m_Args.IsObject() ? m_Args.FindMember(key) : nullptr;
		return value && !value->IsNull() ? value : nullptr;
	}

	std::optional<double> ArgReader::Number(std::string_view key, double min, double max) {
		const Json::Value* value = Find(key);
		if (!value) return std::nullopt;
		const double number = value->AsDoubleOr(NAN);
		if (!value->IsNumber() || !std::isfinite(number)) {
			Fail("'" + std::string(key) + "' must be a number");
			return std::nullopt;
		}
		if (number < min || number > max) {
			char buffer[96];
			std::snprintf(buffer, sizeof(buffer), "' must be between %g and %g", min, max);
			Fail("'" + std::string(key) + buffer);
			return std::nullopt;
		}
		return number;
	}

	std::optional<int> ArgReader::Integer(std::string_view key, int min, int max) {
		const std::optional<double> number = Number(key, min, max);
		if (!number) return std::nullopt;
		if (std::floor(*number) != *number) {
			Fail("'" + std::string(key) + "' must be a whole number");
			return std::nullopt;
		}
		return static_cast<int>(*number);
	}

	std::optional<std::string> ArgReader::String(std::string_view key) {
		const Json::Value* value = Find(key);
		if (!value) return std::nullopt;
		if (!value->IsString()) {
			Fail("'" + std::string(key) + "' must be a string");
			return std::nullopt;
		}
		return value->AsStringOr();
	}

	bool ArgReader::Bool(std::string_view key, bool fallback) {
		const Json::Value* value = Find(key);
		if (!value) return fallback;
		if (!value->IsBool()) {
			Fail("'" + std::string(key) + "' must be true or false");
			return fallback;
		}
		return value->AsBoolOr(fallback);
	}

	const Json::Value* ArgReader::Object(std::string_view key) {
		const Json::Value* value = Find(key);
		if (!value) return nullptr;
		if (!value->IsObject()) {
			Fail("'" + std::string(key) + "' must be a JSON object");
			return nullptr;
		}
		return value;
	}

	void ArgReader::Require(std::string_view key) {
		if (!Find(key)) Fail("'" + std::string(key) + "' is required");
	}

	// ---------------------------------------------------------------------------------------------
	// Server

	Server::Server(BridgeClient::Target defaultTarget)
		: m_DefaultTarget(std::move(defaultTarget)), m_Tools(CreateTools())
	{
		for (Tool& tool : m_Tools) {
			if (!tool.UsesEditor) continue;
			Json::Value& properties = *tool.InputSchema.FindMember("properties");
			properties.AddMember("pid", CommonProperty("integer", "Process id of the editor to drive (from list_editors). Default: the editor of the server's project, or the only one running."));
			properties.AddMember("project", CommonProperty("string", "Project folder whose editor to drive, instead of pid."));
			properties.AddMember("timeoutSeconds", CommonProperty("number", "Overrides how long to wait for the editor's answer."));
		}
	}

	int Server::Timeout(int defaultMs) const {
		return m_TimeoutOverrideMs > 0 ? m_TimeoutOverrideMs : defaultMs;
	}

	std::filesystem::path Server::TempDirectory() const {
		std::error_code ec;
		std::filesystem::path directory = std::filesystem::temp_directory_path(ec) / "funke-mcp";
		std::filesystem::create_directories(directory, ec);
		return directory;
	}

	ToolOutput Server::Call(const EditorBridge::Instance& editor, const std::string& command, Json::Value args, int defaultTimeoutMs) {
		const BridgeClient::Outcome outcome = BridgeClient::Send(editor, command, std::move(args), Timeout(defaultTimeoutMs));
		if (!outcome.Ok) return TextOutput(outcome.Error + BridgeHint(outcome), true);
		ToolOutput output = TextOutput(Json::Stringify(outcome.Result, true), EvaluateEditorResult(command, outcome.Result) != k_ExitOk);
		if (outcome.Result.IsObject()) output.Structured = outcome.Result;
		return output;
	}

	std::optional<std::string> Server::HandleLine(std::string_view line) {
		while (!line.empty() && (line.back() == '\r' || line.back() == '\n' || line.back() == ' ' || line.back() == '\t')) line.remove_suffix(1);
		if (line.empty()) return std::nullopt;
		Json::Value message;
		std::string parseError;
		if (!Json::TryParse(line, message, &parseError)) {
			return Json::Stringify(Reply(Json::Value(), "error", Error(k_ParseError, "parse error: " + parseError)));
		}
		if (message.IsArray()) {
			if (message.GetArray().empty()) return Json::Stringify(Reply(Json::Value(), "error", Error(k_InvalidRequest, "empty batch")));
			Json::Value replies = Json::Value::MakeArray();
			for (const Json::Value& entry : message.GetArray()) {
				if (std::optional<Json::Value> reply = HandleMessage(entry)) replies.Append(std::move(*reply));
			}
			if (replies.GetArray().empty()) return std::nullopt;
			return Json::Stringify(replies);
		}
		std::optional<Json::Value> reply = HandleMessage(message);
		if (!reply) return std::nullopt;
		return Json::Stringify(*reply);
	}

	std::optional<Json::Value> Server::HandleMessage(const Json::Value& message) {
		if (!message.IsObject()) return Reply(Json::Value(), "error", Error(k_InvalidRequest, "a message must be a JSON object"));
		const Json::Value* method = message.FindMember("method");
		const Json::Value* id = message.FindMember("id");
		// Responses to requests we never send, and notifications (initialized, cancelled, ...), need no answer.
		if (!method) return id ? std::nullopt : std::optional<Json::Value>(Reply(Json::Value(), "error", Error(k_InvalidRequest, "missing method")));
		if (!id) return std::nullopt;
		if (!method->IsString()) return Reply(*id, "error", Error(k_InvalidRequest, "method must be a string"));

		static const Json::Value k_NoParams = Json::Value::MakeObject();
		const Json::Value* params = message.FindMember("params");
		if (!params || params->IsNull()) params = &k_NoParams;
		const std::string name = method->AsStringOr();
		try {
			if (name == "initialize") return Reply(*id, "result", Initialize(*params));
			if (name == "ping") return Reply(*id, "result", Json::Value::MakeObject());
			if (name == "tools/list") return Reply(*id, "result", ListTools());
			if (name == "tools/call") {
				Json::Value error;
				Json::Value result = CallTool(*params, error);
				if (!error.IsNull()) return Reply(*id, "error", std::move(error));
				return Reply(*id, "result", std::move(result));
			}
		}
		catch (const std::exception& exception) {
			return Reply(*id, "error", Error(k_InternalError, exception.what()));
		}
		return Reply(*id, "error", Error(k_MethodNotFound, "method not found: " + name));
	}

	Json::Value Server::Initialize(const Json::Value& params) {
		const std::string requested = params.IsObject() && params.FindMember("protocolVersion") ? params.FindMember("protocolVersion")->AsStringOr() : std::string();
		m_ProtocolVersion = std::string(k_ProtocolVersions[0]);
		for (std::string_view version : k_ProtocolVersions) {
			if (version == requested) m_ProtocolVersion = requested;
		}
		Json::Value tools = Json::Value::MakeObject();
		tools.AddMember("listChanged", false);
		Json::Value capabilities = Json::Value::MakeObject();
		capabilities.AddMember("tools", std::move(tools));
		Json::Value info = Json::Value::MakeObject();
		info.AddMember("name", "funke-editor");
		info.AddMember("title", "Funke Editor");
		info.AddMember("version", std::string(Engine::GetVersion()));
		Json::Value result = Json::Value::MakeObject();
		result.AddMember("protocolVersion", m_ProtocolVersion);
		result.AddMember("capabilities", std::move(capabilities));
		result.AddMember("serverInfo", std::move(info));
		result.AddMember("instructions", std::string(k_Instructions));
		return result;
	}

	Json::Value Server::ListTools() const {
		Json::Value tools = Json::Value::MakeArray();
		for (const Tool& tool : m_Tools) {
			Json::Value entry = Json::Value::MakeObject();
			entry.AddMember("name", tool.Name);
			entry.AddMember("title", tool.Title);
			entry.AddMember("description", tool.Description);
			entry.AddMember("inputSchema", tool.InputSchema);
			Json::Value annotations = Json::Value::MakeObject();
			annotations.AddMember("title", tool.Title);
			annotations.AddMember("readOnlyHint", tool.ReadOnly);
			if (!tool.ReadOnly) annotations.AddMember("destructiveHint", false);
			annotations.AddMember("openWorldHint", false);
			entry.AddMember("annotations", std::move(annotations));
			tools.Append(std::move(entry));
		}
		Json::Value result = Json::Value::MakeObject();
		result.AddMember("tools", std::move(tools));
		return result;
	}

	Json::Value Server::CallTool(const Json::Value& params, Json::Value& outError) {
		const Json::Value* nameValue = params.IsObject() ? params.FindMember("name") : nullptr;
		if (!nameValue || !nameValue->IsString()) {
			outError = Error(k_InvalidParams, "tools/call needs a tool name");
			return {};
		}
		const std::string name = nameValue->AsStringOr();
		const auto tool = std::find_if(m_Tools.begin(), m_Tools.end(), [&](const Tool& candidate) { return candidate.Name == name; });
		if (tool == m_Tools.end()) {
			outError = Error(k_InvalidParams, "unknown tool: " + name);
			return {};
		}
		static const Json::Value k_NoArguments = Json::Value::MakeObject();
		const Json::Value* arguments = params.FindMember("arguments");
		if (!arguments || arguments->IsNull()) arguments = &k_NoArguments;
		if (!arguments->IsObject()) {
			outError = Error(k_InvalidParams, "arguments must be an object");
			return {};
		}

		ToolOutput output = [&]() -> ToolOutput {
			// Unknown arguments fail too, so a misspelled option never passes silently.
			if (std::string invalid = ValidateArguments(tool->InputSchema, *arguments, name); !invalid.empty()) return TextOutput(std::move(invalid), true);
			ArgReader reader(*arguments);
			m_TimeoutOverrideMs = 0;
			EditorBridge::Instance editor;
			if (tool->UsesEditor) {
				BridgeClient::Target target = m_DefaultTarget;
				const std::optional<int> pid = reader.Integer("pid", 1, INT32_MAX);
				const std::optional<std::string> project = reader.String("project");
				const std::optional<double> timeout = reader.Number("timeoutSeconds", 0.1, 86400.0);
				if (!reader.Ok()) return TextOutput(reader.Error(), true);
				if (timeout) m_TimeoutOverrideMs = static_cast<int>(*timeout * 1000.0);
				if (pid || project) {
					target.Pid = pid ? static_cast<uint32_t>(*pid) : 0;
					target.ProjectDir.clear();
					target.ExplicitProject = false;
					if (project) {
						std::error_code ec;
						target.ProjectDir = std::filesystem::absolute(Path::FromUtf8(*project), ec).lexically_normal();
						if (target.ProjectDir.filename() == "project.json") target.ProjectDir = target.ProjectDir.parent_path();
						target.ExplicitProject = true;
					}
				}
				std::string error;
				int exitCode = 0;
				if (!BridgeClient::Resolve(target, editor, error, exitCode)) {
					return TextOutput(error + (exitCode == BridgeClient::k_ExitNoEditor
						? "\nNo Funke editor is reachable. Ask the user to open the project, or call open_editor." : ""), true);
				}
			}
			ToolOutput result = tool->Run(*this, reader, tool->UsesEditor ? &editor : nullptr);
			if (!reader.Ok()) return TextOutput(reader.Error(), true);
			return result;
		}();

		Json::Value result = Json::Value::MakeObject();
		result.AddMember("content", std::move(output.Content));
		result.AddMember("isError", output.IsError);
		if (m_ProtocolVersion >= k_StructuredSince && output.Structured.IsObject()) {
			result.AddMember("structuredContent", std::move(output.Structured));
		}
		return result;
	}

} // namespace Funke::Cli::Mcp
