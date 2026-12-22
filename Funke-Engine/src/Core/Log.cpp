#include "pch.hpp"

#include "Core/Log.hpp"
#include "Core/Platform.hpp"
#include "Core/PlatformDetection.hpp"
#include "Serialization/Path.hpp"
#include "Serialization/SpecialFolder.hpp"

#include <spdlog/sinks/callback_sink.h>
#if defined(FNK_PLATFORM_ANDROID)
#include <spdlog/sinks/android_sink.h>
#endif
#include <spdlog/sinks/rotating_file_sink.h>
#include <spdlog/sinks/stdout_color_sinks.h>
#if defined(FNK_PLATFORM_WEB)
#include <emscripten/console.h>
#include <spdlog/sinks/base_sink.h>
#endif

#include <atomic>
#include <filesystem>

#ifdef FNK_PLATFORM_WINDOWS
#  include <windows.h>
#endif

namespace Funke {

	namespace {
#if defined(FNK_PLATFORM_WEB)
		// stdout reaches the browser as console.log whatever the level; errors and warnings need console.error/warn
		// so DevTools, test harnesses and page error handlers see them as such.
		class BrowserConsoleSink final : public spdlog::sinks::base_sink<std::mutex> {
		protected:
			void sink_it_(const spdlog::details::log_msg& msg) override {
				spdlog::memory_buf_t formatted;
				formatter_->format(msg, formatted);
				std::string text(formatted.data(), formatted.size());
				while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) text.pop_back();
				switch (msg.level) {
				case spdlog::level::err:
				case spdlog::level::critical: emscripten_console_error(text.c_str()); break;
				case spdlog::level::warn: emscripten_console_warn(text.c_str()); break;
				default: emscripten_console_log(text.c_str()); break;
				}
			}
			void flush_() override {}
		};
#endif

		// Returns the running executable's stem ("Funke-UIEditor",
		// "Funke-Runtime", etc.) for use in log/crashdump filenames.
		// Falls back to "Funke" if the OS query fails.
		spdlog::filename_t ResolveExecutableStem() {
#ifdef FNK_PLATFORM_WINDOWS
			wchar_t buffer[MAX_PATH];
			DWORD length = GetModuleFileNameW(nullptr, buffer, MAX_PATH);
			if (length == 0 || length == MAX_PATH) {
				return SPDLOG_FILENAME_T("Funke");
			}
			return std::filesystem::path(buffer).stem().wstring();
#else
			const std::filesystem::path executable = Platform::GetExecutablePath();
			return executable.empty() ? std::string("Funke") : executable.stem().string();
#endif
		}

		// Builds the "{LocalAppData}/Funke/Logs/{exeName}.log" path and
		// ensures the parent directory exists. Returns empty string on
		// failure — Log::Initialize then proceeds without the file sink.
		[[maybe_unused]] spdlog::filename_t ResolveLogFilePath() {
			try {
				// Parallel test runs of one exe set their own file instead of sharing {exeName}.log.
				if (const char* overridePath = std::getenv("FUNKE_LOG_FILE"); overridePath && *overridePath) {
					const std::filesystem::path file = Path::FromUtf8(overridePath);
					std::error_code ec;
					if (file.has_parent_path()) std::filesystem::create_directories(file.parent_path(), ec);
					if (!ec) return file.native();
				}
				const std::string base = Path::GetSpecialFolderPath(SpecialFolder::LocalAppData);
				if (base.empty()) {
					return {};
				}
				std::filesystem::path dir = Path::FromUtf8(base) / "Funke" / "Logs";
				std::error_code ec;
				std::filesystem::create_directories(dir, ec);
				if (ec) {
					return {};
				}
				return (dir / (ResolveExecutableStem() + SPDLOG_FILENAME_T(".log"))).native();
			}
			catch (...) {
				return {};
			}
		}

		// Lock-free mirror of Log::s_Initialized for the per-message fast path.
		std::atomic<bool> s_InitializedFast{ false };

