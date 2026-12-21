#include "pch.hpp"
#include "Core/FileDialog.hpp"

#include <SDL3/SDL.h>

#include <cstdlib>
#include <mutex>
#include <unordered_map>

#if defined(FNK_PLATFORM_WEB)
#include <emscripten/emscripten.h>

EM_JS_DEPS(funke_file_dialog, "$UTF8ToString,$stringToUTF8,$lengthBytesUTF8");

// The picked files are read into MEMFS; the result waits in Module.funkeFileDialogs until C polls it.
EM_JS(void, FunkeWeb_FileOpen, (int id, const char* accept, int multiple), {
	const dialogs = Module.funkeFileDialogs || (Module.funkeFileDialogs = new Map());
	dialogs.set(id, { status: 0, text: "" });
	const input = document.createElement('input');
	input.type = 'file';
	const types = UTF8ToString(accept);
	if (types) input.accept = types;
	input.multiple = !!multiple;
	input.style.display = 'none';
	document.body.appendChild(input);
	let done = false;
	const finish = (status, text) => {
		if (done) return;
		done = true;
		input.remove();
		dialogs.set(id, { status, text });
	};
	input.addEventListener('cancel', () => finish(2, ""));
	input.addEventListener('change', () => {
		const files = Array.from(input.files || []);
		if (!files.length) { finish(2, ""); return; }
		const folder = '/tmp/funke-picked/' + id;
		try { FS.mkdirTree(folder); } catch (e) {}
		Promise.all(files.map((file, i) => file.arrayBuffer().then(buffer => {
			const sub = folder + '/' + i;
			try { FS.mkdir(sub); } catch (e) {}
			const path = sub + '/' + file.name.split('/').join('_').split(String.fromCharCode(92)).join('_');
			FS.writeFile(path, new Uint8Array(buffer));
			return path;
		}))).then(paths => finish(1, paths.join(String.fromCharCode(10))), error => { console.error(error); finish(3, ""); });
	});
	input.click();
});

// -1 unknown, 0 pending, else the status; with the text's byte length in *length (copied when it fits).
EM_JS(int, FunkeWeb_FilePoll, (int id, char* buffer, int capacity, int* length), {
	const dialogs = Module.funkeFileDialogs;
	const entry = dialogs && dialogs.get(id);
	if (!entry) return -1;
	if (!entry.status) return 0;
	const bytes = lengthBytesUTF8(entry.text);
	HEAP32[length >> 2] = bytes;
	if (bytes < capacity) stringToUTF8(entry.text, buffer, capacity);
	return entry.status;
});

EM_JS(void, FunkeWeb_FileForget, (int id), {
	if (Module.funkeFileDialogs) Module.funkeFileDialogs.delete(id);
});

EM_JS(int, FunkeWeb_Download, (const char* name, const uint8_t* data, int size, const char* mime), {
	try {
		const blob = new Blob([HEAPU8.slice(data, data + size)], { type: UTF8ToString(mime) || 'application/octet-stream' });
		const url = URL.createObjectURL(blob);
		const link = document.createElement('a');
		link.href = url;
		link.download = UTF8ToString(name);
		link.style.display = 'none';
		document.body.appendChild(link);
		link.click();
		link.remove();
		setTimeout(() => URL.revokeObjectURL(url), 30000);
		return 1;
	} catch (error) {
		console.error(error);
		return 0;
	}
});
#endif

namespace Funke::FileDialog {
	namespace {
		struct Entry {
			Status State = Status::Pending;
			std::vector<std::string> Paths;
			bool Released = false;
		};
		// SDL's Windows dialogs answer on their own thread.
		std::mutex s_Mutex;
		std::unordered_map<uint64_t, Entry> s_Entries;
		uint64_t s_NextId = 1;

