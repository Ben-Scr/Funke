#pragma once

#include "Core/Log.hpp"
#include "Core/Platform/Win32BuildProgressWindow.hpp"
#include "Serialization/Path.hpp"
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#ifdef FNK_PLATFORM_WINDOWS
#include <windows.h>
#include <shellapi.h>
#include <ole2.h>
#include <shlobj_core.h>
#ifdef _MSC_VER
#pragma comment(lib, "Ole32.lib")
#endif
#endif

namespace Funke::NativeFileDrag {
	// text/uri-list (RFC 2483), the form Linux desktops exchange files in: one percent-encoded file URI per line.
	inline std::string FormatUriList(const std::vector<std::string>& absolutePaths)
	{
		constexpr char digits[] = "0123456789ABCDEF";
		std::string list;
		for (const std::string& path : absolutePaths) {
			list += "file://";
			for (const char character : path) {
				const auto byte = static_cast<unsigned char>(character);
				const bool plain = (byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z') || (byte >= '0' && byte <= '9')
					|| byte == '/' || byte == '-' || byte == '_' || byte == '.' || byte == '~';
				if (plain) list += character;
				else {
					list += '%';
					list += digits[byte >> 4];
					list += digits[byte & 15];
				}
			}
			list += "\r\n";
		}
		return list;
	}

#if defined(FNK_PLATFORM_WINDOWS) || defined(FNK_PLATFORM_MACOS) || defined(FNK_PLATFORM_LINUX)
	// Absolute paths of the entries that still exist; a file deleted since the press is left out.
	inline std::vector<std::filesystem::path> ResolveExistingDragPaths(const std::vector<std::string>& paths)
	{
		std::vector<std::filesystem::path> resolved;
		resolved.reserve(paths.size());
		for (const std::string& pathString : paths) {
			const std::filesystem::path path = Path::FromUtf8(pathString);
			std::error_code ec;
			if (!std::filesystem::exists(path, ec) || ec) {
				continue;
			}

			std::filesystem::path absolute = std::filesystem::weakly_canonical(path, ec);
			if (ec) {
				ec.clear();
				absolute = std::filesystem::absolute(path, ec);
			}
			if (ec) {
				absolute = path;
			}
			resolved.push_back(std::move(absolute));
		}
		return resolved;
	}
#endif

#ifdef FNK_PLATFORM_WINDOWS
	inline FORMATETC MakeHGlobalFormat(CLIPFORMAT format)
	{
		FORMATETC result{};
		result.cfFormat = format;
		result.dwAspect = DVASPECT_CONTENT;
		result.lindex = -1;
		result.tymed = TYMED_HGLOBAL;
		return result;
	}

	inline HGLOBAL CreateHDropMemory(const std::vector<std::wstring>& paths)
	{
		if (paths.empty()) {
			return nullptr;
		}

		std::size_t charCount = 1; // final double-null terminator
		for (const std::wstring& path : paths) {
			charCount += path.size() + 1;
		}

		const SIZE_T byteCount = sizeof(DROPFILES) + charCount * sizeof(wchar_t);
		HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, byteCount);
		if (!memory) {
			return nullptr;
		}

		auto* dropFiles = static_cast<DROPFILES*>(GlobalLock(memory));
		if (!dropFiles) {
			GlobalFree(memory);
			return nullptr;
		}

		dropFiles->pFiles = sizeof(DROPFILES);
		dropFiles->fWide = TRUE;

		wchar_t* write = reinterpret_cast<wchar_t*>(
			reinterpret_cast<std::uint8_t*>(dropFiles) + sizeof(DROPFILES));
		for (const std::wstring& path : paths) {
			std::memcpy(write, path.c_str(), path.size() * sizeof(wchar_t));
			write += path.size();
			*write++ = L'\0';
		}
		*write = L'\0';

		GlobalUnlock(memory);
		return memory;
	}

	inline HGLOBAL CreateDropEffectMemory(DWORD effect)
	{
		HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, sizeof(DWORD));
		if (!memory) {
			return nullptr;
		}

		if (auto* value = static_cast<DWORD*>(GlobalLock(memory))) {
			*value = effect;
			GlobalUnlock(memory);
			return memory;
		}

