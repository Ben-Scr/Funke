#pragma once

#include <string>
#include <vector>

namespace Funke {
	struct FunkeProject;
}

// Rebuilds the open project's stale package workspace (engine rebuilt, package sources edited) on a worker thread
// while the startup splash holds the scene load, then loads the packages before any scene deserializes their components.
namespace Funke::PackageAutoRebuildTask {

	// Before the window exists. Starts the worker when packages are stale and the last automatic attempt for the same
	// engine and sources did not fail.
	void Begin(const FunkeProject& project);

	// Main thread, every frame: finishes a completed rebuild (loads its packages). True while the startup scene load
	// has to wait for it.
	bool HoldsStartup();
	bool Pending();

	// For the splash: what is being built, and 0..1.
	std::string GetStatusText();
	float GetProgress();

	struct Failure {
		std::string Names;
		std::string LogPath;
		std::string ProjectRoot;
		std::vector<std::string> Errors;
		bool Repeated = false; // not retried: the same engine and sources failed before
	};
	// The last failed rebuild until it is dismissed, else null.
	const Failure* GetFailure();
	void DismissFailure();

	// Cancels a running build and joins the worker; call before the editor tears down.
	void Shutdown();

} // namespace Funke::PackageAutoRebuildTask
