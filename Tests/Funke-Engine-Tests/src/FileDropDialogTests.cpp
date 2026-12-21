#include <doctest/doctest.h>

#include "Core/FileDialog.hpp"
#include "Core/FileDrop.hpp"
#include "DevTools/RunAutomation.hpp"
#include "Scripting/ScriptBindings.hpp"
#include "Scripting/ScriptGlue.hpp"

#include <cstdlib>
#include <string>
#include <vector>

using namespace Funke;

namespace {
	void SetResponse(const char* value) {
#if defined(_WIN32)
		_putenv_s("FUNKE_FILE_DIALOG_RESPONSE", value ? value : "");
#else
		if (value) setenv("FUNKE_FILE_DIALOG_RESPONSE", value, 1);
		else unsetenv("FUNKE_FILE_DIALOG_RESPONSE");
#endif
	}
	struct ResponseReset {
		~ResponseReset() { SetResponse(nullptr); }
	};
}

TEST_CASE("FileDrop keeps recent drops with growing serials, hover state and one claim each") {
	FileDrop::Reset();
	float x = 0, y = 0;
	CHECK_FALSE(FileDrop::GetHover(x, y));
	FileDrop::OnHover(40, 30, true);
	CHECK(FileDrop::GetHover(x, y));
	CHECK(x == 40);
	FileDrop::OnHover(900, 30, false);
	CHECK((FileDrop::GetHover(x, y) && x == -1));
	FileDrop::OnLeave();
	CHECK_FALSE(FileDrop::GetHover(x, y));

	FileDrop::OnDrop(10, 20, true, {});
	CHECK(FileDrop::GetLatestSerial() == 0);
	FileDrop::OnDrop(10, 20, true, { "C:/a.png", "C:/b.txt" });
	REQUIRE(FileDrop::GetLatestSerial() == 1);
	const FileDrop::Drop* drop = FileDrop::Find(1);
	REQUIRE(drop);
	CHECK(drop->Paths.size() == 2);
	CHECK(drop->InsideGame);
	CHECK(FileDrop::Claim(1));
	CHECK_FALSE(FileDrop::Claim(1));
	CHECK(FileDrop::IsClaimed(1));
	for (int i = 0; i < 20; ++i) FileDrop::OnDrop(0, 0, false, { "x" });
	CHECK(FileDrop::GetLatestSerial() == 21);
	CHECK_FALSE(FileDrop::Find(1));
	CHECK(FileDrop::Find(21));
	CHECK_FALSE(FileDrop::Claim(99));
	FileDrop::Reset();
}

TEST_CASE("FileDialog parses filters and scripted answers") {
	const auto filters = FileDialog::ParseFilters("Images|png;.jpg\n|txt\nAll|*\n\nBroken|..");
	REQUIRE(filters.size() == 3);
	CHECK(filters[0].Name == "Images");
	CHECK(filters[0].Pattern == "png;jpg");
	CHECK(filters[1].Name == "txt");
	CHECK(filters[2].Pattern == "*");
	std::vector<std::string> paths;
	CHECK_FALSE(FileDialog::ParseScriptedResponse("cancel", paths));
	CHECK(FileDialog::ParseScriptedResponse("C:/a b.png|C:/c.png", paths));
	CHECK(paths == std::vector<std::string>{ "C:/a b.png", "C:/c.png" });
}

TEST_CASE("FileDialog::Complete answers known requests only and never leaves one pending") {
	ResponseReset reset;
	SetResponse("C:/first.txt");
	const uint64_t id = FileDialog::Show({});
	REQUIRE(id != 0);
	std::vector<std::string> paths;
	// A late platform answer for a finished request (the iOS picker's delegate after a scripted answer) replaces it.
	FileDialog::Complete(id, FileDialog::Status::Picked, { "C:/second.txt" });
	CHECK(FileDialog::Poll(id, &paths) == FileDialog::Status::Picked);
	CHECK(paths == std::vector<std::string>{ "C:/second.txt" });
	FileDialog::Complete(id, FileDialog::Status::Pending, { "C:/third.txt" });
	CHECK(FileDialog::Poll(id, &paths) == FileDialog::Status::Failed);
	CHECK(paths.empty());
	FileDialog::Release(id);
	FileDialog::Complete(id, FileDialog::Status::Picked, { "C:/late.txt" });
	CHECK(FileDialog::Poll(id) == FileDialog::Status::Unknown);
}

