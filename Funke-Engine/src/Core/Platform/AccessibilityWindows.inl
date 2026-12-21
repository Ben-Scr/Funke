#include <commctrl.h>
#include <oleacc.h>
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "oleacc.lib")
#pragma comment(lib, "oleaut32.lib")
#pragma comment(lib, "uuid.lib")

namespace Funke::Platform {
	namespace {
		// MSAA simple children use one-based indices. Resolve against the live session on each query.
		class AccessibleWindow final : public IAccessible {
			std::atomic<ULONG> m_Refs{1};
			HWND m_Window;
			uint64_t m_Session;
			std::shared_ptr<const Items> Snapshot() const {
				std::lock_guard lock(s_AccessMutex);
				return m_Session == s_AccessSession ? s_AccessItems : nullptr;
			}
			static const AccessibleItem* Child(const std::shared_ptr<const Items>& items, VARIANT child) {
				if (!items || child.vt != VT_I4 || child.lVal < 1 || size_t(child.lVal) > items->size()) return nullptr;
				return &(*items)[child.lVal - 1];
			}
			static bool Self(VARIANT child) { return child.vt == VT_I4 && child.lVal == CHILDID_SELF; }
			static HRESULT String(BSTR* out, const std::string& value) {
				if (!out) return E_POINTER;
				*out = nullptr;
				if (value.empty()) return S_FALSE;
				const int n = MultiByteToWideChar(CP_UTF8, 0, value.data(), int(value.size()), nullptr, 0);
				*out = SysAllocStringLen(nullptr, n);
				if (!*out) return E_OUTOFMEMORY;
				MultiByteToWideChar(CP_UTF8, 0, value.data(), int(value.size()), *out, n);
				return S_OK;
			}
			static HRESULT Number(VARIANT* out, long value) {
				if (!out) return E_POINTER;
				out->vt = VT_I4;
				out->lVal = value;
				return S_OK;
			}
			static HRESULT Empty(VARIANT* out) {
				if (!out) return E_POINTER;
				VariantInit(out);
				return S_FALSE;
			}
			static uint32_t DefaultAction(const AccessibleItem& item) {
				if (item.Role == 7) return item.Actions & 1;
				for (uint32_t action : { 2u, 64u, 32u, 4u, 1u }) if (item.Actions & action) return action;
				return 0;
			}
		public:
			AccessibleWindow(HWND window, uint64_t session) : m_Window(window), m_Session(session) {}
			HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
				if (!out) return E_POINTER;
				*out = nullptr;
				if (id != IID_IUnknown && id != IID_IDispatch && id != IID_IAccessible) return E_NOINTERFACE;
				*out = static_cast<IAccessible*>(this);
				AddRef();
				return S_OK;
			}
			ULONG STDMETHODCALLTYPE AddRef() override { return ++m_Refs; }
			ULONG STDMETHODCALLTYPE Release() override {
				auto refs = --m_Refs;
				if (!refs) delete this;
				return refs;
			}
			HRESULT STDMETHODCALLTYPE GetTypeInfoCount(UINT* count) override {
				if (!count) return E_POINTER;
				*count = 1;
				return S_OK;
			}
			HRESULT STDMETHODCALLTYPE GetTypeInfo(UINT index, LCID, ITypeInfo** out) override {
				if (index) return DISP_E_BADINDEX;
				ITypeLib* lib = nullptr;
				auto hr = LoadRegTypeLib(LIBID_Accessibility, 1, 1, 0, &lib);
				if (FAILED(hr)) return hr;
				hr = lib->GetTypeInfoOfGuid(IID_IAccessible, out);
				lib->Release();
				return hr;
			}
			HRESULT STDMETHODCALLTYPE GetIDsOfNames(REFIID, LPOLESTR* names, UINT n, LCID locale, DISPID* ids) override {
				ITypeInfo* info = nullptr;
				auto hr = GetTypeInfo(0, locale, &info);
				if (FAILED(hr)) return hr;
				hr = DispGetIDsOfNames(info, names, n, ids);
				info->Release();
				return hr;
			}
			HRESULT STDMETHODCALLTYPE Invoke(DISPID id, REFIID, LCID locale, WORD flags, DISPPARAMS* params,
				VARIANT* result, EXCEPINFO* error, UINT* arg) override {
				ITypeInfo* info = nullptr;
				auto hr = GetTypeInfo(0, locale, &info);
				if (FAILED(hr)) return hr;
				hr = DispInvoke(this, info, id, flags, params, result, error, arg);
				info->Release();
				return hr;
			}
			HRESULT STDMETHODCALLTYPE get_accParent(IDispatch** out) override {
				if (!out) return E_POINTER;
				*out = nullptr;
				if (!Snapshot()) return S_FALSE;
				return AccessibleObjectFromWindow(m_Window, OBJID_WINDOW, IID_IDispatch, reinterpret_cast<void**>(out));
			}
			HRESULT STDMETHODCALLTYPE get_accChildCount(long* count) override {
				if (!count) return E_POINTER;
				auto items = Snapshot();
				*count = items ? long(items->size()) : 0;
				return S_OK;
			}
			HRESULT STDMETHODCALLTYPE get_accChild(VARIANT, IDispatch** out) override {
				if (!out) return E_POINTER;
				*out = nullptr;
				return S_FALSE;
			}
			HRESULT STDMETHODCALLTYPE get_accName(VARIANT child, BSTR* out) override {
				auto items = Snapshot();
				if (Self(child) && items) {
					if (!out) return E_POINTER;
					wchar_t title[512]{};
					GetWindowTextW(m_Window, title, 512);
					*out = SysAllocString(title);
					return *out ? S_OK : E_OUTOFMEMORY;
				}
				auto* item = Child(items, child);
				return item ? String(out, item->Name) : E_INVALIDARG;
			}
			HRESULT STDMETHODCALLTYPE get_accValue(VARIANT child, BSTR* out) override {
				auto items = Snapshot();
				auto* item = Child(items, child);
				return item ? String(out, item->Text) : String(out, {});
			}
			HRESULT STDMETHODCALLTYPE get_accRole(VARIANT child, VARIANT* out) override {
				static constexpr long roles[] = { ROLE_SYSTEM_GROUPING, ROLE_SYSTEM_STATICTEXT, ROLE_SYSTEM_GRAPHIC,
					ROLE_SYSTEM_PUSHBUTTON, ROLE_SYSTEM_CHECKBUTTON, ROLE_SYSTEM_SLIDER, ROLE_SYSTEM_PROGRESSBAR,
					ROLE_SYSTEM_TEXT, ROLE_SYSTEM_PANE, ROLE_SYSTEM_TABLE, ROLE_SYSTEM_COMBOBOX, ROLE_SYSTEM_LINK };
				if (Self(child)) return Number(out, ROLE_SYSTEM_CLIENT);
				auto items = Snapshot();
				auto* item = Child(items, child);
				return item && item->Role < std::size(roles) ? Number(out, roles[item->Role]) : E_INVALIDARG;
			}
			HRESULT STDMETHODCALLTYPE get_accState(VARIANT child, VARIANT* out) override {
				if (Self(child)) return Number(out, 0);
				auto items = Snapshot();
				auto* item = Child(items, child);
				if (!item) return E_INVALIDARG;
				long flags = item->Actions & 1 ? STATE_SYSTEM_FOCUSABLE : 0;
				if (item->State & 1) flags |= STATE_SYSTEM_UNAVAILABLE;
				if (item->State & 2) flags |= STATE_SYSTEM_FOCUSED;
				if (item->State & 4) flags |= STATE_SYSTEM_READONLY;
				if (item->State & 8) flags |= STATE_SYSTEM_CHECKED;
				if (item->Role == 10) flags |= item->State & 16 ? STATE_SYSTEM_EXPANDED : STATE_SYSTEM_COLLAPSED;
				if (item->State & 256) flags |= STATE_SYSTEM_OFFSCREEN;
				return Number(out, flags);
			}
			HRESULT STDMETHODCALLTYPE get_accFocus(VARIANT* out) override {
				auto items = Snapshot();
				if (items) for (size_t i = 0; i < items->size(); ++i)
					if ((*items)[i].State & 2) return Number(out, long(i + 1));
				return Empty(out);
			}
			HRESULT STDMETHODCALLTYPE get_accSelection(VARIANT* out) override { return Empty(out); }
			HRESULT STDMETHODCALLTYPE get_accDefaultAction(VARIANT child, BSTR* out) override {
				auto items = Snapshot();
				auto* item = Child(items, child);
				switch (item ? DefaultAction(*item) : 0) {
					case 1: return String(out, "Focus");
					case 2: return String(out, "Activate");
					case 4: return String(out, "Increase");
					case 32: return String(out, "Pick up");
					case 64: return String(out, "Drop");
					default: return String(out, {});
				}
			}
			HRESULT STDMETHODCALLTYPE accSelect(long flags, VARIANT child) override {
				auto items = Snapshot();
				auto* item = Child(items, child);
				return item && (flags & SELFLAG_TAKEFOCUS) && RequestAccessibility(m_Session, item->Id, 1) ? S_OK : S_FALSE;
			}
			HRESULT STDMETHODCALLTYPE accDoDefaultAction(VARIANT child) override {
				auto items = Snapshot();
				auto* item = Child(items, child);
				return item && RequestAccessibility(m_Session, item->Id, DefaultAction(*item)) ? S_OK : S_FALSE;
			}
			HRESULT STDMETHODCALLTYPE accLocation(long* x, long* y, long* w, long* h, VARIANT child) override {
				if (!x || !y || !w || !h) return E_POINTER;
				auto items = Snapshot();
				POINT point{};
				if (!items || !ClientToScreen(m_Window, &point)) return S_FALSE;
				if (Self(child)) {
					RECT r{};
					GetClientRect(m_Window, &r);
					*x = point.x; *y = point.y; *w = r.right; *h = r.bottom;
				} else if (auto* item = Child(items, child)) {
					*x = point.x + long(item->X); *y = point.y + long(item->Y);
					*w = long(item->Width); *h = long(item->Height);
				} else return E_INVALIDARG;
				return S_OK;
			}
			HRESULT STDMETHODCALLTYPE accHitTest(long x, long y, VARIANT* out) override {
				auto items = Snapshot();
				POINT p{x, y};
				RECT r{};
				if (!items || !ScreenToClient(m_Window, &p) || !GetClientRect(m_Window, &r) || !PtInRect(&r, p)) return Empty(out);
				for (size_t i = items->size(); i > 0; --i) {
					const auto& n = (*items)[i-1];
					if (n.Contains(float(p.x), float(p.y))) return Number(out, long(i));
				}
				return Number(out, 0);
			}
			HRESULT STDMETHODCALLTYPE accNavigate(long direction, VARIANT from, VARIANT* out) override {
				auto items = Snapshot();
				if (!items || items->empty()) return Empty(out);
				const auto end = long(items->size());
				if (Self(from)) {
					if (direction == NAVDIR_FIRSTCHILD) return Number(out, 1);
					if (direction == NAVDIR_LASTCHILD) return Number(out, end);
				} else if (Child(items, from)) {
					if (direction == NAVDIR_NEXT && from.lVal < end) return Number(out, from.lVal + 1);
					if (direction == NAVDIR_PREVIOUS && from.lVal > 1) return Number(out, from.lVal - 1);
				}
				return Empty(out);
			}
			HRESULT STDMETHODCALLTYPE get_accDescription(VARIANT, BSTR* out) override { return String(out, {}); }
			HRESULT STDMETHODCALLTYPE get_accHelp(VARIANT, BSTR* out) override { return String(out, {}); }
			HRESULT STDMETHODCALLTYPE get_accHelpTopic(BSTR*, VARIANT, long*) override { return E_NOTIMPL; }
			HRESULT STDMETHODCALLTYPE get_accKeyboardShortcut(VARIANT, BSTR* out) override { return String(out, {}); }
			HRESULT STDMETHODCALLTYPE put_accName(VARIANT, BSTR) override { return E_NOTIMPL; }
			HRESULT STDMETHODCALLTYPE put_accValue(VARIANT, BSTR) override { return E_NOTIMPL; }
		};

