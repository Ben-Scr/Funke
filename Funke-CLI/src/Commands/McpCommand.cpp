#include "pch.hpp"
#include "Commands.hpp"
#include "McpServer.hpp"

#include "Serialization/Path.hpp"
#include "Utils/CharConv.hpp"

#include <cmath>
#include <cstdio>
#include <iostream>
#include <string>

#ifdef FNK_PLATFORM_WINDOWS
#include <fcntl.h>
#include <io.h>
#else
#include <unistd.h>
#endif

namespace Funke::Cli {

	namespace {
		// The protocol owns the real stdout; anything else printed there (engine code, a stray printf) goes
		// to stderr instead, so it can't corrupt the JSON-RPC stream.
		FILE* TakeProtocolOutput() {
#ifdef FNK_PLATFORM_WINDOWS
			_setmode(_fileno(stdin), _O_BINARY);
			std::fflush(stdout);
			const int protocolFd = _dup(_fileno(stdout));
			if (protocolFd < 0) return nullptr;
			_dup2(_fileno(stderr), _fileno(stdout));
			return _fdopen(protocolFd, "wb");
#else
			std::fflush(stdout);
			const int protocolFd = dup(STDOUT_FILENO);
			if (protocolFd < 0) return nullptr;
			dup2(STDERR_FILENO, STDOUT_FILENO);
			return fdopen(protocolFd, "w");
#endif
		}
	}

	int RunMcp(Args& args) {
		BridgeClient::Target target;
		if (const std::optional<std::string> pidText = args.Option("pid")) {
			double value = 0.0;
			const char* end = pidText->data() + pidText->size();
			const auto parsed = CharConv::ParseFloat(pidText->data(), end, value);
			if (parsed.ec != std::errc{} || parsed.ptr != end || value <= 0.0 || value > UINT32_MAX || std::floor(value) != value) {
				return Fail("--pid must be a process id", k_ExitUsage);
			}
			target.Pid = static_cast<uint32_t>(value);
		}
		std::string error;
		if (!args.Finish(error)) return Fail(error, k_ExitUsage);
		if (Options().ProjectRoot) {
			std::error_code ec;
			target.ProjectDir = std::filesystem::absolute(Path::FromUtf8(*Options().ProjectRoot), ec).lexically_normal();
			if (target.ProjectDir.filename() == "project.json") target.ProjectDir = target.ProjectDir.parent_path();
			target.ExplicitProject = true;
		}
		else {
			target.ProjectDir = FindProjectRoot(std::filesystem::current_path());
			if (target.ProjectDir.empty()) target.ProjectDir = std::filesystem::current_path();
		}

		FILE* protocol = TakeProtocolOutput();
		if (!protocol) return Fail("could not take over stdout for the protocol");
		Note("funke mcp: serving the Editor Bridge over stdio (Ctrl+C or end of input to stop)");

		Mcp::Server server(std::move(target));
		std::string line;
		while (std::getline(std::cin, line)) {
			const std::optional<std::string> reply = server.HandleLine(line);
			if (!reply) continue;
			std::fwrite(reply->data(), 1, reply->size(), protocol);
			std::fputc('\n', protocol);
			std::fflush(protocol);
		}
		std::fclose(protocol);
		return k_ExitOk;
	}

} // namespace Funke::Cli
