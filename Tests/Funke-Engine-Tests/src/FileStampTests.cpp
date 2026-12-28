#include <doctest/doctest.h>

#include "Scene/Scene.hpp"
#include "Serialization/File.hpp"
#include "Serialization/StagedFile.hpp"
#include "../../../platforms/Funke.Platform.Android/Native/Payload.hpp"
#include <barrier>
#include <future>
#include "Serialization/FileStamp.hpp"
#include "Serialization/Path.hpp"
#include "Serialization/SceneSerializer.hpp"
#include "Serialization/SceneSerializerShared.hpp"

#include <chrono>
#include <filesystem>
#include <string>
#include <system_error>

using namespace Funke;

namespace {
	namespace fs = std::filesystem;

	struct TempDir {
		fs::path Root;
		explicit TempDir(const char* name) {
			const auto suffix = std::chrono::steady_clock::now().time_since_epoch().count();
			Root = fs::temp_directory_path() / (std::string(name) + "_" + std::to_string(suffix));
			fs::create_directories(Root);
		}
		~TempDir() {
			std::error_code ec;
			fs::remove_all(Root, ec);
		}
		std::string File(const char* name) const { return Path::ToUtf8(Root / name); }
	};
}

template<typename T>
concept CanReadObject = requires(const std::string& path) { File::ReadObject<T>(path); };
static_assert(!CanReadObject<std::string>);

TEST_CASE("Raw object reads distinguish missing and short files from zero") {
	TempDir dir("FunkeRawObject");
	const auto path = dir.File("object");
	CHECK_FALSE(File::ReadObject<uint32_t>(path));
	for (size_t size : { 0u, 1u, 3u }) {
		REQUIRE(File::WriteAllBytes(path, std::vector<uint8_t>(size, 42)));
		CHECK_FALSE(File::ReadObject<uint32_t>(path));
	}
	for (uint32_t value : { 0u, 0x12345678u }) {
		REQUIRE(File::WriteObject(path, value));
		CHECK(File::ReadObject<uint32_t>(path) == value);
	}
}

TEST_CASE("Atomic writes preserve unrelated siblings and publish only complete files") {
	TempDir dir("FunkeAtomic");
	const auto path = dir.File("sample");
	REQUIRE(File::WriteAllText(path + ".tmp", "unrelated"));
	REQUIRE(File::WriteAllText(path, "old"));
	FileTesting::FailNextClose();
	CHECK_FALSE(File::WriteAllText(path, "lost"));
	CHECK(File::ReadAllText(path) == "old");
	const std::vector<uint8_t> bytes(131072, 'b');
	const std::string text(131072, 't');
	FileTesting::FailNextClose();
	CHECK_FALSE(File::WriteAllBytes(path, bytes));
	CHECK(File::ReadAllText(path) == "old");
	std::barrier start(2);
	for (int i = 0; i < 24; ++i) {
		auto writer = std::async(std::launch::async, [&] {
			start.arrive_and_wait();
			return File::WriteAllBytes(path, bytes);
		});
		start.arrive_and_wait();
		CHECK(File::WriteAllText(path, text));
		CHECK(writer.get());
		const auto actual = File::ReadAllText(path);
		CHECK((actual == text || actual == std::string(bytes.begin(), bytes.end())));
	}
	CHECK(File::ReadAllText(path + ".tmp") == "unrelated");
	CHECK(std::distance(fs::directory_iterator(dir.Root), fs::directory_iterator{}) == 2);
}

