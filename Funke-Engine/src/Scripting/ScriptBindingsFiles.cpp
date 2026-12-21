#include "pch.hpp"
#include "Scripting/ScriptBindingsInternal.hpp"
#include "Scripting/ScriptGlue.hpp"
#include "Core/FileDialog.hpp"
#include "Core/FileDrop.hpp"

// FileDialog and FileDrop (C# Core/FileDialog.cs, Core/FileDrop.cs).
namespace Funke {
	namespace {
		std::string JoinLines(const std::vector<std::string>& lines) {
			std::string text;
			for (const auto& line : lines) {
				if (!text.empty()) text += '\n';
				text += line;
			}
			return text;
		}

		int Funke_FileDialog_IsSupported(int kind) {
			if (kind < 0 || kind > int(FileDialog::Kind::Folder)) return 0;
			return FileDialog::IsSupported(FileDialog::Kind(kind)) ? 1 : 0;
		}

		uint64_t Funke_FileDialog_Show(int kind, const char* filters, const char* defaultPath, const char* title, int multiple) {
			if (kind < 0 || kind > int(FileDialog::Kind::Folder)) return 0;
			FileDialog::Request request;
			request.Type = FileDialog::Kind(kind);
			request.Filters = FileDialog::ParseFilters(filters ? filters : "");
			request.DefaultPath = defaultPath ? defaultPath : "";
			request.Title = title ? title : "";
			request.Multiple = multiple != 0;
			return FileDialog::Show(request);
		}

		// Returns the byte length of the newline-separated picked paths; *status gets FileDialog::Status.
		int Funke_FileDialog_Poll(uint64_t id, int* status, char* outBuffer, int capacity) {
			std::vector<std::string> paths;
			const auto state = FileDialog::Poll(id, &paths);
			if (status) *status = int(state);
			return ScriptInterop::CopyStringToBuffer(JoinLines(paths), outBuffer, capacity);
		}

		void Funke_FileDialog_Release(uint64_t id) { FileDialog::Release(id); }

		int Funke_FileDialog_Download(const char* fileName, const uint8_t* data, int size, const char* mimeType) {
			if (size < 0) return 0;
			return FileDialog::Download(fileName ? fileName : "download", data, size_t(size), mimeType ? mimeType : "") ? 1 : 0;
		}

		int Funke_FileDrop_GetHover(float* x, float* y) {
			float hx = -1, hy = -1;
			const bool hovering = FileDrop::GetHover(hx, hy);
			if (x) *x = hx;
			if (y) *y = hy;
			return hovering ? 1 : 0;
		}

		uint64_t Funke_FileDrop_GetLatestSerial() { return FileDrop::GetLatestSerial(); }

		// -1 for an unknown serial, else the byte length of the newline-separated paths. flags: 1 on the game surface,
		// 2 taken by a UI widget.
		int Funke_FileDrop_Get(uint64_t serial, float* x, float* y, int* flags, char* outBuffer, int capacity) {
			const FileDrop::Drop* drop = FileDrop::Find(serial);
			if (!drop) return -1;
			if (x) *x = drop->X;
			if (y) *y = drop->Y;
			if (flags) *flags = (drop->InsideGame ? 1 : 0) | (FileDrop::IsClaimed(serial) ? 2 : 0);
			return ScriptInterop::CopyStringToBuffer(JoinLines(drop->Paths), outBuffer, capacity);
		}
	}

	namespace ScriptBindingDetail {
		void PopulateFileBindings(NativeBindings& b) {
			b.FileDialog_IsSupported = FNK_GUARDED_BINDING(Funke_FileDialog_IsSupported);
			b.FileDialog_Show = FNK_GUARDED_BINDING(Funke_FileDialog_Show);
			b.FileDialog_Poll = FNK_GUARDED_BINDING(Funke_FileDialog_Poll);
			b.FileDialog_Release = FNK_GUARDED_BINDING(Funke_FileDialog_Release);
			b.FileDialog_Download = FNK_GUARDED_BINDING(Funke_FileDialog_Download);
			b.FileDrop_GetHover = FNK_GUARDED_BINDING(Funke_FileDrop_GetHover);
			b.FileDrop_GetLatestSerial = FNK_GUARDED_BINDING(Funke_FileDrop_GetLatestSerial);
			b.FileDrop_Get = FNK_GUARDED_BINDING(Funke_FileDrop_Get);
		}
	}
}
