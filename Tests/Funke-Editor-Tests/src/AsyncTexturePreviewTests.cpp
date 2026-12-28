#if defined(_MSC_VER)
#define _CRT_SECURE_NO_WARNINGS
#endif
#include <doctest/doctest.h>
#include "Gui/AsyncTexturePreview.hpp"
#include "Editor/ProjectFolders.hpp"
#include "Jobs/JobSystem.hpp"
#include "Gui/AssetPreview3DCache.hpp"
#include "Core/Application.hpp"
#include "Core/UUID.hpp"
#include "DevTools/RunAutomation.hpp"
#include "Utils/Process.hpp"
#include "Video/VideoDecoder.hpp"
#include "Serialization/Path.hpp"
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <atomic>
#include <chrono>
#include <future>
#include <stdexcept>
#include <thread>

using namespace Funke;
using namespace std::chrono_literals;

namespace {
	bool WaitResult(PreviewDecodeQueue& queue, PreviewDecodeQueue::Result& result) {
		const auto deadline = std::chrono::steady_clock::now() + 3s;
		while (std::chrono::steady_clock::now() < deadline) {
			if (queue.Take(result)) return true;
			std::this_thread::sleep_for(1ms);
		}
		return false;
	}
	std::shared_ptr<TexturePreview> Request(const char* path) {
		return std::make_shared<TexturePreview>(path, Filter::Point, false);
	}
}

TEST_CASE("Project folder refresh keeps visible empty folders and orders search results by filename") {
	namespace fs = std::filesystem;
	const auto root = fs::temp_directory_path() / ("funke_folders_" + std::to_string(static_cast<uint64_t>(Funke::UUID())));
	REQUIRE(fs::create_directory(root));
	struct Cleanup {
		fs::path Root;
		~Cleanup() { std::error_code error; fs::remove_all(Root, error); }
	} cleanup{root};
	for (const auto* folder : { "A/empty", "B", "C", "D", "E", ".hidden/nested", "bad.corrupt", "ignore.META" })
		fs::create_directories(root / folder);
	std::ofstream(root / "A/z.txt") << "z";
	std::ofstream(root / "B/a.txt") << "a";
	std::ofstream(root / "B/a.txt.meta") << "{}";
	std::error_code error;
	fs::create_directory_symlink(root / "A", root / "link", error);
	const bool linked = !error;
	const auto shown = root / "A";
	const auto stamp = fs::last_write_time(shown);
	CHECK_FALSE(UIEditor::ProjectFolderNeedsRefresh(shown, stamp, { root / "B" }));
	CHECK(UIEditor::ProjectFolderNeedsRefresh(shown, stamp, { root / "B", shown }));
	CHECK(UIEditor::ProjectFolderNeedsRefresh(shown, stamp - 1s, { root / "B" }));
	if (linked) CHECK(UIEditor::ProjectFolderNeedsRefresh(shown, stamp, { root / "link" }));
	auto folders = UIEditor::ListProjectFolders(root);
	std::sort(folders.begin(), folders.end());
	std::vector<fs::path> expected{root / "A", root / "A/empty", root / "B", root / "C", root / "D", root / "E"};
	if (linked) expected.push_back(root / "link");
	CHECK(folders == expected);

	UIEditor::ProjectFolderListing listing;
	for (const auto* file : { "A/z.txt", "B/a.txt.meta", "B/a.txt", "A/empty", ".hidden", "bad.corrupt" })
		listing.Add(fs::directory_entry(root / file));
	listing.Sort();
	REQUIRE(listing.Entries.size() == 3);
	CHECK(listing.Entries[0].Folder);
	CHECK(listing.Entries[0].Name == "empty");
	CHECK(listing.Entries[1].Name == "a.txt");
	CHECK(listing.Entries[2].Name == "z.txt");
	fs::rename(root / "B", root / "Moved");
	folders = UIEditor::ListProjectFolders(root);
	CHECK(std::find(folders.begin(), folders.end(), root / "B") == folders.end());
	CHECK(std::find(folders.begin(), folders.end(), root / "Moved") != folders.end());
}