TEST_CASE("Android payload retries failed files and marker publication, skips a complete install and updates") {
	TempDir dir("FunkePayload");
	const auto root = dir.Root / "payload";
	const auto marker = root / ".payload-hash";
	std::string version = "first", error;
	int reads = 0;
	bool failFile = true, blockMarker = false;
	auto read = [&](const std::string& name, std::string& data) {
		if (name == "funke-payload.txt") {
			data = version + "\r\ngame/data.bin\r\n";
			return true;
		}
		if (name != "payload/game/data.bin") return false;
		++reads;
		data = version + std::string("\0\r\n", 3);
		if (failFile) FileTesting::FailNextClose();
		if (blockMarker) fs::create_directories(marker);
		return true;
	};
	using Android::PayloadResult;
	auto install = [&](const std::string& name, const fs::path& target, std::span<char>) {
		std::string data;
		return read(name, data) && File::WriteAllText(Path::ToUtf8(target), data);
	};
	auto extract = [&] { return Android::ExtractPayload(root, read, install, error); };
	CHECK(extract() == PayloadResult::Failed);
	CHECK_FALSE(fs::exists(marker));
	failFile = false;
	blockMarker = true;
	CHECK(extract() == PayloadResult::Failed);
	CHECK_FALSE(fs::is_regular_file(marker));
	blockMarker = false;
	REQUIRE(extract() == PayloadResult::Installed);
	CHECK(reads == 3);
	REQUIRE(extract() == PayloadResult::Current);
	CHECK(reads == 3);
	version = "second";
	REQUIRE(extract() == PayloadResult::Installed);
	CHECK(reads == 4);
	CHECK(File::ReadAllText(Path::ToUtf8(root / "game/data.bin")) == std::string("second\0\r\n", 9));
	REQUIRE(File::WriteAllText(Path::ToUtf8(marker), version));
	REQUIRE(extract() == PayloadResult::Installed);
	CHECK(reads == 5);
}

TEST_CASE("Android payload streaming handles partial reads, truncation and empty entries") {
	const std::string source("a\0b\r\n0123456789", 15);
	char buffer[4];
	for (size_t size : { size_t(0), size_t(4), source.size(), source.size() + 1 }) {
		size_t offset = 0;
		std::string output;
		const bool ok = Android::CopyPayloadBytes(size, buffer, [&](char* bytes, size_t count) {
			CHECK(count <= sizeof(buffer));
			const size_t read = source.copy(bytes, std::min<size_t>(count, 3), offset);
			offset += read;
			return read;
		}, [&](const char* bytes, size_t count) { output.append(bytes, count); });
		CHECK(ok == (size <= source.size()));
		CHECK(output == source.substr(0, size));
	}
}

TEST_CASE("Android payload does not mark a partial update as installed") {
	TempDir dir("FunkePayloadUpdate");
	const auto root = dir.Root / "payload";
	fs::create_directories(root);
	REQUIRE(File::WriteAllText(Path::ToUtf8(root / "obsolete"), "old"));
	bool full = true;
	auto manifest = [](const std::string&, std::string& data) {
		data = "new\nfirst\nsecond\n";
		return true;
	};
	auto install = [&](const std::string& name, const fs::path& path, std::span<char> buffer) {
		CHECK(buffer.size() == 128 * 1024);
		if (full && name == "payload/second") return false;
		return File::WriteAllText(Path::ToUtf8(path), name);
	};
	std::string error;
	CHECK(Android::ExtractPayload(root, manifest, install, error) == Android::PayloadResult::Failed);
	CHECK_FALSE(fs::exists(root / ".payload-hash"));
	CHECK_FALSE(fs::exists(root / "obsolete"));
	full = false;
	CHECK(Android::ExtractPayload(root, manifest, install, error) == Android::PayloadResult::Installed);
	CHECK(File::ReadAllText(Path::ToUtf8(root / "second")) == "payload/second");
}

TEST_CASE("ReadAllText preserves short reads, complete blocks and binary characters") {
	TempDir dir("FunkeTextRead");
	const auto path = dir.File("data.txt");
	for (const int size : { 0, 1, 16383, 16384, 16385, 65536, 65539 }) {
		CAPTURE(size);
		std::string text(size, 'a');
		if (size >= 4) text.replace(size - 4, 4, "\r\n\0z", 4);
		REQUIRE(File::WriteAllText(path, text));
		CHECK(File::ReadAllText(path) == text);
	}
}

TEST_CASE("KnownFileStamps tells external edits apart from recorded state")
{
	TempDir dir("FunkeFileStampTest");
	const std::string path = dir.File("clip.txt");
	REQUIRE(File::WriteAllText(path, "one"));

	CHECK_FALSE(KnownFileStamps::HasChangedOnDisk(path)); // never recorded

	KnownFileStamps::Record(path);
	CHECK_FALSE(KnownFileStamps::HasChangedOnDisk(path));

	REQUIRE(File::WriteAllText(path, "changed by another tool"));
	CHECK(KnownFileStamps::HasChangedOnDisk(path));

	KnownFileStamps::Record(path);
	CHECK_FALSE(KnownFileStamps::HasChangedOnDisk(path));

	std::error_code ec;
	fs::remove(Path::FromUtf8(path), ec);
	CHECK(KnownFileStamps::HasChangedOnDisk(path));

	KnownFileStamps::Forget(path);
	CHECK_FALSE(KnownFileStamps::HasChangedOnDisk(path));
}