		thread_local bool t_DispatchingOnLog = false;
	}

	// Single-DLL definitions for the static state previously declared as
	// inline-static in Log.hpp. Keeping them here ensures the editor EXE and
	// engine DLL share one set of logger pointers / OnLog subscribers.
	std::mutex Log::s_StateMutex;
	bool Log::s_Initialized = false;
	std::shared_ptr<spdlog::logger> Log::s_CoreLogger;
	std::shared_ptr<spdlog::logger> Log::s_ClientLogger;
	std::shared_ptr<spdlog::logger> Log::s_EditorConsoleLogger;

	Event<const Log::Entry&> Log::OnLog;

	void Log::Initialize() {
		std::scoped_lock lock(s_StateMutex);
		if (s_Initialized) {
			return;
		}

		std::vector<spdlog::sink_ptr> sinks;
#if defined(FNK_PLATFORM_WEB)
		auto consoleSink = std::make_shared<BrowserConsoleSink>();
		sinks.emplace_back(consoleSink);
#else
		sinks.emplace_back(std::make_shared<spdlog::sinks::stdout_color_sink_mt>());
#endif
#if defined(FNK_PLATFORM_ANDROID)
		// Android discards stdout; logcat (tag "Funke") is where adb and Android Studio show the log.
		sinks.emplace_back(std::make_shared<spdlog::sinks::android_sink_mt>("Funke"));
#endif

		spdlog::sink_ptr fileSink;
#if !defined(FNK_PLATFORM_WEB)
		// The browser console is the Web log; a file there would land in the IndexedDB-backed save storage.
		if (const spdlog::filename_t logPath = ResolveLogFilePath(); !logPath.empty()) {
			try {
				constexpr std::size_t k_MaxFileSize = 10 * 1024 * 1024;
				constexpr std::size_t k_MaxFiles = 3;
				fileSink = std::make_shared<spdlog::sinks::rotating_file_sink_mt>(
					logPath, k_MaxFileSize, k_MaxFiles);
				sinks.emplace_back(fileSink);
			}
			catch (...) {
				// File sink is best-effort. A locked file or denied path
				// shouldn't crash the engine before it's even started.
			}
		}
#endif

		// _st: the _mt sink holds its mutex across the callback, so a listener that logs re-locks it and deadlocks. Event and the listeners are thread-safe on their own.
		sinks.emplace_back(std::make_shared<spdlog::sinks::callback_sink_st>([](const spdlog::details::log_msg& msg) {
			// Logs emitted by a listener still reach stdout/file but are not re-dispatched, which would recurse without bound.
			if (t_DispatchingOnLog || !OnLog.HasListeners()) {
				return;
			}

			Entry entry{};
			entry.Message = fmt::to_string(msg.payload);
			entry.SourceFile = msg.source.filename ? msg.source.filename : "";
			entry.SourceLine = msg.source.line;
			switch (msg.level) {
			case spdlog::level::trace: entry.Level = Level::Trace; break;
			case spdlog::level::info: entry.Level = Level::Info; break;
			case spdlog::level::warn: entry.Level = Level::Warn; break;
			case spdlog::level::err: entry.Level = Level::Error; break;
			case spdlog::level::critical: entry.Level = Level::Critical; break;
			default: entry.Level = Level::Info; break;
			}
			// Determine source type from logger name
			auto name = fmt::to_string(msg.logger_name);
			if (name == "APP") entry.Source = Type::Client;
			else if (name == "EDITOR") entry.Source = Type::EditorConsole;
			else entry.Source = Type::Core;

			t_DispatchingOnLog = true;
			struct DispatchGuard {
				~DispatchGuard() { t_DispatchingOnLog = false; }
			} guard;
			OnLog.Invoke(entry);
			}));

		auto setupLogger = [&](const std::string& name) {
			auto logger = std::make_shared<spdlog::logger>(name, sinks.begin(), sinks.end());
			logger->set_level(spdlog::level::trace);
			logger->flush_on(spdlog::level::warn);
			return logger;
			};

		s_CoreLogger = setupLogger("FUNKE");
		s_ClientLogger = setupLogger("APP");
		s_EditorConsoleLogger = setupLogger("EDITOR");

		s_CoreLogger->set_pattern("[%T] [%^%n%$] %v");
		s_ClientLogger->set_pattern("[%T] [%^%n%$] %v");
		s_EditorConsoleLogger->set_pattern("[%T] [%^%n%$] %v");
		// The console shows level by color only; the file needs it in text so logs can be filtered.
		if (fileSink) {
			fileSink->set_pattern("[%T] [%n] [%l] %v");
		}
#if defined(FNK_PLATFORM_WEB)
		// No colors in the browser console: the level goes into the text, like the desktop log file.
		consoleSink->set_pattern("[%T] [%n] [%l] %v");
#endif

		spdlog::set_default_logger(s_CoreLogger);
#if !defined(FNK_PLATFORM_WEB)
		// Info lines otherwise sit in the file buffer until a warning: a hung process that gets killed
		// left its log cut off at 8 KB, before the point it stopped. All loggers share these sinks.
		spdlog::flush_every(std::chrono::seconds(1));
#endif
		s_Initialized = true;
		s_InitializedFast.store(true, std::memory_order_release);
	}

	void Log::Shutdown() {
		std::scoped_lock lock(s_StateMutex);
		if (!s_Initialized) {
			return;
		}

		s_InitializedFast.store(false, std::memory_order_release);
		OnLog.Clear();
		s_CoreLogger.reset();
		s_ClientLogger.reset();
		s_EditorConsoleLogger.reset();
		spdlog::shutdown();
		s_Initialized = false;
	}

	bool Log::IsInitialized() {
		std::scoped_lock lock(s_StateMutex);
		return s_Initialized;
	}

	std::shared_ptr<spdlog::logger> Log::GetCoreLogger() {
		EnsureInitialized();
		std::scoped_lock lock(s_StateMutex);
		return s_CoreLogger;
	}

	std::shared_ptr<spdlog::logger> Log::GetClientLogger() {
		EnsureInitialized();
		std::scoped_lock lock(s_StateMutex);
		return s_ClientLogger;
	}

	std::shared_ptr<spdlog::logger> Log::GetEditorConsoleLogger() {
		EnsureInitialized();
		std::scoped_lock lock(s_StateMutex);
		return s_EditorConsoleLogger;
	}

	void Log::PrintMessage(const Type type, const Level level, const std::string_view message) {
		if (!EnsureInitialized()) {
			return;
		}
		auto logger = SelectLogger(type);
		if (!logger || !logger->should_log(ToSpdlogLevel(level))) {
			return;
		}
		Emit(logger, level, message);
	}

	void Log::PrintMessageTag(const Type type, const Level level, const std::string_view tag, const std::string_view message) {
		if (!EnsureInitialized()) {
			return;
		}
		auto logger = SelectLogger(type);
		if (!logger || !logger->should_log(ToSpdlogLevel(level))) {
			return;
		}
		Emit(logger, level, fmt::format("[{}] {}", tag, message));
	}

	void Log::PrintMessageAt(spdlog::source_loc location, Type type, Level level, std::string_view message) {
		if (!EnsureInitialized()) return;
		auto logger = SelectLogger(type);
		if (!logger || !logger->should_log(ToSpdlogLevel(level))) return;
		Emit(logger, level, message, location);
	}

	void Log::PrintMessageTagAt(spdlog::source_loc location, Type type, Level level, std::string_view tag, std::string_view message) {
		if (!EnsureInitialized() || !ShouldLog(type, level)) return;
		PrintMessageAt(location, type, level, fmt::format("[{}] {}", tag, message));
	}

	const char* Log::LevelToString(const Level level) {
		switch (level) {
		case Level::Trace: return "Trace";
		case Level::Info: return "Info";
		case Level::Warn: return "Warn";
		case Level::Error: return "Error";
		case Level::Critical: return "Critical";
		default: return "Unknown";
		}
	}

	bool Log::EnsureInitialized() {
		if (s_InitializedFast.load(std::memory_order_acquire)) {
			return true;
		}

		{
			std::scoped_lock lock(s_StateMutex);
			if (s_Initialized) {
				return true;
			}
		}

		Initialize();

		std::scoped_lock lock(s_StateMutex);
		return s_Initialized;
	}

	std::shared_ptr<spdlog::logger> Log::SelectLogger(const Type type) {
		std::scoped_lock lock(s_StateMutex);
		switch (type) {
		case Type::Core: return s_CoreLogger;
		case Type::Client: return s_ClientLogger;
		case Type::EditorConsole: return s_EditorConsoleLogger;
		default: return s_CoreLogger;
		}
	}

	spdlog::level::level_enum Log::ToSpdlogLevel(const Level level) {
		switch (level) {
		case Level::Trace: return spdlog::level::trace;
		case Level::Info: return spdlog::level::info;
		case Level::Warn: return spdlog::level::warn;
		case Level::Error: return spdlog::level::err;
		case Level::Critical: return spdlog::level::critical;
		default: return spdlog::level::info;
		}
	}

	bool Log::ShouldLog(const Type type, const Level level) {
		auto logger = SelectLogger(type);
		return logger && logger->should_log(ToSpdlogLevel(level));
	}

	void Log::Emit(std::shared_ptr<spdlog::logger>& logger, const Level level, const std::string_view message, spdlog::source_loc location) {
		if (!logger) {
			return;
		}

		logger->log(location, ToSpdlogLevel(level), spdlog::string_view_t(message.data(), message.size()));
	}

}
