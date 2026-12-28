#include <doctest/doctest.h>
#include "Assets/AssetBundle.hpp"
#include "Assets/AssetRegistry.hpp"
#include "Core/Exceptions.hpp"
#include "Audio/Audio.hpp"
#include "Graphics/ImageProcessing.hpp"
#include "Graphics/ImageData.hpp"
#include "Graphics/Texture2D.hpp"
#include "Graphics/Text/Font.hpp"
#include "Project/ProjectManager.hpp"
#include "Serialization/File.hpp"
#include "Serialization/FileStamp.hpp"
#include <algorithm>
#include <chrono>
#include <future>
#include <fstream>

using namespace Funke;

namespace {
	constexpr AssetBundleCompression k_Compressions[] = {
		AssetBundleCompression::None, AssetBundleCompression::LZ4, AssetBundleCompression::Zstd
	};
	template<typename T> T ReadLittleEndian(const std::vector<std::uint8_t>& bytes, size_t offset) {
		T value = 0;
		for (size_t i = 0; i < sizeof(T); ++i) value |= static_cast<T>(bytes[offset + i]) << (i * 8);
		return value;
	}
	template<typename T> void WriteLittleEndian(std::vector<std::uint8_t>& bytes, size_t offset, T value) {
		for (size_t i = 0; i < sizeof(T); ++i) bytes[offset + i] = static_cast<std::uint8_t>(value >> (i * 8));
	}
	struct BundleFixture {
		std::filesystem::path Root = std::filesystem::temp_directory_path() / ("funke-bundles-"
			+ std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
		BundleFixture() { std::filesystem::create_directories(Root / "Assets"); }
		~BundleFixture() {
			ProjectManager::SetCurrentProject(nullptr);
			AssetBundle::UnmountAll();
			std::error_code error;
			std::filesystem::remove_all(Root, error);
		}
		void Write(const std::string& name, const std::string& text) {
			const auto file = Root / "Assets" / Path::FromUtf8(name);
			std::filesystem::create_directories(file.parent_path());
			REQUIRE(File::WriteAllText(Path::ToUtf8(file), text));
		}
		void Pack(AssetBundleCompression compression) {
			std::vector<std::filesystem::path> files;
			for (const auto& entry : std::filesystem::recursive_directory_iterator(Root / "Assets"))
				if (entry.is_regular_file()) files.push_back(entry.path().lexically_relative(Root / "Assets"));
			std::string error;
			REQUIRE_MESSAGE(AssetBundle::Write(Root / "Assets", Root / "Assets.fbundle", files, compression, error), error);
			std::filesystem::remove_all(Root / "Assets");
			REQUIRE_MESSAGE(AssetBundle::MountProject(Root, error), error);
		}
	};
}

TEST_CASE("Asset bundles round trip compressed and stored files without extraction") {
	for (auto compression : k_Compressions) {
		CAPTURE(AssetBundle::CompressionName(compression));
		BundleFixture fixture;
		const std::string payload = std::string(16000, 'x') + std::string("\0\1\2", 3);
		fixture.Write("Nested/test.bin", payload);
		fixture.Write("empty.txt", "");
		fixture.Write("umlaute-\xc3\xa4.txt", "unicode");
		fixture.Pack(compression);
		if (compression != AssetBundleCompression::None) CHECK(std::filesystem::file_size(fixture.Root / "Assets.fbundle") < payload.size());
		const auto file = fixture.Root / "Assets/Nested/test.bin";
		CHECK_FALSE(std::filesystem::exists(file));
		CHECK(File::Exists(Path::ToUtf8(file)));
		CHECK(File::IsRegularFile(file));
		CHECK(File::IsDirectory(fixture.Root / "Assets/Nested"));
		CHECK(File::ReadAllText(Path::ToUtf8(file)) == payload);
		CHECK(File::ReadAllText(Path::ToUtf8(fixture.Root / "Assets" / Path::FromUtf8("umlaute-\xc3\xa4.txt"))) == "unicode");
		CHECK(File::ReadAllBytes(Path::ToUtf8(fixture.Root / "Assets/empty.txt")).empty());
		CHECK(FileStamp::Read(Path::ToUtf8(file)).Exists);
		CHECK(FileStamp::Read(Path::ToUtf8(file)).Size == payload.size());
		std::error_code error;
		CHECK(File::ListFiles(fixture.Root / "Assets", false, error).size() == 2);
		CHECK_FALSE(error);
		CHECK(File::ListFiles(fixture.Root / "Assets", true, error).size() == 3);
		CHECK_FALSE(error);
		fixture.Write("StreamingAssets/raw.txt", "loose");
		CHECK(File::ListFiles(fixture.Root / "Assets", true, error).size() == 4);
		std::vector<std::future<std::string>> reads;
		for (int i = 0; i < 8; ++i) reads.push_back(std::async(std::launch::async, [file] { return File::ReadAllText(Path::ToUtf8(file)); }));
		for (auto& read : reads) CHECK(read.get() == payload);
		AssetBundle::UnmountAll();
		CHECK_FALSE(File::Exists(Path::ToUtf8(file)));
		CHECK(File::Exists(Path::ToUtf8(fixture.Root / "Assets/StreamingAssets/raw.txt")));
	}
}

TEST_CASE("Asset bundles reject unsafe paths truncated indices and corrupt payloads") {
	BundleFixture fixture;
	fixture.Write("one.bin", std::string(4096, 'a'));
	std::string error;
	CHECK_FALSE(AssetBundle::Write(fixture.Root / "Assets", fixture.Root / "bad.fbundle", { "../outside" }, false, error));
	CHECK_FALSE(AssetBundle::Write(fixture.Root / "Assets", fixture.Root / "bad.fbundle", { "one.bin", "one.bin" }, false, error));
	for (auto compression : k_Compressions) {
		CAPTURE(AssetBundle::CompressionName(compression));
		const auto archive = fixture.Root / (std::string(AssetBundle::CompressionName(compression)) + ".fbundle");
		REQUIRE(AssetBundle::Write(fixture.Root / "Assets", archive, { "one.bin" }, compression, error));
		AssetBundle bundle;
		REQUIRE(bundle.Open(archive, error));
		auto bytes = File::ReadAllBytes(Path::ToUtf8(archive));
		bytes[22] ^= 0x40;
		REQUIRE(File::WriteAllBytes(Path::ToUtf8(archive), bytes));
		std::vector<std::uint8_t> result;
		CHECK_FALSE(bundle.Read("one.bin", result, error));
		CHECK_FALSE(error.empty());
		CHECK(result.empty());
		bytes.pop_back();
		REQUIRE(File::WriteAllBytes(Path::ToUtf8(archive), bytes));
		CHECK_FALSE(bundle.Open(archive, error));
		CHECK_FALSE(bundle.Contains("one.bin"));
	}
}

TEST_CASE("Asset bundles reject decoded size and compression ratio amplification") {
	BundleFixture fixture;
	fixture.Write("one.bin", std::string(4096, 'a'));
	const auto archive = fixture.Root / "amplification.fbundle";
	std::string error;
	REQUIRE(AssetBundle::Write(fixture.Root / "Assets", archive, { "one.bin" }, AssetBundleCompression::Zstd, error));
	const auto original = File::ReadAllBytes(Path::ToUtf8(archive));
	REQUIRE(original.size() >= 20);
	const auto indexOffset = static_cast<size_t>(ReadLittleEndian<std::uint64_t>(original, 12));
	REQUIRE(indexOffset <= original.size() - sizeof(std::uint32_t));
	const auto pathSize = static_cast<size_t>(ReadLittleEndian<std::uint32_t>(original, indexOffset));
	const auto sizeOffset = indexOffset + sizeof(std::uint32_t) + pathSize + sizeof(std::uint64_t);
	REQUIRE(sizeOffset <= original.size() - 2 * sizeof(std::uint64_t));
	const auto storedSize = ReadLittleEndian<std::uint64_t>(original, sizeOffset + sizeof(std::uint64_t));
	REQUIRE(storedSize > 0);
	REQUIRE(storedSize * 1024ull < 2ull * 1024ull * 1024ull);
	REQUIRE(ReadLittleEndian<std::uint32_t>(original, original.size() - sizeof(std::uint32_t))
		== static_cast<std::uint32_t>(AssetBundleCompression::Zstd));

	SUBCASE("decoded entry limit") {
		auto bytes = original;
		WriteLittleEndian(bytes, sizeOffset, 256ull * 1024ull * 1024ull + 1ull);
		REQUIRE(File::WriteAllBytes(Path::ToUtf8(archive), bytes));
		AssetBundle bundle;
		CHECK_FALSE(bundle.Open(archive, error));
		CHECK(bundle.Files().empty());
	}
	SUBCASE("compression ratio limit") {
		auto bytes = original;
		WriteLittleEndian(bytes, sizeOffset, 2ull * 1024ull * 1024ull);
		REQUIRE(File::WriteAllBytes(Path::ToUtf8(archive), bytes));
		AssetBundle bundle;
		CHECK_FALSE(bundle.Open(archive, error));
		CHECK(bundle.Files().empty());
	}
}

TEST_CASE("Asset bundle writer preserves payloads above the safe compression ratio") {
	BundleFixture fixture;
	const std::string payload(2 * 1024 * 1024, 'x');
	fixture.Write("repeated.bin", payload);
	const auto archive = fixture.Root / "high-ratio.fbundle";
	std::string error;
	REQUIRE(AssetBundle::Write(fixture.Root / "Assets", archive, { "repeated.bin" }, AssetBundleCompression::Zstd, error));
	const auto archiveBytes = File::ReadAllBytes(Path::ToUtf8(archive));
	REQUIRE(archiveBytes.size() >= sizeof(std::uint32_t));
	CHECK(ReadLittleEndian<std::uint32_t>(archiveBytes, archiveBytes.size() - sizeof(std::uint32_t)) == 0);
	AssetBundle bundle;
	REQUIRE(bundle.Open(archive, error));
	std::vector<std::uint8_t> decoded;
	REQUIRE(bundle.Read("repeated.bin", decoded, error));
	CHECK(std::string(decoded.begin(), decoded.end()) == payload);
}

TEST_CASE("Native exceptions match standard base types within and across the engine library") {
	CHECK_THROWS_AS(throw std::runtime_error("local exception"), const std::exception&);
	CHECK_THROWS_AS(ThrowError(FunkeErrorCode::InvalidArgument, "engine exception"), const std::exception&);
}

TEST_CASE("Asset bundles discover GUIDs and nested scene names without a registry manifest") {
	BundleFixture fixture;
	fixture.Write("Levels/Nested.scene", "{}");
	fixture.Write("Levels/Nested.scene.meta", R"({"AssetGUID":"123456789","kind":4})");
	fixture.Pack(AssetBundleCompression::Zstd);
	auto project = std::make_unique<FunkeProject>();
	project->RootDirectory = Path::ToUtf8(fixture.Root);
	project->AssetsDirectory = Path::ToUtf8(fixture.Root / "Assets");
	project->ScenesDirectory = Path::ToUtf8(fixture.Root / "Assets/Scenes");
	CHECK(File::Exists(project->GetSceneFilePath("Nested")));
	ProjectManager::SetCurrentProject(std::move(project), true);
	AssetRegistry::Sync();
	CHECK(File::Exists(AssetRegistry::ResolvePath(123456789)));
	CHECK(AssetRegistry::GetKind(123456789) == AssetKind::Scene);
}

TEST_CASE("Asset bundle mounts resolve aliases with missing virtual descendants") {
	for (auto compression : k_Compressions) {
		CAPTURE(AssetBundle::CompressionName(compression));
		BundleFixture fixture;
		fixture.Write("Nested/Main.scene", R"({"SceneName":"Alias Scene","Entities":[]})");
		fixture.Write("Nested/Main.scene.meta", R"({"AssetGUID":"123456789","kind":4})");
		fixture.Pack(compression);
		const auto alias = fixture.Root / "Alias";
		std::error_code error;
		std::filesystem::create_directory_symlink(fixture.Root, alias, error);
		if (error) {
			MESSAGE("Directory symlinks unavailable: ", error.message());
			continue;
		}
		const auto viaAlias = alias / "Assets/Nested/Main.scene";
		CAPTURE(viaAlias);
		CAPTURE(Path::CanonicalIdentity(viaAlias));
		CHECK(File::Exists(Path::ToUtf8(viaAlias)));
		CHECK(File::IsDirectory(alias / "Assets/Nested"));
		CHECK(File::ReadAllText(Path::ToUtf8(viaAlias)) == File::ReadAllText(Path::ToUtf8(fixture.Root / "Assets/Nested/Main.scene")));
		CHECK_FALSE(File::Exists(Path::ToUtf8(alias / "Assets/../Nested/Main.scene")));
		CHECK_FALSE(File::IsDirectory(alias / "AssetsSibling"));
		auto project = std::make_unique<FunkeProject>();
		project->RootDirectory = Path::ToUtf8(alias);
		project->AssetsDirectory = Path::ToUtf8(alias / "Assets");
		project->ScenesDirectory = Path::ToUtf8(alias / "Assets/Scenes");
		ProjectManager::SetCurrentProject(std::move(project), true);
		AssetRegistry::Sync();
		CHECK(File::Exists(AssetRegistry::ResolvePath(123456789)));
		CHECK(AssetRegistry::GetKind(123456789) == AssetKind::Scene);
		ProjectManager::SetCurrentProject(nullptr);
		std::filesystem::remove(alias);
	}
}

TEST_CASE("Asset bundles feed image audio and font decoders") {
	for (auto compression : k_Compressions) {
		CAPTURE(AssetBundle::CompressionName(compression));
		BundleFixture fixture;
		const auto repo = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path().parent_path();
		const auto font = repo / "Funke-Runtime/FunkeAssets/Fonts/IBMPlexSansCondensed-Regular.ttf";
		REQUIRE(std::filesystem::is_regular_file(font));
		std::filesystem::copy_file(font, fixture.Root / "Assets/font.ttf");
		const unsigned char png[] = {137,80,78,71,13,10,26,10,0,0,0,13,73,72,68,82,0,0,0,1,0,0,0,1,8,4,0,0,0,181,28,12,2,0,0,0,11,73,68,65,84,120,218,99,252,255,31,0,3,3,2,0,239,191,105,107,0,0,0,0,73,69,78,68,174,66,96,130};
		REQUIRE(File::WriteAllBytes(Path::ToUtf8(fixture.Root / "Assets/image.png"), std::vector<std::uint8_t>(std::begin(png), std::end(png))));
		std::string wav = "RIFF";
		auto number = [&](std::uint32_t value, int count) { for (int i = 0; i < count; ++i) wav += static_cast<char>((value >> (i * 8)) & 255); };
		number(40, 4); wav += "WAVEfmt "; number(16, 4); number(1, 2); number(1, 2);
		number(8000, 4); number(16000, 4); number(2, 2); number(16, 2); wav += "data"; number(4, 4); number(0, 4);
		fixture.Write("sound.wav", wav);
		fixture.Pack(compression);
		const auto imagePath = Path::ToUtf8(fixture.Root / "Assets/image.png");
		REQUIRE(ImageProcessing::LoadFile(Path::FromUtf8(imagePath)) != nullptr);
		REQUIRE(Texture2D::DecodeFileToCpu(imagePath.c_str(), false) != nullptr);
		REQUIRE(Font::PrepareFromFile(Path::ToUtf8(fixture.Root / "Assets/font.ttf"), 16) != nullptr);
		Audio audio;
		REQUIRE(audio.LoadFromFile(Path::ToUtf8(fixture.Root / "Assets/sound.wav")));
		CHECK(audio.GetFrameCount() == 2);
	}
}

TEST_CASE("Asset bundles record the selected codec and reject unknown codecs") {
	for (auto compression : k_Compressions) {
		CAPTURE(AssetBundle::CompressionName(compression));
		BundleFixture fixture;
		fixture.Write("data.bin", std::string(16000, 'x'));
		const auto archive = fixture.Root / "codec.fbundle";
		std::string error;
		REQUIRE(AssetBundle::Write(fixture.Root / "Assets", archive, { "data.bin" }, compression, error));
		auto bytes = File::ReadAllBytes(Path::ToUtf8(archive));
		REQUIRE(bytes.size() >= 24);
		CHECK(bytes[bytes.size() - 4] == static_cast<std::uint8_t>(compression));
		if (compression == AssetBundleCompression::Zstd) {
			CHECK(bytes[20] == 0x28);
			CHECK(bytes[21] == 0xb5);
			CHECK(bytes[22] == 0x2f);
			CHECK(bytes[23] == 0xfd);
		}
		bytes[bytes.size() - 4] = 99;
		REQUIRE(File::WriteAllBytes(Path::ToUtf8(archive), bytes));
		AssetBundle bundle;
		CHECK_FALSE(bundle.Open(archive, error));
		CHECK_FALSE(error.empty());
		CHECK_FALSE(AssetBundle::Write(fixture.Root / "Assets", archive, {}, static_cast<AssetBundleCompression>(99), error));
	}
}

TEST_CASE("Asset bundles store small incompressible files without compression overhead") {
	for (auto compression : k_Compressions) {
		BundleFixture fixture;
		fixture.Write("small.bin", "abcd");
		fixture.Pack(compression);
		const auto bytes = File::ReadAllBytes(Path::ToUtf8(fixture.Root / "Assets.fbundle"));
		REQUIRE(bytes.size() >= 24);
		CHECK(bytes[bytes.size() - 4] == 0);
		CHECK(File::ReadAllText(Path::ToUtf8(fixture.Root / "Assets/small.bin")) == "abcd");
	}
}

TEST_CASE("Asset bundles preserve the legacy boolean writer format") {
	BundleFixture fixture;
	fixture.Write("data.bin", std::string(4096, 'x'));
	std::string error;
	for (bool compress : { false, true }) {
		const auto legacy = fixture.Root / (compress ? "legacy-lz4.fbundle" : "legacy-none.fbundle");
		const auto explicitCodec = fixture.Root / (compress ? "lz4.fbundle" : "none.fbundle");
		REQUIRE(AssetBundle::Write(fixture.Root / "Assets", legacy, { "data.bin" }, compress, error));
		REQUIRE(AssetBundle::Write(fixture.Root / "Assets", explicitCodec, { "data.bin" },
			compress ? AssetBundleCompression::LZ4 : AssetBundleCompression::None, error));
		CHECK(File::ReadAllBytes(Path::ToUtf8(legacy)) == File::ReadAllBytes(Path::ToUtf8(explicitCodec)));
	}
}

TEST_CASE("Mounted directory queries respect path boundaries, spelling and mount lifetime") {
	BundleFixture fixture;
	fixture.Write("Art/Tree.bin", "a");
	fixture.Write("Art/Props/Rock.bin", "b");
	fixture.Write("Art2/Tree.bin", "c");
	fixture.Write("Index.txt", "d");
	fixture.Pack(AssetBundleCompression::None);
	const auto project = Path::CanonicalIdentity(fixture.Root);
	const auto assets = project / "Assets";
	const auto art = assets / "Art";
	CHECK(AssetBundle::IsMountedDirectory(art));
	CHECK_FALSE(AssetBundle::IsMountedDirectory(assets / "Ar"));
	CHECK_FALSE(AssetBundle::IsMountedDirectory(art / "Tree.bin"));
	CHECK(AssetBundle::ListMounted(project, false).empty());
	CHECK(AssetBundle::ListMounted(project, true).size() == 4);
	CHECK(AssetBundle::ListMounted(assets, false).size() == 1);
	CHECK(AssetBundle::ListMounted(art, true).size() == 2);
	const auto direct = AssetBundle::ListMounted(art, false);
	REQUIRE(direct.size() == 1);
	CHECK(direct.front() == art / "Tree.bin");
	CHECK_FALSE(AssetBundle::ContainsMounted(art / ".." / ".." / "Art" / "Tree.bin"));
#ifdef FNK_PLATFORM_WINDOWS
	CHECK(AssetBundle::ListMounted(assets / "art", false) == direct);
#endif
	std::filesystem::create_directories(art);
	CHECK(AssetBundle::ListMounted(art, false) == direct);
	CHECK(AssetBundle::ContainsMounted(art / "Tree.bin"));
	AssetBundle::UnmountAll();
	CHECK_FALSE(AssetBundle::IsMountedDirectory(art));
	CHECK(AssetBundle::ListMounted(project, true).empty());
}

TEST_CASE("Bundle packing keeps sorted output across batches and cleans up after failed reads") {
	BundleFixture fixture;
	const auto root = fixture.Root / "Assets";
	std::filesystem::create_directories(root / "Items");
	std::vector<std::filesystem::path> names;
	for (int i = 0; i < 260; ++i) {
		const std::string name = "Items/" + std::to_string(i) + ".bin";
		names.emplace_back(name);
		std::ofstream out(root / names.back(), std::ios::binary);
		REQUIRE(out.good());
		out << std::string(i * 3, 'a') << i;
	}
	const auto first = fixture.Root / "first.fbundle";
	const auto second = fixture.Root / "second.fbundle";
	std::string error;
	const auto sibling = Path::ToUtf8(fixture.Root / "second.fbundle.tmp");
	REQUIRE(File::WriteAllText(sibling, "unrelated"));
	REQUIRE(AssetBundle::Write(root, first, names, AssetBundleCompression::Zstd, error));
	std::reverse(names.begin(), names.end());
	REQUIRE(AssetBundle::Write(root, second, names, AssetBundleCompression::Zstd, error));
	const auto expected = File::ReadAllBytes(Path::ToUtf8(first));
	CHECK(File::ReadAllBytes(Path::ToUtf8(second)) == expected);
	AssetBundle bundle;
	REQUIRE(bundle.Open(first, error));
	CHECK(bundle.Files().size() == names.size());
	for (int i : { 0, 7, 152, 259 }) {
		std::vector<uint8_t> bytes;
		REQUIRE(bundle.Read("Items/" + std::to_string(i) + ".bin", bytes, error));
		CHECK(std::string(bytes.begin(), bytes.end()) == std::string(i * 3, 'a') + std::to_string(i));
	}

	names.emplace_back("Z-missing.bin");
	CHECK_FALSE(AssetBundle::Write(root, second, names, AssetBundleCompression::Zstd, error));
	CHECK_FALSE(error.empty());
	CHECK(File::ReadAllText(sibling) == "unrelated");
	CHECK(File::ReadAllBytes(Path::ToUtf8(second)) == expected);
}