TEST_CASE("FileStamp preserves filesystem results and observes each new file state")
{
	TempDir dir("FunkeStampSnapshot");
	const auto reference = [](const fs::path& path) {
		FileStamp stamp;
		std::error_code error;
		stamp.WriteTime = fs::last_write_time(path, error);
		if (error) return FileStamp{};
		stamp.Size = fs::file_size(path, error);
		if (error) return FileStamp{};
		stamp.Exists = true;
		return stamp;
	};
	const auto check = [&](const fs::path& path) {
		CHECK(FileStamp::Read(Path::ToUtf8(path)) == reference(path));
	};
	const auto file = dir.Root / Path::FromUtf8("größe.txt");
	CHECK(FileStamp::Read("") == FileStamp{});
	check(file);
	check(dir.Root);
	REQUIRE(File::WriteAllText(Path::ToUtf8(file), "one"));
	check(file);
	const auto before = FileStamp::Read(Path::ToUtf8(file));
	REQUIRE(before.Exists);
	CHECK(before.Size == 3);
	REQUIRE(File::WriteAllText(Path::ToUtf8(file), "longer contents"));
	fs::last_write_time(file, before.WriteTime);
	check(file);
	CHECK(FileStamp::Read(Path::ToUtf8(file)) != before);
	const auto replacement = dir.Root / "replacement.txt";
	REQUIRE(File::WriteAllText(Path::ToUtf8(replacement), "replacement"));
	fs::remove(file);
	fs::rename(replacement, file);
	check(file);
	const auto alias = dir.Root / "alias.txt";
	fs::create_hard_link(file, alias);
	check(alias);
	CHECK(FileStamp::Read(Path::ToUtf8(alias)) == FileStamp::Read(Path::ToUtf8(file)));
	std::error_code error;
	const auto link = dir.Root / "symbolic.txt";
	fs::create_symlink(file, link, error);
	if (!error) {
		check(link);
		CHECK(FileStamp::Read(Path::ToUtf8(link)) == FileStamp::Read(Path::ToUtf8(file)));
		fs::remove(file);
		check(link);
	}
	else {
		MESSAGE("Symbolic-link check unavailable: " << error.message());
		fs::remove(file);
	}
	check(file);
	check(alias);
}

TEST_CASE("Scene save and load record the file stamp; external writes show up as changes")
{
	TempDir dir("FunkeSceneStampTest");
	const std::string path = dir.File("Level.scene");

	auto scene = Scene::CreateDetachedScene("Level");
	scene->CreateEntity("Hero");
	REQUIRE(SceneSerializer::SaveToFile(*scene, path, SceneSerializationFormat::Json, false));
	CHECK_FALSE(KnownFileStamps::HasChangedOnDisk(path));

	std::string text = File::ReadAllText(path);
	text += "\n";
	REQUIRE(File::WriteAllText(path, text));
	CHECK(KnownFileStamps::HasChangedOnDisk(path));

	auto reloaded = Scene::CreateDetachedScene("Level");
	REQUIRE(SceneSerializer::LoadFromFile(*reloaded, path));
	CHECK_FALSE(KnownFileStamps::HasChangedOnDisk(path));
}

TEST_CASE("Format conversion keeps a current stamp current but never hides a pending external edit")
{
	TempDir dir("FunkeConvertStampTest");
	const std::string path = dir.File("Level.scene");

	auto scene = Scene::CreateDetachedScene("Level");
	scene->CreateEntity("Hero");
	REQUIRE(SceneSerializer::SaveToFile(*scene, path, SceneSerializationFormat::Json, false));

	REQUIRE(SceneSerializer::ConvertFileFormat(path, SceneSerializationFormat::Binary));
	CHECK_FALSE(KnownFileStamps::HasChangedOnDisk(path));

	REQUIRE(SceneSerializer::ConvertFileFormat(path, SceneSerializationFormat::Json));
	std::string text = File::ReadAllText(path);
	text += "\n";
	REQUIRE(File::WriteAllText(path, text));
	REQUIRE(SceneSerializer::ConvertFileFormat(path, SceneSerializationFormat::Binary));
	CHECK(KnownFileStamps::HasChangedOnDisk(path));
}
