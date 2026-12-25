#pragma once
#include "EditorContext.hpp"

#include <memory>
#include <string_view>

namespace Funke::UIEditor {
	// The editor interface on top of the EditorContext. UIEditorLayer calls, every frame and in this order:
	// Update (build and submit the widget tree when something changed), then feeds window input to the document,
	// then OnEvent for each event the document reports, then AfterEvents (rebuild what the events changed).
	class EditorShell {
	public:
		virtual ~EditorShell() = default;
		virtual void Initialize(EditorContext& context) { (void)context; }
		// The edited scene was replaced while the shell and its document stayed mounted.
		virtual void OnSceneLoaded(bool activeChanged = false) = 0;
		virtual void FinishEdits() = 0;
		virtual bool WaitingForPlay() const = 0;
		virtual std::string BridgeBusy() const = 0;
		virtual bool PrepareDocuments(bool save, bool discard, std::vector<std::string>& unsaved) = 0;
		virtual void Update(EditorContext& context, float deltaSeconds) = 0;
		virtual void OnEvent(EditorContext& context, const UI::Event& event) = 0;
		virtual void AfterEvents(EditorContext& context) { (void)context; }
		virtual void Shutdown(EditorContext& context) { (void)context; }
		// A named shell or panel command ("window.preferences"); true when one ran it.
		virtual bool RunCommand(std::string_view command) { (void)command; return false; }
	};

	// Defined by the shell (Shell.cpp).
	std::unique_ptr<EditorShell> CreateEditorShell();
}