TEST_CASE("Project search refreshes changed file types in sparse and dense results") {
	namespace fs = std::filesystem;
	const auto root = fs::temp_directory_path() / ("funke_types_" + std::to_string(static_cast<uint64_t>(Funke::UUID())));
	struct Cleanup {
		fs::path Root;
		~Cleanup() { std::error_code error; fs::remove_all(Root, error); }
	} cleanup{root};
	for (int count : { 2, 32, 40 }) {
		const auto dir = root / std::to_string(count);
		REQUIRE(fs::create_directories(dir / "HitFolder"));
		for (int i = 1; i < count; ++i) std::ofstream(dir / ("Hit" + std::to_string(i))) << "file";
		UIEditor::ProjectAssetSearch search;
		search.Query = "Hit";
		search.Run(dir);
		REQUIRE(search.Found.size() == count);
		fs::rename(dir / "Hit1", dir / "Old");
		fs::rename(dir / "HitFolder", dir / "Hit1");
		fs::rename(dir / "Old", dir / "HitFolder");
		UIEditor::ProjectFolderListing listing;
		listing.AddSearchResults(search.Found);
		REQUIRE(listing.Entries.size() == count);
		for (const auto& entry : listing.Entries)
			CHECK(entry.Folder == fs::is_directory(dir / entry.Name));
	}
}

TEST_CASE("Project search rechecks removed hits and keeps sidecars with their own image") {
	namespace fs = std::filesystem;
	const auto root = fs::temp_directory_path() / ("funke_search_" + std::to_string(static_cast<uint64_t>(Funke::UUID())));
	REQUIRE(fs::create_directory(root));
	struct Cleanup {
		fs::path Root;
		~Cleanup() { std::error_code error; fs::remove_all(Root, error); }
	} cleanup{root};
	for (const auto* folder : { "A", "B", ".hidden", "stale.corrupt" }) {
		fs::create_directory(root / folder);
		std::ofstream(root / folder / "Hit.png") << "pixels";
		std::ofstream(root / folder / "Hit.png.meta") << R"({"sprites":[{"name":")" << folder << R"(","rect":[0,0,1,1]}]})";
	}
	for (int i = 0; i < 40; ++i) std::ofstream(root / "A" / ("Hit" + std::to_string(i) + ".txt")) << "text";

	UIEditor::ProjectAssetSearch cancelled;
	cancelled.Cancel = true;
	cancelled.Run(root);
	CHECK(cancelled.Found.empty());
	UIEditor::ProjectAssetSearch search;
	search.Query = "hIT";
	search.Run(root);
	REQUIRE(search.Found.size() == 42);
	CHECK_FALSE(search.Truncated);
	REQUIRE(fs::remove(root / "A/Hit5.txt"));
	UIEditor::ProjectFolderListing listing;
	listing.AddSearchResults(search.Found);
	listing.Sort();
	REQUIRE(listing.Entries.size() == 41);
	for (const auto& entry : listing.Entries) {
		CHECK(entry.Name != "Hit5.txt");
		if (entry.Name != "Hit.png") continue;
		const auto meta = listing.ReadTexture(Path::ToUtf8(entry.SearchPath), "Hit.png");
		REQUIRE(meta.Sprites.size() == 1);
		CHECK(meta.Sprites.front().Name == Path::ToUtf8(entry.SearchPath.parent_path().filename()));
	}
	const auto sidecar = root / "A/Hit.png.meta";
	const auto stamp = fs::last_write_time(sidecar);
	std::ofstream(sidecar) << R"({"sprites":[{"name":"Changed","rect":[0,0,1,1]}]})";
	fs::last_write_time(sidecar, stamp);
	UIEditor::ProjectFolderListing refreshed;
	refreshed.AddSearchResults(search.Found);
	const auto meta = refreshed.ReadTexture(Path::ToUtf8(root / "A/Hit.png"), "Hit.png");
	REQUIRE(meta.Sprites.size() == 1);
	CHECK(meta.Sprites.front().Name == "Changed");
}

