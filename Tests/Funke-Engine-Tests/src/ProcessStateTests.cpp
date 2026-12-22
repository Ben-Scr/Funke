#include <doctest/doctest.h>
#include "Utils/Process.hpp"

#if defined(FNK_PLATFORM_LINUX) || defined(FNK_PLATFORM_MACOS)
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

TEST_CASE("A finished child counts as ended before its parent collects it") {
	const pid_t child = fork();
	REQUIRE(child >= 0);
	if (child == 0) {
		pause();
		_exit(0);
	}
	CHECK(Funke::Process::IsProcessRunning(static_cast<unsigned long>(child)));
	kill(child, SIGKILL);

	// Waits for the end without collecting the child.
	siginfo_t info{};
	REQUIRE(waitid(P_PID, static_cast<id_t>(child), &info, WEXITED | WNOWAIT) == 0);
	CHECK_FALSE(Funke::Process::IsProcessRunning(static_cast<unsigned long>(child)));
	REQUIRE(waitpid(child, nullptr, 0) == child);
	CHECK_FALSE(Funke::Process::IsProcessRunning(static_cast<unsigned long>(child)));
}
#endif