		uint64_t Begin() {
			std::scoped_lock lock(s_Mutex);
			const uint64_t id = s_NextId++;
			s_Entries[id] = {};
			return id;
		}
		void Finish(uint64_t id, Status status, std::vector<std::string> paths) {
			std::scoped_lock lock(s_Mutex);
			auto it = s_Entries.find(id);
			if (it == s_Entries.end()) return;
			if (it->second.Released) { s_Entries.erase(it); return; }
			it->second.State = status;
			it->second.Paths = status == Status::Picked ? std::move(paths) : std::vector<std::string>{};
		}
		std::string Utf8Path(std::string_view path) {
			std::string result(path);
#if defined(FNK_PLATFORM_WINDOWS)
			// The Windows dialog splits folder and file name at the last separator and wants native ones.
			for (char& c : result) if (c == '/') c = '\\';
#endif
			return result;
		}

#if !defined(FNK_PLATFORM_WEB) && !defined(FNK_PLATFORM_ANDROID) && !defined(FNK_PLATFORM_IOS)
		struct SdlRequest {
			uint64_t Id = 0;
			std::vector<Platform::FileFilter> Filters;
			std::vector<SDL_DialogFileFilter> SdlFilters;
		};
		void SdlAnswered(void* userData, const char* const* fileList, int) {
			std::unique_ptr<SdlRequest> request(static_cast<SdlRequest*>(userData));
			if (!fileList) {
				FNK_CORE_WARN_TAG("Platform", "File dialog failed: {}", SDL_GetError());
				Finish(request->Id, Status::Failed, {});
				return;
			}
			std::vector<std::string> paths;
			for (const char* const* file = fileList; *file; ++file) paths.emplace_back(*file);
			Finish(request->Id, paths.empty() ? Status::Canceled : Status::Picked, std::move(paths));
		}
		SDL_Window* ParentWindow() {
			SDL_Window* focused = SDL_GetKeyboardFocus();
			if (focused) return focused;
			int count = 0;
			SDL_Window** windows = SDL_GetWindows(&count);
			SDL_Window* first = windows && count > 0 ? windows[0] : nullptr;
			SDL_free(windows);
			return first;
		}
#endif
	}

	std::vector<Platform::FileFilter> ParseFilters(std::string_view text) {
		std::vector<Platform::FileFilter> filters;
		size_t start = 0;
		while (start < text.size()) {
			size_t end = text.find('\n', start);
			if (end == std::string_view::npos) end = text.size();
			const std::string_view line = text.substr(start, end - start);
			start = end + 1;
			if (line.empty()) continue;
			const size_t bar = line.find('|');
			std::string name(bar == std::string_view::npos ? line : line.substr(0, bar));
			std::string pattern(bar == std::string_view::npos ? std::string_view("*") : line.substr(bar + 1));
			// SDL wants "png;jpg" without dots or stars; "*" alone means all files.
			std::string clean;
			for (char c : pattern) if (c != '.' && c != ' ' && (c != '*' || pattern == "*")) clean.push_back(c);
			if (clean.empty()) continue;
			if (name.empty()) name = clean;
			filters.push_back({ std::move(name), std::move(clean) });
		}
		return filters;
	}

	bool ParseScriptedResponse(std::string_view text, std::vector<std::string>& paths) {
		paths.clear();
		if (text == "cancel" || text.empty()) return false;
		size_t start = 0;
		while (start <= text.size()) {
			size_t end = text.find('|', start);
			if (end == std::string_view::npos) end = text.size();
			if (end > start) paths.emplace_back(text.substr(start, end - start));
			start = end + 1;
		}
		return !paths.empty();
	}

	bool IsSupported(Kind kind) {
		if (std::getenv("FUNKE_FILE_DIALOG_RESPONSE")) return true;
#if defined(FNK_PLATFORM_WEB)
		return kind == Kind::Open;
#elif defined(FNK_PLATFORM_ANDROID)
		(void)kind;
		return false;
#else
		(void)kind;
		return true;
#endif
	}