TEST_CASE("Project search preserves traversal order across worker batches and at the result limit") {
	namespace fs = std::filesystem;
	const auto root = fs::temp_directory_path() / ("funke_search_order_" + std::to_string(static_cast<uint64_t>(Funke::UUID())));
	REQUIRE(fs::create_directory(root));
	const bool ownPool = !JobSystem::IsInitialized();
	if (ownPool) JobSystem::Initialize(JobSystemSpec{ 3 });
	struct Cleanup {
		fs::path Root;
		bool OwnPool;
		~Cleanup() {
			if (OwnPool) JobSystem::Shutdown();
			std::error_code error;
			fs::remove_all(Root, error);
		}
	} cleanup{root, ownPool};

	// Choose branches by actual enumeration order. The first 32 have no hits.
	for (int i = 0; i < 72; ++i) fs::create_directory(root / std::to_string(i));
	std::vector<fs::path> branches;
	for (const auto& entry : fs::directory_iterator(root)) branches.push_back(entry.path());
	REQUIRE(branches.size() == 72);
	for (int i = 0; i < 1000; ++i)
		std::ofstream(branches[34 + i % 36] / ("Match" + std::to_string(i))) << i;

	const auto check = [&](bool truncated) {
		std::vector<fs::path> expected;
		for (const auto& entry : fs::recursive_directory_iterator(root))
			if (entry.is_regular_file()) expected.push_back(entry.path());
		REQUIRE(expected.size() == (truncated ? 1001 : 1000));
		UIEditor::ProjectAssetSearch search;
		search.Query = "mAtCh";
		search.Run(root);
		REQUIRE(search.Found.size() == 1000);
		CHECK(search.Truncated == truncated);
		for (size_t i = 0; i < search.Found.size(); ++i)
			REQUIRE(search.Found[i].path() == expected[i]);
	};
	check(false);
	std::ofstream(branches.back() / "extraMatch") << "last";
	check(true);
}

TEST_CASE("Project grid reuse requires matching names, folder flags, order and full paths") {
	namespace fs = std::filesystem;
	const auto root = fs::temp_directory_path() / ("funke_tile_check_" + std::to_string(static_cast<uint64_t>(Funke::UUID())));
	REQUIRE(fs::create_directory(root));
	struct Cleanup {
		fs::path Root;
		~Cleanup() { std::error_code error; fs::remove_all(Root, error); }
	} cleanup{root};
	fs::create_directory(root / "Folder");
	std::ofstream(root / "note.txt") << "text";
	std::ofstream(root / "note.txt.meta") << "{}";
	const auto scan = [&] {
		UIEditor::ProjectFolderListing listing;
		for (const auto& entry : fs::directory_iterator(root)) listing.Add(entry);
		listing.Sort();
		return listing;
	};
	struct Tile { std::string Name, Path; bool Folder; };
	std::vector<Tile> tiles{ { "Folder", "Assets/Folder", true }, { "note.txt", "Assets/note.txt", false } };
	const auto listing = scan();
	REQUIRE(listing.MatchesTiles(tiles, "Assets"));
	CHECK(listing.Entries[1].DiskPath(root) == Path::ToUtf8(root / "note.txt"));
	CHECK_FALSE(listing.MatchesTiles(tiles, "Assets/Other"));
	std::swap(tiles[0], tiles[1]);
	CHECK_FALSE(listing.MatchesTiles(tiles, "Assets"));
	std::swap(tiles[0], tiles[1]);
	tiles[0].Folder = false;
	CHECK_FALSE(listing.MatchesTiles(tiles, "Assets"));
	tiles[0].Folder = true;
	tiles[1].Path = "Assets/else.txt";
	CHECK_FALSE(listing.MatchesTiles(tiles, "Assets"));
	tiles[1].Path = "Assets/note.txt";
	fs::rename(root / "note.txt", root / "renamed.txt");
	CHECK_FALSE(scan().MatchesTiles(tiles, "Assets"));
	REQUIRE(fs::remove(root / "renamed.txt"));
	CHECK_FALSE(scan().MatchesTiles(tiles, "Assets"));
}