		HWND s_AccessWindow = nullptr;
		LRESULT CALLBACK AccessibleProc(HWND hwnd, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR) {
			if (msg == WM_GETOBJECT && static_cast<LONG>(l) == OBJID_CLIENT) {
				auto* object = new (std::nothrow) AccessibleWindow(hwnd, s_AccessSession);
				if (!object) return 0;
				const auto result = LresultFromObject(IID_IAccessible, w, object);
				object->Release();
				return result;
			}
			if (msg == WM_NCDESTROY) {
				RemoveWindowSubclass(hwnd, AccessibleProc, id);
				s_AccessWindow = nullptr;
			}
			return DefSubclassProc(hwnd, msg, w, l);
		}

		bool UpdateMSAA(HWND hwnd, uint64_t, const Items& items, const Items* old) {
			if (s_AccessWindow != hwnd) {
				if (s_AccessWindow) {
					RemoveWindowSubclass(s_AccessWindow, AccessibleProc, 1);
					NotifyWinEvent(EVENT_OBJECT_REORDER, s_AccessWindow, OBJID_CLIENT, CHILDID_SELF);
				}
				s_AccessWindow = nullptr;
				if (!hwnd || !SetWindowSubclass(hwnd, AccessibleProc, 1, 0)) return false;
				s_AccessWindow = hwnd;
			}
			if (!hwnd) return false;
			const bool reorder = !old || items.size() != old->size() ||
				!std::equal(items.begin(), items.end(), old->begin(), [](const auto& a, const auto& b) { return a.Id == b.Id && a.Role == b.Role; });
			if (reorder) NotifyWinEvent(EVENT_OBJECT_REORDER, hwnd, OBJID_CLIENT, CHILDID_SELF);
			for (size_t i = 0; i < items.size(); ++i) {
				const auto& n = items[i];
				auto notify = [&](DWORD event) { NotifyWinEvent(event, hwnd, OBJID_CLIENT, LONG(i+1)); };
				if ((n.State & 2) && (reorder || !((*old)[i].State & 2))) notify(EVENT_OBJECT_FOCUS);
				if (reorder) continue;
				const auto& before = (*old)[i];
				if (n.State != before.State) notify(EVENT_OBJECT_STATECHANGE);
				if (n.Text != before.Text) notify(EVENT_OBJECT_VALUECHANGE);
				if (n.Name != before.Name) notify(EVENT_OBJECT_NAMECHANGE);
				if (n.X != before.X || n.Y != before.Y || n.Width != before.Width || n.Height != before.Height)
					notify(EVENT_OBJECT_LOCATIONCHANGE);
			}
			return true;
		}
	}
}