		GlobalFree(memory);
		return nullptr;
	}

	class FormatEtcEnumerator final : public IEnumFORMATETC {
	public:
		explicit FormatEtcEnumerator(std::vector<FORMATETC> formats)
			: m_Formats(std::move(formats))
		{
		}

		HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** out) override
		{
			if (!out) return E_POINTER;
			if (riid == IID_IUnknown || riid == IID_IEnumFORMATETC) {
				*out = static_cast<IEnumFORMATETC*>(this);
				AddRef();
				return S_OK;
			}
			*out = nullptr;
			return E_NOINTERFACE;
		}

		ULONG STDMETHODCALLTYPE AddRef() override { return ++m_RefCount; }

		ULONG STDMETHODCALLTYPE Release() override
		{
			const ULONG count = --m_RefCount;
			if (count == 0) {
				delete this;
			}
			return count;
		}

		HRESULT STDMETHODCALLTYPE Next(ULONG count, FORMATETC* outFormats, ULONG* outFetched) override
		{
			if (!outFormats || (count > 1 && !outFetched)) {
				return E_POINTER;
			}

			ULONG fetched = 0;
			while (fetched < count && m_Index < m_Formats.size()) {
				outFormats[fetched++] = m_Formats[m_Index++];
			}

			if (outFetched) {
				*outFetched = fetched;
			}
			return fetched == count ? S_OK : S_FALSE;
		}

		HRESULT STDMETHODCALLTYPE Skip(ULONG count) override
		{
			m_Index = std::min(m_Index + static_cast<std::size_t>(count), m_Formats.size());
			return m_Index < m_Formats.size() ? S_OK : S_FALSE;
		}

		HRESULT STDMETHODCALLTYPE Reset() override
		{
			m_Index = 0;
			return S_OK;
		}

		HRESULT STDMETHODCALLTYPE Clone(IEnumFORMATETC** out) override
		{
			if (!out) return E_POINTER;
			auto* clone = new FormatEtcEnumerator(m_Formats);
			clone->m_Index = m_Index;
			*out = clone;
			return S_OK;
		}

	private:
		ULONG m_RefCount = 1;
		std::vector<FORMATETC> m_Formats;
		std::size_t m_Index = 0;
	};

	class FileDropDataObject final : public IDataObject {
	public:
		explicit FileDropDataObject(std::vector<std::wstring> paths)
			: m_Paths(std::move(paths))
		{
			m_PreferredDropEffectFormat = static_cast<CLIPFORMAT>(
				RegisterClipboardFormatW(L"Preferred DropEffect"));
			m_Formats.push_back(MakeHGlobalFormat(static_cast<CLIPFORMAT>(CF_HDROP)));
			if (m_PreferredDropEffectFormat != 0) {
				m_Formats.push_back(MakeHGlobalFormat(m_PreferredDropEffectFormat));
			}
		}

		HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** out) override
		{
			if (!out) return E_POINTER;
			if (riid == IID_IUnknown || riid == IID_IDataObject) {
				*out = static_cast<IDataObject*>(this);
				AddRef();
				return S_OK;
			}
			*out = nullptr;
			return E_NOINTERFACE;
		}

		ULONG STDMETHODCALLTYPE AddRef() override { return ++m_RefCount; }

		ULONG STDMETHODCALLTYPE Release() override
		{
			const ULONG count = --m_RefCount;
			if (count == 0) {
				delete this;
			}
			return count;
		}

		HRESULT STDMETHODCALLTYPE GetData(FORMATETC* format, STGMEDIUM* medium) override
		{
			if (!format || !medium) return E_POINTER;
			std::memset(medium, 0, sizeof(STGMEDIUM));

			if (Matches(format, static_cast<CLIPFORMAT>(CF_HDROP))) {
				HGLOBAL hdrop = CreateHDropMemory(m_Paths);
				if (!hdrop) return E_OUTOFMEMORY;
				medium->tymed = TYMED_HGLOBAL;
				medium->hGlobal = hdrop;
				return S_OK;
			}

			if (m_PreferredDropEffectFormat != 0
				&& Matches(format, m_PreferredDropEffectFormat)) {
				HGLOBAL effect = CreateDropEffectMemory(DROPEFFECT_COPY);
				if (!effect) return E_OUTOFMEMORY;
				medium->tymed = TYMED_HGLOBAL;
				medium->hGlobal = effect;
				return S_OK;
			}

			return DV_E_FORMATETC;
		}

		HRESULT STDMETHODCALLTYPE GetDataHere(FORMATETC*, STGMEDIUM*) override { return E_NOTIMPL; }

		HRESULT STDMETHODCALLTYPE QueryGetData(FORMATETC* format) override
		{
			if (!format) return E_POINTER;
			if (Matches(format, static_cast<CLIPFORMAT>(CF_HDROP))) return S_OK;
			if (m_PreferredDropEffectFormat != 0 && Matches(format, m_PreferredDropEffectFormat)) return S_OK;
			return DV_E_FORMATETC;
		}

		HRESULT STDMETHODCALLTYPE GetCanonicalFormatEtc(FORMATETC*, FORMATETC* out) override
		{
			if (out) out->ptd = nullptr;
			return E_NOTIMPL;
		}

		HRESULT STDMETHODCALLTYPE SetData(FORMATETC*, STGMEDIUM*, BOOL) override { return E_NOTIMPL; }

		HRESULT STDMETHODCALLTYPE EnumFormatEtc(DWORD direction, IEnumFORMATETC** out) override
		{
			if (!out) return E_POINTER;
			if (direction != DATADIR_GET) {
				*out = nullptr;
				return E_NOTIMPL;
			}
			*out = new FormatEtcEnumerator(m_Formats);
			return S_OK;
		}

		HRESULT STDMETHODCALLTYPE DAdvise(FORMATETC*, DWORD, IAdviseSink*, DWORD*) override
		{
			return OLE_E_ADVISENOTSUPPORTED;
		}

		HRESULT STDMETHODCALLTYPE DUnadvise(DWORD) override { return OLE_E_ADVISENOTSUPPORTED; }

		HRESULT STDMETHODCALLTYPE EnumDAdvise(IEnumSTATDATA**) override
		{
			return OLE_E_ADVISENOTSUPPORTED;
		}

	private:
		static bool Matches(const FORMATETC* format, CLIPFORMAT expected)
		{
			return format->cfFormat == expected
				&& format->dwAspect == DVASPECT_CONTENT
				&& (format->tymed & TYMED_HGLOBAL) != 0;
		}

		ULONG m_RefCount = 1;
		std::vector<std::wstring> m_Paths;
		CLIPFORMAT m_PreferredDropEffectFormat = 0;
		std::vector<FORMATETC> m_Formats;
	};

	class FileDropSource final : public IDropSource {
	public:
		HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** out) override
		{
			if (!out) return E_POINTER;
			if (riid == IID_IUnknown || riid == IID_IDropSource) {
				*out = static_cast<IDropSource*>(this);
				AddRef();
				return S_OK;
			}
			*out = nullptr;
			return E_NOINTERFACE;
		}

		ULONG STDMETHODCALLTYPE AddRef() override { return ++m_RefCount; }

		ULONG STDMETHODCALLTYPE Release() override
		{
			const ULONG count = --m_RefCount;
			if (count == 0) {
				delete this;
			}
			return count;
		}

		HRESULT STDMETHODCALLTYPE QueryContinueDrag(BOOL escapePressed, DWORD keyState) override
		{
			if (escapePressed) return DRAGDROP_S_CANCEL;
			if ((keyState & MK_LBUTTON) == 0) return DRAGDROP_S_DROP;
			return S_OK;
		}

		HRESULT STDMETHODCALLTYPE GiveFeedback(DWORD) override
		{
			return DRAGDROP_S_USEDEFAULTCURSORS;
		}

	private:
		ULONG m_RefCount = 1;
	};

	inline bool DoNativeFileDrag(std::vector<std::wstring> paths)
	{
		auto* dataObject = new FileDropDataObject(std::move(paths));
		auto* dropSource = new FileDropSource();
		DWORD effect = 0;
		const HRESULT dragResult = DoDragDrop(
			dataObject,
			dropSource,
			DROPEFFECT_COPY,
			&effect);
		dropSource->Release();
		dataObject->Release();

		const bool dropped = dragResult == DRAGDROP_S_DROP && (effect & DROPEFFECT_COPY) != 0;
		if (FAILED(dragResult)) {
			FNK_CORE_WARN_TAG("AssetBrowser", "DoDragDrop failed for native file drag: HRESULT 0x{:08X}",
				static_cast<unsigned int>(dragResult));
		}
		return dropped;
	}

	inline bool StartNativeFileDrag(const std::vector<std::string>& paths)
	{
		std::vector<std::wstring> widePaths;
		for (const std::filesystem::path& path : ResolveExistingDragPaths(paths)) {
			widePaths.push_back(path.wstring());
		}

		if (widePaths.empty()) {
			FNK_CORE_WARN_TAG("AssetBrowser", "Native file drag skipped because none of the selected paths exist.");
			return false;
		}

		// DoDragDrop runs a modal loop that parks the main thread for the whole
		// drag. The compile/build progress popup is an owned top-level window on
		// this thread; left up, its message queue can't be pumped and DoDragDrop
		// deadlocks against it → editor freezes forever. Drop it for the drag;
		// the chrome render re-Shows it next frame if the build is still running.
		Win32BuildProgressWindow::Hide();

		const HRESULT oleResult = OleInitialize(nullptr);
		if (oleResult == RPC_E_CHANGED_MODE) {
			// No worker-thread fallback: a DoDragDrop off the input thread never sees the button
			// release while the main thread is parked, so the editor hangs until Windows kills it.
			FNK_CORE_WARN_TAG("AssetBrowser", "Native file drag skipped: main thread is in a COM multithreaded apartment.");
			return false;
		}

		if (FAILED(oleResult)) {
			FNK_CORE_WARN_TAG("AssetBrowser", "OleInitialize failed for native file drag: HRESULT 0x{:08X}",
				static_cast<unsigned int>(oleResult));
			return false;
		}

		const bool dropped = DoNativeFileDrag(std::move(widePaths));
		OleUninitialize();
		return dropped;
	}
#endif
}