TEST_CASE("Project preview changes retain visual and metadata edits across a watcher batch") {
	ProjectPreviewChanges changes;
	for (const auto* ext : { ".wav", ".ogg", ".mp3", ".flac", ".md" }) changes.Include(ext, false);
	CHECK_FALSE(changes.Visual);
	CHECK_FALSE(changes.Metadata);
	changes.Include(".prefab", false);
	CHECK(changes.HasPrefabChanges());
	CHECK(changes.AffectsPrefab({ 8, 9 }));
	CHECK_FALSE(changes.Meshes);
	CHECK_FALSE(changes.Visual);
	for (const auto* ext : { ".obj", ".mtl", ".fbx", ".gltf", ".glb", ".bin" }) {
		ProjectPreviewChanges mesh;
		mesh.Include(ext, false);
		CHECK(mesh.Meshes);
		CHECK_FALSE(mesh.Visual);
	}
	changes.Include(".obj", false);
	changes.Include(".png", false);
	changes.Include(".wav", false);
	CHECK(changes.HasPrefabChanges());
	CHECK(changes.Meshes);
	CHECK(changes.Visual);
	CHECK_FALSE(changes.Metadata);
	changes.Include(".wav", true);
	changes.Include(".prefab", false);
	CHECK(changes.Metadata);
	CHECK(changes.Visual);
}

TEST_CASE("Project previews track asset IDs across mixed edits and fall back for missing dependencies") {
	ProjectPreviewChanges changes;
	changes.Include(".wav", false, 1);
	changes.Include(".prefab", false, 2);
	CHECK_FALSE(changes.HasVisualChanges());
	CHECK(changes.AffectsPrefab({ 4, 3, 2 }));
	CHECK_FALSE(changes.AffectsPrefab({ 4, 3 }));
	CHECK(changes.AffectsPrefab({}));
	changes.Include(".png", false, 5);
	changes.Include(".material", false, 6);
	changes.Include(".png", false, 5);
	CHECK(changes.HasVisualChanges());
	CHECK_FALSE(changes.Visual);
	CHECK(changes.VisualAssets.size() == 2);
	CHECK(changes.Affects({ 4, 5 }));
	CHECK(changes.Affects({ 6 }));
	CHECK_FALSE(changes.Affects({ 1, 2, 3 }));
	CHECK_FALSE(changes.AffectsPrefab({ 5, 6 }));
	changes.Include(".prefab", false);
	changes.Include(".prefab", false, 7);
	CHECK(changes.AffectsPrefab({ 8 }));
	changes.Include(".png", true, 5);
	CHECK(changes.Metadata);
	changes.Include(".shader", false, 9);
	CHECK(changes.Visual);
}

TEST_CASE("Texture preview decode runs off the caller thread and preserves RGBA rows") {
	const auto caller = std::this_thread::get_id();
	std::thread::id decoderThread;
	PreviewDecodeQueue queue([&](const std::string&) {
		decoderThread = std::this_thread::get_id();
		return std::make_unique<ImageData>(1, 2,
			std::vector<unsigned char>{255, 0, 0, 255, 0, 0, 255, 17});
	});
	auto request = Request("sheet");
	queue.Enqueue(request, false);
	PreviewDecodeQueue::Result result;
	REQUIRE(WaitResult(queue, result));
	CHECK(decoderThread != caller);
	REQUIRE(result.Image);
	CHECK(result.Image->Width == 1);
	CHECK(result.Image->Height == 2);
	CHECK(result.Image->Pixels[0] == 255);
	CHECK(result.Image->Pixels[6] == 255);
	CHECK(result.Image->Pixels[7] == 17);
	CHECK(result.Request.lock() == request);
	CHECK(request->GetTexture() == nullptr);
}

TEST_CASE("Video thumbnails decode a real frame and fall back for an unreadable clip") {
	if (!VideoDecoder::Create()) return;
	const auto fixture = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()
		/ "Funke-Engine-Tests/fixtures/video/red-64x48-1s.mp4";
	PreviewDecodeQueue queue;
	auto request = std::make_shared<TexturePreview>(Path::ToUtf8(fixture), Filter::Bilinear, false, 128);
	queue.Enqueue(request, false);
	PreviewDecodeQueue::Result result;
	REQUIRE(WaitResult(queue, result));
	REQUIRE(result.Image);
	CHECK(result.SourceWidth == 64);
	CHECK(result.SourceHeight == 48);
	const auto& image = *result.Image;
	CHECK(image.Width <= 128);
	CHECK(image.Height <= 128);
	const auto* center = image.Pixels + 4 * (image.Height / 2 * image.Width + image.Width / 2);
	CHECK(center[0] > 220);
	CHECK(center[1] < 30);
	CHECK(center[2] < 30);
	CHECK(center[3] == 255);
	if (std::filesystem::exists(Path::FromUtf8(Path::ResolveFunkeAssets("Textures")) / "Editor/FileIcons/file_video/video_frame.png")) {
		CHECK(image.Pixels[3] < 10);
		CHECK(image.Pixels[4 * (image.Height / 10 * image.Width + image.Width / 2) + 3] > 220);
	}
	auto missing = std::make_shared<TexturePreview>(request->Path + ".missing.MP4", Filter::Bilinear, false, 128);
	queue.Enqueue(missing, false);
	REQUIRE(WaitResult(queue, result));
	CHECK_FALSE(result.Image);
}