	uint64_t Show(const Request& request) {
		if (const char* scripted = std::getenv("FUNKE_FILE_DIALOG_RESPONSE")) {
			const uint64_t id = Begin();
			std::vector<std::string> paths;
			const bool picked = ParseScriptedResponse(scripted, paths);
			if (picked && (request.Type != Kind::Open || !request.Multiple)) paths.resize(1);
			FNK_CORE_INFO_TAG("Platform", "File dialog {} answered by FUNKE_FILE_DIALOG_RESPONSE: {}", id,
				picked ? paths.front() : std::string("cancel"));
			Finish(id, picked ? Status::Picked : Status::Canceled, std::move(paths));
			return id;
		}
		if (!IsSupported(request.Type)) return 0;
#if defined(FNK_PLATFORM_WEB)
		std::string accept;
		for (const auto& filter : request.Filters) {
			if (filter.Pattern == "*") { accept.clear(); break; }
			size_t start = 0;
			while (start < filter.Pattern.size()) {
				size_t end = filter.Pattern.find(';', start);
				if (end == std::string::npos) end = filter.Pattern.size();
				if (end > start) accept += (accept.empty() ? "." : ",.") + filter.Pattern.substr(start, end - start);
				start = end + 1;
			}
		}
		const uint64_t id = Begin();
		FunkeWeb_FileOpen(int(id), accept.c_str(), request.Multiple ? 1 : 0);
		return id;
#elif defined(FNK_PLATFORM_IOS)
		const uint64_t id = Begin();
		if (!ShowUIKit(id, request)) {
			std::scoped_lock lock(s_Mutex);
			s_Entries.erase(id);
			return 0;
		}
		return id;
#elif defined(FNK_PLATFORM_ANDROID)
		return 0;
#else
		const uint64_t id = Begin();
		auto* sdl = new SdlRequest{ id, request.Filters, {} };
		for (const auto& filter : sdl->Filters) sdl->SdlFilters.push_back({ filter.Name.c_str(), filter.Pattern.c_str() });
		const std::string location = Utf8Path(request.DefaultPath);
		// SDL copies the property strings before returning; the filters travel with the request.
		const SDL_PropertiesID props = SDL_CreateProperties();
		if (!location.empty()) SDL_SetStringProperty(props, SDL_PROP_FILE_DIALOG_LOCATION_STRING, location.c_str());
		if (!request.Title.empty()) SDL_SetStringProperty(props, SDL_PROP_FILE_DIALOG_TITLE_STRING, request.Title.c_str());
		if (!sdl->SdlFilters.empty() && request.Type != Kind::Folder) {
			SDL_SetPointerProperty(props, SDL_PROP_FILE_DIALOG_FILTERS_POINTER, sdl->SdlFilters.data());
			SDL_SetNumberProperty(props, SDL_PROP_FILE_DIALOG_NFILTERS_NUMBER, Sint64(sdl->SdlFilters.size()));
		}
		if (request.Type != Kind::Save) SDL_SetBooleanProperty(props, SDL_PROP_FILE_DIALOG_MANY_BOOLEAN, request.Multiple);
		if (SDL_Window* parent = ParentWindow()) SDL_SetPointerProperty(props, SDL_PROP_FILE_DIALOG_WINDOW_POINTER, parent);
		const SDL_FileDialogType type = request.Type == Kind::Save ? SDL_FILEDIALOG_SAVEFILE
			: request.Type == Kind::Folder ? SDL_FILEDIALOG_OPENFOLDER : SDL_FILEDIALOG_OPENFILE;
		SDL_ShowFileDialogWithProperties(type, SdlAnswered, sdl, props);
		SDL_DestroyProperties(props);
		return id;
#endif
	}

	void Complete(uint64_t id, Status status, std::vector<std::string> paths) {
		if (status == Status::Pending || status == Status::Unknown) status = Status::Failed;
		Finish(id, status, std::move(paths));
	}

	Status Poll(uint64_t id, std::vector<std::string>* paths) {
#if defined(FNK_PLATFORM_WEB)
		{
			std::scoped_lock lock(s_Mutex);
			auto it = s_Entries.find(id);
			if (it == s_Entries.end()) return Status::Unknown;
			if (it->second.State != Status::Pending) {
				if (paths) *paths = it->second.Paths;
				return it->second.State;
			}
		}
		int length = 0;
		std::string text(256, '\0');
		int status = FunkeWeb_FilePoll(int(id), text.data(), int(text.size()), &length);
		if (status > 0 && length >= int(text.size())) {
			text.assign(size_t(length) + 1, '\0');
			status = FunkeWeb_FilePoll(int(id), text.data(), int(text.size()), &length);
		}
		if (status > 0) {
			text.resize(size_t(length));
			std::vector<std::string> picked;
			size_t start = 0;
			while (start < text.size()) {
				size_t end = text.find('\n', start);
				if (end == std::string::npos) end = text.size();
				if (end > start) picked.push_back(text.substr(start, end - start));
				start = end + 1;
			}
			FunkeWeb_FileForget(int(id));
			Finish(id, Status(status), std::move(picked));
		}
#endif
		std::scoped_lock lock(s_Mutex);
		auto it = s_Entries.find(id);
		if (it == s_Entries.end()) return Status::Unknown;
		if (paths) *paths = it->second.Paths;
		return it->second.State;
	}

	void Release(uint64_t id) {
		std::scoped_lock lock(s_Mutex);
		auto it = s_Entries.find(id);
		if (it == s_Entries.end()) return;
#if defined(FNK_PLATFORM_WEB)
		// Nothing answers a forgotten browser request later.
		FunkeWeb_FileForget(int(id));
		s_Entries.erase(it);
#else
		if (it->second.State == Status::Pending) it->second.Released = true;
		else s_Entries.erase(it);
#endif
	}

	bool Download(const std::string& fileName, const uint8_t* data, size_t size, const std::string& mimeType) {
#if defined(FNK_PLATFORM_WEB)
		if (size > size_t(INT32_MAX) || (size && !data)) return false;
		return FunkeWeb_Download(fileName.c_str(), data, int(size), mimeType.c_str()) != 0;
#else
		(void)fileName; (void)data; (void)size; (void)mimeType;
		return false;
#endif
	}
}