TEST_CASE("FUNKE_FILE_DIALOG_RESPONSE answers dialogs and the script bindings read them") {
	ResponseReset reset;
	SetResponse("C:/one.png|C:/two.png");
	FileDialog::Request request;
	request.Multiple = true;
	const uint64_t open = FileDialog::Show(request);
	REQUIRE(open != 0);
	std::vector<std::string> paths;
	CHECK(FileDialog::Poll(open, &paths) == FileDialog::Status::Picked);
	CHECK(paths.size() == 2);
	FileDialog::Release(open);
	CHECK(FileDialog::Poll(open) == FileDialog::Status::Unknown);

	request.Type = FileDialog::Kind::Save;
	const uint64_t save = FileDialog::Show(request);
	CHECK(FileDialog::Poll(save, &paths) == FileDialog::Status::Picked);
	CHECK(paths == std::vector<std::string>{ "C:/one.png" });

	SetResponse("cancel");
	const uint64_t canceled = FileDialog::Show(request);
	CHECK(FileDialog::Poll(canceled, &paths) == FileDialog::Status::Canceled);
	CHECK(paths.empty());

	NativeBindings bindings{};
	ScriptBindings::PopulateNativeBindings(bindings);
	REQUIRE(bindings.FileDialog_Show);
	REQUIRE(bindings.FileDialog_Poll);
	SetResponse("C:/Bilder/Möwe.png");
	const uint64_t id = bindings.FileDialog_Show(0, "Images|png", "", "Pick", 0);
	int status = 0;
	const int bytes = bindings.FileDialog_Poll(id, &status, nullptr, 0);
	CHECK(status == int(FileDialog::Status::Picked));
	std::string text(size_t(bytes) + 1, '\0');
	CHECK(bindings.FileDialog_Poll(id, &status, text.data(), int(text.size())) == bytes);
	text.resize(size_t(bytes));
	CHECK(text == "C:/Bilder/Möwe.png");
	bindings.FileDialog_Release(id);
	CHECK(bindings.FileDialog_IsSupported(2) == 1);
	CHECK(bindings.FileDialog_IsSupported(7) == 0);

	FileDrop::Reset();
	FileDrop::OnDrop(5, 6, true, { "C:/a.png", "C:/b.png" });
	FileDrop::Claim(1);
	CHECK(bindings.FileDrop_GetLatestSerial() == 1);
	float x = 0, y = 0;
	int flags = 0;
	const int dropBytes = bindings.FileDrop_Get(1, &x, &y, &flags, nullptr, 0);
	CHECK(dropBytes == int(std::string("C:/a.png\nC:/b.png").size()));
	CHECK(flags == 3);
	CHECK(x == 5);
	CHECK(bindings.FileDrop_Get(2, &x, &y, &flags, nullptr, 0) == -1);
	FileDrop::Reset();
}

TEST_CASE("RunAutomation reads drop steps") {
	RunAutomation::Script script;
	std::string error;
	REQUIRE(RunAutomation::ParseScript(R"({"steps":[
		{"at":"1s","drop":[0.5,0.25],"files":["C:/a.png","C:/b c.txt"]},
		{"at":"2s","drop":[0.1,0.1],"action":"hover"},
		{"at":"3s","drop":[0.1,0.1],"action":"leave"}]})", script, error));
	REQUIRE(script.Steps.size() == 3);
	CHECK(script.Steps[0].Type == RunAutomation::Step::Kind::Drop);
	CHECK(script.Steps[0].Code == 0);
	CHECK(script.Steps[0].Text == "C:/a.png\nC:/b c.txt");
	CHECK(script.Steps[1].Code == 1);
	CHECK(script.Steps[2].Code == 2);
	CHECK_FALSE(RunAutomation::ParseScript(R"({"steps":[{"at":"1s","drop":[0.5,0.5]}]})", script, error));
	CHECK(error.find("files") != std::string::npos);
	CHECK_FALSE(RunAutomation::ParseScript(R"({"steps":[{"at":"1s","drop":[2,0.5],"files":["a"]}]})", script, error));
	CHECK_FALSE(RunAutomation::ParseScript(R"({"steps":[{"at":"1s","drop":[0.5,0.5],"files":["a"],"action":"throw"}]})", script, error));
}