TEST_CASE("Texture preview cancellation skips queued work and discards an in-flight selection") {
	std::promise<void> started;
	std::promise<void> release;
	auto released = release.get_future().share();
	std::atomic<int> calls{0};
	PreviewDecodeQueue queue([&](const std::string& path) -> std::unique_ptr<ImageData> {
		++calls;
		if (path == "old") { started.set_value(); released.wait(); }
		return nullptr;
	});
	auto old = Request("old");
	queue.Enqueue(old, false);
	const bool running = started.get_future().wait_for(3s) == std::future_status::ready;
	auto cancelled = Request("cancelled");
	queue.Enqueue(cancelled, false);
	cancelled.reset();
	auto current = Request("current");
	queue.Enqueue(current, true);
	old.reset();
	release.set_value();
	REQUIRE(running);
	PreviewDecodeQueue::Result result;
	REQUIRE(WaitResult(queue, result));
	CHECK(result.Request.lock() == current);
	CHECK(calls.load() == 2);
	CHECK_FALSE(result.Image);
}

TEST_CASE("Texture preview decoder exceptions do not kill the worker and shutdown permits restart") {
	PreviewDecodeQueue queue([](const std::string&) -> std::unique_ptr<ImageData> {
		throw std::runtime_error("bad image");
	});
	auto request = Request("broken");
	queue.Enqueue(request, false);
	PreviewDecodeQueue::Result result;
	REQUIRE(WaitResult(queue, result));
	CHECK_FALSE(result.Image);
	queue.Shutdown();
	queue.Enqueue(request, true);
	REQUIRE(WaitResult(queue, result));
	CHECK(result.Request.lock() == request);
}

TEST_CASE("Texture preview completed images apply backpressure and priority precedes thumbnails") {
	std::atomic<int> calls{0};
	PreviewDecodeQueue queue([&](const std::string&) -> std::unique_ptr<ImageData> {
		++calls;
		return std::make_unique<ImageData>(1, 1, std::vector<unsigned char>(4, 255));
	});
	auto first = Request("first");
	auto thumbnail = Request("thumbnail");
	auto inspector = Request("inspector");
	queue.Enqueue(first, false);
	const auto deadline = std::chrono::steady_clock::now() + 3s;
	while (calls.load() == 0 && std::chrono::steady_clock::now() < deadline) std::this_thread::sleep_for(1ms);
	queue.Enqueue(thumbnail, false);
	queue.Enqueue(inspector, true);
	std::this_thread::sleep_for(30ms);
	CHECK(calls.load() == 1);
	PreviewDecodeQueue::Result result;
	REQUIRE(WaitResult(queue, result));
	CHECK(result.Request.lock() == first);
	REQUIRE(WaitResult(queue, result));
	CHECK(result.Request.lock() == inspector);
	REQUIRE(WaitResult(queue, result));
	CHECK(result.Request.lock() == thumbnail);
}

TEST_CASE("Texture preview missing files reach a stable failed state without a GPU") {
	auto& previews = AsyncTexturePreviews::Get();
	auto request = previews.Request("missing-preview-file-does-not-exist.png");
	const auto deadline = std::chrono::steady_clock::now() + 3s;
	while (request->State == TexturePreview::Status::Loading && std::chrono::steady_clock::now() < deadline) {
		previews.Pump();
		std::this_thread::sleep_for(1ms);
	}
	CHECK(request->State == TexturePreview::Status::Failed);
	CHECK(request->GetTexture() == nullptr);
	previews.Pump();
	CHECK(request->State == TexturePreview::Status::Failed);
	previews.Shutdown();
}

namespace {
	class PreviewUploadApplication final : public Application {
	public:
		std::string Path;
		bool Completed = false;
		bool NativePixels = false;
		bool Deferred = false;
		int UploadFrames = 0;
		ApplicationConfig GetConfiguration() const override {
			auto config = ApplicationConfig::Minimal();
			config.WindowSpecification = WindowSpecification(160, 120, "Texture preview test", false, true, false);
			config.SetWindowIcon = false;
			config.EnableTextureManager = false;
			config.RunInBackground = true;
			config.Vsync = false;
			config.TargetFrameRate = 240.0f;
			return config;
		}
		void Start() override {
			m_Request = AsyncTexturePreviews::Get().Request(Path, Filter::Point, true);
			Deferred = m_Request->GetTexture() == nullptr;
			m_Start = std::chrono::steady_clock::now();
		}
		void Update() override {
			AsyncTexturePreviews::Get().Pump();
			if (m_Request->Texture) ++UploadFrames;
			if (m_Request->State == TexturePreview::Status::Ready) {
				Completed = m_Request->GetTexture()->IsValid();
				const auto& pixels = m_Request->Pixels;
				NativePixels = pixels && pixels->Width == 2048 && pixels->Height == 2048
					&& pixels->Pixels[0] == 255 && pixels->Pixels[1] == 0
					&& pixels->Pixels[pixels->OwnedPixels.size() - 2] == 255
					&& pixels->Pixels[pixels->OwnedPixels.size() - 1] == 127
					&& !m_Request->Texture->IsFlippedY()
					&& m_Request->Texture->GetFilter() == Filter::Point;
			}
			if (Completed || m_Request->State == TexturePreview::Status::Failed
				|| std::chrono::steady_clock::now() - m_Start > 10s) Application::Quit();
		}
		void OnQuit() override {
			m_Request.reset();
			AsyncTexturePreviews::Get().Shutdown();
		}
	private:
		std::shared_ptr<TexturePreview> m_Request;
		std::chrono::steady_clock::time_point m_Start;
	};
}

TEST_CASE("Texture preview GPU upload spans frames and retains native sprite pixels") {
	const char* enabled = std::getenv("FUNKE_TEST_PREVIEW_GPU");
	if (!enabled || std::string(enabled) != "1") {
		MESSAGE("Set FUNKE_TEST_PREVIEW_GPU=1 for the background WebGPU integration test.");
		return;
	}
	const auto path = std::filesystem::temp_directory_path()
		/ ("funke_preview_" + std::to_string(static_cast<uint64_t>(Funke::UUID())) + ".tga");
	struct Cleanup {
		std::filesystem::path Path;
		~Cleanup() {
			Application::SetCommandLineArgs(0, nullptr);
			RunAutomation::Reset();
			Process::ResetCancellation();
			std::error_code error;
			std::filesystem::remove(Path, error);
		}
	} cleanup{path};
	std::vector<unsigned char> tga(18 + 2048 * 2048 * 4, 0);
	tga[2] = 2;
	tga[13] = tga[15] = 8;
	tga[16] = 32;
	tga[17] = 0x28;
	for (size_t i = 18; i < tga.size(); i += 4) {
		tga[i + 2] = 255;
		tga[i + 3] = 255;
	}
	tga[tga.size() - 4] = 255;
	tga.back() = 127;
	{
		std::ofstream file(path, std::ios::binary);
		file.write(reinterpret_cast<const char*>(tga.data()), static_cast<std::streamsize>(tga.size()));
		REQUIRE(file.good());
	}
	char executable[] = "Funke-Preview-Test";
	char background[] = "--background";
	char* arguments[] = {executable, background};
	RunAutomation::Options options;
	options.Background = true;
	RunAutomation::Configure(options);
	Application::SetCommandLineArgs(2, arguments);
	PreviewUploadApplication app;
	app.Path = path.string();
	CHECK(app.Run() == 0);
	CHECK(app.Deferred);
	CHECK(app.Completed);
	CHECK(app.NativePixels);
	CHECK(app.UploadFrames == 4);
}

TEST_CASE("Texture preview thumbnail reduction preserves the native pixel grid and thin details") {
	bool thinDetail = false;
	SUBCASE("Aligned repeated pixel grid") {}
	SUBCASE("One pixel detail prevents lossy reduction") { thinDetail = true; }
	std::vector<unsigned char> source(16 * 8 * 4);
	for (int y = 0; y < 8; ++y) for (int x = 0; x < 16; ++x) {
		const size_t at = (y * 16 + x) * 4;
		source[at] = static_cast<unsigned char>((x / 2) * 30);
		source[at + 1] = static_cast<unsigned char>((y / 2) * 60);
		source[at + 2] = 17;
		source[at + 3] = x < 4 ? 0 : 255;
	}
	if (thinDetail) source[4] = 237;
	PreviewDecodeQueue queue([source](const std::string&) {
		return std::make_unique<ImageData>(16, 8, std::vector<unsigned char>(source));
	});
	auto request = std::make_shared<TexturePreview>("pixels", Filter::Point, false, 4);
	queue.Enqueue(request, false);
	PreviewDecodeQueue::Result result;
	REQUIRE(WaitResult(queue, result));
	REQUIRE(result.Image);
	CHECK(result.SourceWidth == 16);
	CHECK(result.SourceHeight == 8);
	const int scale = thinDetail ? 1 : 2;
	CHECK(result.Image->Width == 16 / scale);
	CHECK(result.Image->Height == 8 / scale);
	for (int y = 0; y < result.Image->Height; ++y) for (int x = 0; x < result.Image->Width; ++x)
		for (int c = 0; c < 4; ++c)
			CHECK(result.Image->Pixels[(y * result.Image->Width + x) * 4 + c] == source[(y * scale * 16 + x * scale) * 4 + c]);
}

TEST_CASE("Smooth preview queue reports native dimensions and shares fractional source pixels") {
	PreviewDecodeQueue queue([](const std::string&) {
		return std::make_unique<ImageData>(3, 1, std::vector<unsigned char>{
			255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255 });
	});
	auto request = std::make_shared<TexturePreview>("stripe", Filter::Bilinear, false, 2);
	queue.Enqueue(request, false);
	PreviewDecodeQueue::Result result;
	REQUIRE(WaitResult(queue, result));
	REQUIRE(result.Image);
	CHECK(result.SourceWidth == 3);
	CHECK(result.SourceHeight == 1);
	CHECK(result.Image->Width == 2);
	CHECK(result.Image->Height == 1);
	const std::vector<unsigned char> expected{ 170, 85, 0, 255, 0, 85, 170, 255 };
	CHECK(result.Image->OwnedPixels == expected);
}

TEST_CASE("Texture preview smooth thumbnails avoid transparent color fringes while sprite pixels stay native") {
	bool keepPixels = false;
	SUBCASE("Smooth thumbnail") {}
	SUBCASE("Sprite editor keeps original pixels") { keepPixels = true; }
	PreviewDecodeQueue queue([](const std::string&) {
		std::vector<unsigned char> pixels(8 * 4 * 4);
		for (int i = 0; i < 32; ++i) {
			pixels[i * 4] = i % 2 == 0 ? 255 : 0;
			pixels[i * 4 + 2] = i % 2 == 0 ? 0 : 255;
			pixels[i * 4 + 3] = i % 2 == 0 ? 255 : 0;
		}
		return std::make_unique<ImageData>(8, 4, std::move(pixels));
	});
	auto request = std::make_shared<TexturePreview>("smooth", Filter::Bilinear, keepPixels, 2);
	queue.Enqueue(request, false);
	PreviewDecodeQueue::Result result;
	REQUIRE(WaitResult(queue, result));
	REQUIRE(result.Image);
	CHECK(result.Image->Width == (keepPixels ? 8 : 2));
	CHECK(result.Image->Height == (keepPixels ? 4 : 1));
	if (!keepPixels) for (int i = 0; i < 2; ++i) {
		CHECK(result.Image->Pixels[i * 4] == 255);
		CHECK(result.Image->Pixels[i * 4 + 2] == 0);
		CHECK(result.Image->Pixels[i * 4 + 3] == 128);
	}
}

TEST_CASE("Backlog retired previews stay alive until the next frame pump") {
	auto& previews = AsyncTexturePreviews::Get();
	for (int i = 0; i < 3; ++i) {
		auto preview = std::make_shared<TexturePreview>("retired thumbnail", Filter::Point, false);
		std::weak_ptr<TexturePreview> weak = preview;
		previews.Retire(std::move(preview));
		CHECK_FALSE(weak.expired());
		previews.Pump();
		CHECK(weak.expired());
	}
}
