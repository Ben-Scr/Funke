#define FUNKE_UI_BUILD
#include "Bridge.hpp"
#include "FunkeUI.hpp"
#include "WidgetAuthoring.hpp"
#include "Canvas.hpp"
#include <utility>
#include "Packages/PackageApi.hpp"
#include "Scripting/ScriptContext.hpp"
#include "Core/Platform.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_map>

namespace Funke::UI {
	namespace {
		using WidthCallback = float (*)(uint64_t, const char*, int, float, int);
		using StepCallback = int (*)(uint64_t, const char*, int, int, int);
		struct Metrics {
			uint64_t Handle = 0;
			WidthCallback Width = nullptr;
			StepCallback Step = nullptr;
		};
		thread_local Metrics s_Current;
		template<bool Rich>
		float MeasureLabel(std::string_view text, float size) {
			const auto width = s_Current.Width(s_Current.Handle, text.data(), int(text.size()), size, Rich);
			return std::isfinite(width) && width >= 0 ? width : 0;
		}
		int StepLabel(std::string_view text, int offset, bool forward) {
			return s_Current.Step(s_Current.Handle, text.data(), int(text.size()), offset, forward);
		}
		struct Binding {
			Metrics Callbacks;
			bool OwnsMount = false;
			std::unique_ptr<Document> Detached;
			Document* Tree = nullptr;
		};
		uint64_t s_NextHandle = 1;
		std::unordered_map<uint64_t, Binding> s_Bindings;
		thread_local std::string s_CreateError;

		template<class F>
		int WithTree(uint64_t handle, F action) noexcept {
			try {
				auto it = s_Bindings.find(handle);
				if (it == s_Bindings.end()) return -1;
				if (!it->second.Callbacks.Handle) return action(*it->second.Tree);
				struct Restore {
					Metrics Previous;
					~Restore() { s_Current = Previous; }
				} restore{ std::exchange(s_Current, it->second.Callbacks) };
				return action(*it->second.Tree);
			} catch (...) {
				// Exceptions cannot cross the managed boundary.
			}
			return -1;
		}
	}

	void ForgetBinding(Document& document) {
		std::erase_if(s_Bindings, [&](const auto& pair) { return pair.second.Tree == &document; });
	}
	void ClearBindings() { s_Bindings.clear(); }

	extern "C" FUNKE_PACKAGE_API int Funke_UI_EditorSelection(EditorSelection* selection, int size) noexcept {
		try { return selection && size == sizeof(EditorSelection) && GetEditorSelection(*selection); }
		catch (...) { return -1; }
	}
	extern "C" FUNKE_PACKAGE_API int Funke_UI_SceneAction(SceneAction action) noexcept {
		try { return RunSceneAction(action); } catch (...) { return -1; }
	}
	extern "C" FUNKE_PACKAGE_API int Funke_UI_SceneMounts(int restore) noexcept {
		try {
			auto* scene = EditingScene();
			if (!scene) scene = ScriptContext::GetScene();
			if (!scene) return 0;
			if (restore) return RestoreAuthored(*scene);
			Unmount(*scene);
			return 1;
		} catch (...) { return -1; }
	}

	// Handle zero reads the serialized component. Other handles snapshot the live document.
	extern "C" FUNKE_PACKAGE_API int Funke_UI_Snapshot(uint64_t handle, uint64_t owner, CanvasSettings* settings,
		int size, Widget* widgets, int capacity, char* labels, int bytes, int* count, int* length, int stride) noexcept {
		if (!settings || size != sizeof(CanvasSettings) || !count || !length || stride != sizeof(Widget)
			|| capacity < 0 || bytes < 0) return -2;
		try {
			WidgetTree tree;
			if (handle) {
				if (WithTree(handle, [&](Document& doc) {
					settings->Palette = doc.Snapshot(tree);
					if (!GetScaling(doc, settings->Scale)) settings->Scale = {};
					return true;
				}) != 1) return -5;
			} else {
				const auto result = ReadCanvas(owner, *settings, tree);
				if (result != EditResult::Applied) return int(result);
			}
			if (tree.Labels().size() > INT32_MAX || tree.Count() > INT32_MAX) return -2;
			*count = int(tree.Count());
			*length = int(tree.Labels().size());
			if (*count > capacity || *length > bytes) return 0;
			if ((*count && !widgets) || (*length && !labels)) return -2;
			if (*count) std::memcpy(widgets, tree.Nodes().data(), tree.Nodes().size_bytes());
			if (*length) std::memcpy(labels, tree.Labels().data(), *length);
			return 1;
		} catch (...) { return -5; }
	}
	extern "C" FUNKE_PACKAGE_API int Funke_UI_Commit(CanvasSettings* settings, int size, const Widget* widgets,
		int count, const char* labels, int bytes, int stride, const char* label, int remove) noexcept {
		if (!settings || size != sizeof(CanvasSettings) || stride != sizeof(Widget)
			|| count < 0 || bytes < 0 || (count && !widgets) || (bytes && !labels)) return -2;
		try {
			return int(CommitCanvas(*settings, { widgets, size_t(count) }, { labels ? labels : "", size_t(bytes) }, label, remove != 0));
		} catch (...) { return -5; }
	}

	extern "C" FUNKE_PACKAGE_API int Funke_UI_ListRange(float viewportHeight, float offset,
		uint32_t count, float height, uint32_t overscan, ListRange* result) noexcept {
		return result && GetListRange(viewportHeight, offset, count, height, overscan, *result);
	}

	extern "C" FUNKE_PACKAGE_API uint64_t Funke_UI_CreateV2(int mode, uint64_t entity,
		float width, float height, int widgetSize, int eventSize, int themeSize, int animationSize) noexcept {
		s_CreateError.clear();
		if (widgetSize != sizeof(Widget) || eventSize != sizeof(Event) || themeSize != sizeof(Theme)
			|| animationSize != sizeof(Animation) || mode < 0 || mode > 3) {
			s_CreateError = "The Funke.UI.CSharp and native Funke.UI packages are different versions; rebuild both.";
			return 0;
		}
		const auto id = s_NextHandle++;
		try {
			auto& b = s_Bindings[id];
			if (mode == 1) {
				b.Detached = std::make_unique<Document>();
				b.Tree = b.Detached.get();
			} else {
				auto* scene = mode == 3 ? EditingScene() : nullptr;
				if (!scene) scene = ScriptContext::GetScene();
				if (!scene) {
					s_CreateError = "No scene is running a script here. Mount canvases from a script callback such as OnStart, "
						"on the main thread.";
					s_Bindings.erase(id);
					return 0;
				}
				b.OwnsMount = mode != 3;
				b.Tree = mode == 3 ? Authored(*scene, entity) : mode == 2 ? MountWorld(*scene, entity, width, height) : Mount(*scene);
				if (!b.Tree) s_CreateError = mode == 3
					? "Entity " + std::to_string(entity) + " has no Widget Canvas component in this scene."
					: mode == 2 ? "Entity " + std::to_string(entity) + " is not a world UI root of this scene (a root with a "
						"RectTransform and a 2D or 3D transform), the size is not positive, or the root already has a world "
						"canvas: an authored Widget Canvas or another MountWorld. Use one canvas per world root."
					: "The screen canvas could not be attached to the scene.";
			}
			if (b.Tree) return id;
		} catch (...) {}
		s_Bindings.erase(id);
		return 0;
	}
	// Why the last create on this thread returned zero. Returns the full length; copies when it fits.
	extern "C" FUNKE_PACKAGE_API int Funke_UI_CreateError(char* dst, int capacity) noexcept {
		if (dst && capacity >= 0 && size_t(capacity) >= s_CreateError.size())
			std::memcpy(dst, s_CreateError.data(), s_CreateError.size());
		return int(s_CreateError.size());
	}
	extern "C" FUNKE_PACKAGE_API int Funke_UI_GetLayer(uint64_t id, LayerSettings* layer, int size) noexcept {
		if (!layer || size != sizeof(LayerSettings)) return -1;
		return WithTree(id, [&](Document& tree) { return GetLayer(tree, *layer); });
	}
	extern "C" FUNKE_PACKAGE_API int Funke_UI_SetLayer(uint64_t id, const LayerSettings* layer, int size) noexcept {
		if (!layer || size != sizeof(LayerSettings)) return -1;
		return WithTree(id, [&](Document& tree) { return SetLayer(tree, *layer); });
	}

	extern "C" FUNKE_PACKAGE_API void Funke_UI_Destroy(uint64_t id) noexcept {
		auto it = s_Bindings.find(id);
		if (it == s_Bindings.end()) return;
		if (it->second.OwnsMount) Unmount(*it->second.Tree);
		else s_Bindings.erase(it);
	}

	extern "C" FUNKE_PACKAGE_API int Funke_UI_Submit(uint64_t id, const Widget* widgets, int count,
		const char* text, int bytes) noexcept {
		if (count < 0 || bytes < 0 || (count && !widgets) || (bytes && !text)) return 0;
		return WithTree(id, [&](Document& tree) {
			const auto known = tree.Duplicates().size();
			if (!tree.Submit({ widgets, size_t(count) }, { text ? text : "", size_t(bytes) })) return 0;
			// 2 asks the caller to read and report the keys that were submitted twice for the first time.
			return tree.Duplicates().size() > known ? 2 : 1;
		});
	}
	// Copies duplicate key records from `first` on; returns how many the document has in all.
	extern "C" FUNKE_PACKAGE_API int Funke_UI_Duplicates(uint64_t id, int first, DuplicateKey* records, int capacity, int stride) noexcept {
		if (first < 0 || capacity < 0 || (capacity && !records) || stride != sizeof(DuplicateKey)) return -1;
		return WithTree(id, [&](Document& tree) {
			const auto all = tree.Duplicates();
			for (size_t i = size_t(first), n = 0; i < all.size() && n < size_t(capacity); ++i, ++n) records[n] = all[i];
			return int(all.size());
		});
	}
	// The submitted widget with its label and then its accessible name in utf8 (offsets rewritten to that buffer).
	// Returns 1 when copied, 2 when the text needs `*required` bytes, 0 for an unknown key.
	extern "C" FUNKE_PACKAGE_API int Funke_UI_WidgetInfo(uint64_t id, Key key, Widget* spec, int stride, char* utf8,
		int capacity, int* required) noexcept {
		if (!spec || stride != sizeof(Widget) || !required || capacity < 0 || (capacity && !utf8)) return -1;
		return WithTree(id, [&](Document& tree) {
			std::string_view label, name;
			if (!tree.GetWidget(key, *spec, &label, &name)) return 0;
			const auto total = label.size() + name.size();
			if (total > INT32_MAX) return -1;
			*required = int(total);
			spec->TextOffset = 0;
			spec->TextLength = uint32_t(label.size());
			spec->NameOffset = uint32_t(label.size());
			spec->NameLength = uint32_t(name.size());
			spec->HintOffset = spec->HintLength = 0;
			if (total > size_t(capacity)) return 2;
			if (!label.empty()) std::memcpy(utf8, label.data(), label.size());
			if (!name.empty()) std::memcpy(utf8 + label.size(), name.data(), name.size());
			return 1;
		});
	}
	// Children of `key` (zero: the roots), or with `pick` every widget under (x, y) front to back. Returns the count.
	extern "C" FUNKE_PACKAGE_API int Funke_UI_Widgets(uint64_t id, Key key, int pick, float x, float y, Key* keys, int capacity) noexcept {
		if (capacity < 0 || (capacity && !keys) || (pick && (!std::isfinite(x) || !std::isfinite(y)))) return -1;
		return WithTree(id, [&](Document& tree) {
			const std::span<Key> output{ keys, size_t(capacity) };
			const auto count = pick ? tree.HitTestAll(x, y, output) : tree.GetChildren(key, output);
			return int(std::min<size_t>(count, INT32_MAX));
		});
	}

	struct ValueChange { Key Id; float Value; uint32_t Scroll; };
	extern "C" FUNKE_PACKAGE_API int Funke_UI_Change(uint64_t id, const ValueChange* changes, int count) noexcept {
		if (count < 0 || (count && !changes)) return 0;
		return WithTree(id, [&](Document& tree) {
			for (int i = 0; i < count; ++i) {
				const auto& c = changes[i];
				if (!(c.Scroll ? tree.SetScroll(c.Id, c.Value) : tree.SetValue(c.Id, c.Value))) return false;
			}
			return true;
		});
	}

	extern "C" FUNKE_PACKAGE_API int Funke_UI_Text(uint64_t id, Key key, const char* text, int bytes) noexcept {
		if (bytes < 0 || (bytes && !text)) return 0;
		return WithTree(id, [&](Document& tree) { return tree.SetText(key, { text ? text : "", size_t(bytes) }); });
	}
	extern "C" FUNKE_PACKAGE_API int Funke_UI_ReadText(uint64_t id, Key key, char* dst, int capacity) noexcept {
		return WithTree(id, [&](Document& tree) {
			std::string_view text;
			if (!key) text = tree.Selection();
			else if (!tree.GetText(key, text)) return -1;
			if (dst && !text.empty() && capacity >= 0 && size_t(capacity) >= text.size())
				std::memcpy(dst, text.data(), text.size());
			return int(text.size());
		});
	}
	extern "C" FUNKE_PACKAGE_API int Funke_UI_Focused(uint64_t id, Key* key) noexcept {
		return WithTree(id, [&](Document& tree) {
			if (!key) return false;
			*key = tree.Focused();
			return true;
		});
	}
	extern "C" FUNKE_PACKAGE_API int Funke_UI_SetFocus(uint64_t id, Key key) noexcept {
		return WithTree(id, [&](Document& tree) { return tree.SetFocus(key); });
	}
	extern "C" FUNKE_PACKAGE_API int Funke_UI_GetSelection(uint64_t id, TextSelection* range, int size) noexcept {
		return WithTree(id, [&](Document& tree) {
			return range && size == sizeof(TextSelection) && tree.GetSelection(*range);
		});
	}
	extern "C" FUNKE_PACKAGE_API int Funke_UI_SetSelection(uint64_t id, int anchor, int caret) noexcept {
		return WithTree(id, [&](Document& tree) { return tree.SetSelection(anchor, caret); });
	}
	extern "C" FUNKE_PACKAGE_API int Funke_UI_Format(uint64_t id, Key field, uint32_t action, uint32_t value) noexcept {
		return WithTree(id, [&](Document& tree) { return action <= uint32_t(FormatAction::Size) && tree.Format(field, FormatAction(action), value); });
	}
	extern "C" FUNKE_PACKAGE_API int Funke_UI_FormatLink(uint64_t id, Key field, const char* url, int bytes) noexcept {
		if (bytes < 0 || (bytes && !url)) return 0;
		return WithTree(id, [&](Document& tree) { return tree.FormatLink(field, { url ? url : "", size_t(bytes) }); });
	}
	extern "C" FUNKE_PACKAGE_API int Funke_UI_InsertImage(uint64_t id, Key field, uint64_t texture, float width, float height) noexcept {
		return WithTree(id, [&](Document& tree) { return tree.InsertImage(field, texture, width, height); });
	}
	// InsertImage with the alt text screen readers say for the image (UTF-8).
	extern "C" FUNKE_PACKAGE_API int Funke_UI_InsertImageAlt(uint64_t id, Key field, uint64_t texture, float width, float height,
		const char* alt, int bytes) noexcept {
		if (bytes < 0 || (bytes && !alt)) return 0;
		return WithTree(id, [&](Document& tree) { return tree.InsertImage(field, texture, width, height, { alt ? alt : "", size_t(bytes) }); });
	}
	// Copies link `index` of a rich text into dst when it fits; returns its length in bytes, -2 when there is none.
	extern "C" FUNKE_PACKAGE_API int Funke_UI_GetLink(uint64_t id, Key key, uint32_t index, char* dst, int capacity) noexcept {
		return WithTree(id, [&](Document& tree) {
			std::string_view url;
			if (!tree.GetLink(key, index, url)) return -2;
			if (dst && !url.empty() && capacity >= 0 && size_t(capacity) >= url.size()) std::memcpy(dst, url.data(), url.size());
			return int(url.size());
		});
	}
	extern "C" FUNKE_PACKAGE_API int Funke_UI_GetFormat(uint64_t id, Key field, TextFormat* format, int size) noexcept {
		return WithTree(id, [&](Document& tree) { return format && size == sizeof(TextFormat) && tree.GetFormat(field, *format); });
	}
	extern "C" FUNKE_PACKAGE_API int Funke_UI_GetPointer(uint64_t id, float* x, float* y) noexcept {
		return WithTree(id, [&](Document& tree) { return x && y && tree.GetPointer(*x, *y); });
	}
	extern "C" FUNKE_PACKAGE_API int Funke_UI_Hovered(uint64_t id, Key* key) noexcept {
		return WithTree(id, [&](Document& tree) {
			if (!key) return false;
			*key = tree.Hovered();
			return true;
		});
	}
	extern "C" FUNKE_PACKAGE_API int Funke_UI_GetScroll(uint64_t id, Key key, ScrollMetrics* metrics, int size) noexcept {
		return WithTree(id, [&](Document& tree) {
			return metrics && size == sizeof(ScrollMetrics) && tree.GetScroll(key, *metrics);
		});
	}
	extern "C" FUNKE_PACKAGE_API int Funke_UI_ScrollIntoView(uint64_t id, Key key) noexcept {
		return WithTree(id, [&](Document& tree) { return tree.ScrollIntoView(key); });
	}
	extern "C" FUNKE_PACKAGE_API int Funke_UI_FocusedField(uint64_t id, Key* key) noexcept {
		return WithTree(id, [&](Document& tree) {
			if (!key) return false;
			*key = tree.FocusedField();
			return true;
		});
	}
	extern "C" FUNKE_PACKAGE_API int Funke_UI_IsMultiline(uint64_t id) noexcept {
		return WithTree(id, [](Document& tree) { return tree.IsMultiline(); });
	}
	extern "C" FUNKE_PACKAGE_API int Funke_UI_HitTest(uint64_t id, float x, float y, Key* key) noexcept {
		return WithTree(id, [&](Document& tree) {
			if (!key || !std::isfinite(x) || !std::isfinite(y)) return false;
			*key = tree.HitTest(x, y);
			return true;
		});
	}
	extern "C" FUNKE_PACKAGE_API int Funke_UI_GetGeometry(uint64_t id, Key key, Rect* geometry) noexcept {
		return WithTree(id, [&](Document& tree) { return geometry && tree.GetGeometry(key, *geometry); });
	}
	extern "C" FUNKE_PACKAGE_API int Funke_UI_SetGeometry(uint64_t id, Key key, const Rect* geometry) noexcept {
		return WithTree(id, [&](Document& tree) { return geometry && tree.SetGeometry(key, *geometry); });
	}
	extern "C" FUNKE_PACKAGE_API int Funke_UI_Edit(uint64_t id, EditAction action, const char* text, int bytes, int extend) noexcept {
		if (bytes < 0 || (bytes && !text)) return 0;
		return WithTree(id, [&](Document& tree) { return tree.Edit(action, { text ? text : "", size_t(bytes) }, extend != 0); });
	}
	extern "C" FUNKE_PACKAGE_API int Funke_UI_EditGroup(uint64_t id, Key field, int begin, int joinLast) noexcept {
		return WithTree(id, [&](Document& tree) { return begin ? tree.BeginEditGroup(field, joinLast != 0) : tree.EndEditGroup(field); });
	}
	extern "C" FUNKE_PACKAGE_API int Funke_UI_Touch(uint64_t id, int64_t finger, Contact phase, float x, float y) noexcept {
		return WithTree(id, [&](Document& tree) { return tree.Touch(finger, phase, x, y); });
	}
	extern "C" FUNKE_PACKAGE_API int Funke_UI_Animate(uint64_t id, Key key, const Animation* track) noexcept {
		return WithTree(id, [&](Document& tree) { return track && tree.Animate(key, *track); });
	}
	extern "C" FUNKE_PACKAGE_API int Funke_UI_StopAnimation(uint64_t id, Key key, int finish) noexcept {
		return WithTree(id, [&](Document& tree) { return tree.StopAnimation(key, finish != 0); });
	}
	extern "C" FUNKE_PACKAGE_API int Funke_UI_Pose(uint64_t id, Key key, Pose* pose) noexcept {
		return WithTree(id, [&](Document& tree) { return pose && tree.GetPose(key, *pose); });
	}
	extern "C" FUNKE_PACKAGE_API int Funke_UI_Theme(uint64_t id, const Theme* theme) noexcept {
		return WithTree(id, [&](Document& tree) { return theme && tree.SetTheme(*theme); });
	}
	extern "C" FUNKE_PACKAGE_API int Funke_UI_Poll(uint64_t id, Event* events, int count) noexcept {
		if (!events || count <= 0) return 0;
		return WithTree(id, [&](Document& tree) { return int(tree.Poll({ events, size_t(count) })); });
	}
	extern "C" FUNKE_PACKAGE_API int Funke_UI_Bounds(uint64_t id, Key key, Rect* bounds) noexcept {
		return WithTree(id, [&](Document& tree) { return bounds && tree.GetBounds(key, *bounds); });
	}
	extern "C" FUNKE_PACKAGE_API int Funke_UI_Value(uint64_t id, Key key, float* value) noexcept {
		return WithTree(id, [&](Document& tree) { return value && tree.GetValue(key, *value); });
	}
	// Returns how many visible children the Split has, filling at most capacity shares; -1 for an unknown canvas.
	extern "C" FUNKE_PACKAGE_API int Funke_UI_SplitShares(uint64_t id, Key key, float* shares, int capacity) noexcept {
		if (capacity < 0 || (capacity && !shares)) return -1;
		return WithTree(id, [&](Document& tree) {
			return int(tree.GetSplitShares(key, { shares, size_t(capacity) }));
		});
	}
	extern "C" FUNKE_PACKAGE_API int Funke_UI_Stats(uint64_t id, Stats* stats) noexcept {
		return WithTree(id, [&](Document& tree) {
			if (!stats) return false;
			*stats = tree.GetStats();
			return true;
		});
	}
	extern "C" FUNKE_PACKAGE_API int Funke_UI_CanEdit(uint64_t id) noexcept {
		return WithTree(id, [](Document& tree) { return tree.CanEdit(); });
	}
	extern "C" FUNKE_PACKAGE_API int Funke_UI_ScreenReaderEnabled(uint64_t id) noexcept {
		return WithTree(id, [](Document& tree) { return tree.ScreenReaderEnabled(); });
	}
	extern "C" FUNKE_PACKAGE_API int Funke_UI_SetScreenReaderEnabled(uint64_t id, int enabled) noexcept {
		return WithTree(id, [&](Document& tree) { tree.SetScreenReaderEnabled(enabled != 0); return true; });
	}
	extern "C" FUNKE_PACKAGE_API int Funke_UI_GetScaling(uint64_t id, Scaling* scaling, int size, float* scale) noexcept {
		if (!scaling || !scale || size != sizeof(Scaling)) return -1;
		return WithTree(id, [&](Document& tree) {
			*scale = GetScale(tree);
			return GetScaling(tree, *scaling);
		});
	}
	extern "C" FUNKE_PACKAGE_API int Funke_UI_SetScaling(uint64_t id, const Scaling* scaling, int size) noexcept {
		if (!scaling || size != sizeof(Scaling)) return -1;
		return WithTree(id, [&](Document& tree) { return SetScaling(tree, *scaling); });
	}
	extern "C" FUNKE_PACKAGE_API int Funke_UI_ScreenReaderAdapter(uint64_t id) noexcept {
		return WithTree(id, [](Document& tree) { return int(GetScreenReaderAdapter(tree)); });
	}
	extern "C" FUNKE_PACKAGE_API int Funke_UI_ScreenReaderBounds(uint64_t id, Key key, Rect* bounds, uint32_t view) noexcept {
		return WithTree(id, [&](Document& tree) {
			if (!bounds) return false;
			*bounds = {};
			return GetScreenReaderBounds(tree, key, *bounds, view);
		});
	}
	extern "C" FUNKE_PACKAGE_API int Funke_UI_ScreenReaderHitTest(uint64_t id, float x, float y, Key* key) noexcept {
		return WithTree(id, [&](Document& tree) {
			if (!key || !std::isfinite(x) || !std::isfinite(y)) return false;
			*key = ScreenReaderHitTest(tree, x, y);
			return true;
		});
	}
	extern "C" FUNKE_PACKAGE_API int Funke_UI_ApplyKeyboardEdit(uint64_t id, const char* text, int bytes,
		int anchor, int caret, int start, int end) noexcept {
		if (bytes < 0 || (bytes && !text)) return 0;
		return WithTree(id, [&](Document& tree) {
			return tree.ApplyKeyboardEdit({ { text ? text : "", size_t(bytes) }, anchor, caret, start, end });
		});
	}
	extern "C" FUNKE_PACKAGE_API int Funke_UI_GetKeyboardState(uint64_t id, char* dst, int capacity,
		int* bytes, int* anchor, int* caret, int* start, int* end) noexcept {
		if (capacity < 0 || !bytes || !anchor || !caret || !start || !end) return -1;
		return WithTree(id, [&](Document& tree) {
			KeyboardState field;
			if (!tree.GetKeyboardState(field)) return false;
			*bytes = int(field.Text.size());
			*anchor = field.Anchor;
			*caret = field.Caret;
			*start = field.MarkStart;
			*end = field.MarkEnd;
			if (dst && capacity >= *bytes && *bytes) std::memcpy(dst, field.Text.data(), *bytes);
			return true;
		});
	}
	extern "C" FUNKE_PACKAGE_API int Funke_UI_Compose(uint64_t id, const char* text, int bytes, int start, int length, int commit) noexcept {
		if (bytes < 0 || (bytes && !text)) return 0;
		return WithTree(id, [&](Document& tree) {
			const std::string_view value(text ? text : "", size_t(bytes));
			return commit ? tree.CommitComposition(value) : tree.SetComposition(value, start, length);
		});
	}
	extern "C" FUNKE_PACKAGE_API int Funke_UI_CancelComposition(uint64_t id) noexcept {
		return WithTree(id, [](Document& tree) { return tree.CancelComposition(); });
	}
	extern "C" FUNKE_PACKAGE_API int Funke_UI_GetComposition(uint64_t id, char* dst, int capacity, int* start, int* length) noexcept {
		if (capacity < 0 || !start || !length) return -1;
		return WithTree(id, [&](Document& tree) {
			Composition c;
			if (!tree.GetComposition(c)) return 0;
			*start = c.Start;
			*length = c.Length;
			if (dst && size_t(capacity) >= c.Text.size()) std::memcpy(dst, c.Text.data(), c.Text.size());
			return int(c.Text.size());
		});
	}
	extern "C" FUNKE_PACKAGE_API int Funke_UI_GetDropdown(uint64_t id, Key key, DropdownState* state, int size) noexcept {
		return WithTree(id, [&](Document& tree) { return state && size == sizeof(DropdownState) && tree.GetDropdown(key, *state); });
	}
	extern "C" FUNKE_PACKAGE_API int Funke_UI_SetDropdownOpen(uint64_t id, Key key, int open) noexcept {
		return WithTree(id, [&](Document& tree) { return tree.SetDropdownOpen(key, open != 0); });
	}
	extern "C" FUNKE_PACKAGE_API int Funke_UI_OpenMenu(uint64_t id, Key owner, float x, float y,
		const char* items, int bytes, int selected) noexcept {
		if (bytes < 0 || (bytes && !items)) return 0;
		return WithTree(id, [&](Document& tree) { return tree.OpenMenu(owner, x, y, { items, size_t(bytes) }, selected); });
	}
	extern "C" FUNKE_PACKAGE_API int Funke_UI_CloseMenu(uint64_t id) noexcept {
		return WithTree(id, [&](Document& tree) { return tree.CloseMenu(); });
	}
	extern "C" FUNKE_PACKAGE_API int Funke_UI_GetDrag(uint64_t id, DragState* state, int size) noexcept {
		return WithTree(id, [&](Document& tree) {
			if (!state || size != sizeof(DragState)) return false;
			*state = tree.GetDrag();
			return true;
		});
	}
	extern "C" FUNKE_PACKAGE_API int Funke_UI_CancelDrag(uint64_t id) noexcept {
		return WithTree(id, [](Document& tree) { return tree.CancelDrag(); });
	}
	// Files from the OS: hosts feed real drops; C# uses it for previews and tests. Returns whether a widget takes them.
	extern "C" FUNKE_PACKAGE_API int Funke_UI_DragFiles(uint64_t id, Contact phase, float x, float y, const char* paths, int bytes) noexcept {
		if (uint32_t(phase) > uint32_t(Contact::Cancel) || bytes < 0 || (bytes && !paths)) return 0;
		return WithTree(id, [&](Document& tree) { return tree.DragFiles(phase, x, y, { paths ? paths : "", size_t(bytes) }); });
	}
	extern "C" FUNKE_PACKAGE_API int Funke_UI_FileDragTarget(uint64_t id, Key* key) noexcept {
		return WithTree(id, [&](Document& tree) {
			if (!key) return false;
			*key = tree.FileDragTarget();
			return true;
		});
	}
	// The latest drop's newline-separated paths: their byte count, copied when they fit.
	extern "C" FUNKE_PACKAGE_API int Funke_UI_DroppedFiles(uint64_t id, char* dst, int capacity) noexcept {
		return WithTree(id, [&](Document& tree) {
			const auto text = tree.DroppedFiles();
			if (dst && !text.empty() && capacity >= 0 && size_t(capacity) >= text.size()) std::memcpy(dst, text.data(), text.size());
			return int(text.size());
		});
	}
	// 1 when the device is set to dark, 0 for light, -1 when it does not say.
	extern "C" FUNKE_PACKAGE_API int Funke_UI_SystemTheme() noexcept {
		try {
			const auto dark = Funke::Platform::IsSystemDarkTheme();
			return dark ? (*dark ? 1 : 0) : -1;
		} catch (...) { return -1; }
	}
	extern "C" FUNKE_PACKAGE_API int Funke_UI_ClaimPointer(uint64_t id, Key key) noexcept {
		return WithTree(id, [&](Document& tree) { return tree.ClaimPointer(key); });
	}
	extern "C" FUNKE_PACKAGE_API int Funke_UI_Perform(uint64_t id, Key key, Action action) noexcept {
		return WithTree(id, [&](Document& tree) { return tree.Perform(key, action); });
	}
	struct SemanticRecord {
		Key Id, Parent;
		Rect Bounds;
		Role Type;
		uint32_t State, Actions;
		float Value;
		int Offset, NameLength, TextLength;
	};
	extern "C" FUNKE_PACKAGE_API int Funke_UI_Semantics(uint64_t id, SemanticRecord* records, int capacity,
		char* utf8, int bytes, int* required, int stride) noexcept {
		if (!required || stride != sizeof(SemanticRecord) || capacity < 0 || bytes < 0) return -1;
		return WithTree(id, [&](Document& tree) {
			auto nodes = tree.Semantics();
			int length = 0;
			for (const auto& n : nodes) {
				if (n.Name.size() + n.Text.size() > size_t(INT32_MAX - length)) return -1;
				length += int(n.Name.size() + n.Text.size());
			}
			*required = length;
			const int count = int(nodes.size());
			if (count > capacity || length > bytes) return count;
			if ((count && !records) || (length && !utf8)) return -1;
			int offset = 0;
			for (const auto& n : nodes) {
				*records++ = { n.Id, n.Parent, n.Bounds, n.Type, n.State, n.Actions, n.Value,
					offset, int(n.Name.size()), int(n.Text.size()) };
				for (auto value : { n.Name, n.Text }) {
					if (!value.empty()) std::memcpy(utf8 + offset, value.data(), value.size());
					offset += int(value.size());
				}
			}
			return count;
		});
	}
	struct DrawRecord {
		Rect Bounds, Clip;
		uint64_t Texture, Material;
		uint32_t Color;
		float FontSize;
		int TextOffset, TextLength;
		uint32_t Flags;
		float Radius, Ring;
		uint32_t ColorEnd;
		float Angle, Blur, Slice;
		ImageFit Fit;
		uint64_t Font;
		uint32_t Style, Right;
		Rect Mask;
		float MaskRadius, Rotation;
		uint32_t Rtl;
		Rect View;
		uint32_t Stroke;
		float StrokeWidth, Dash, DashOffset, Backdrop, Refraction, Opacity;
		uint32_t Blend;
		float InsetX, InsetY;
		int StopsOffset, StopsLength;
		float Corners[4];
		uint32_t StrokeEnd;
		float FilterBlur;
		float ColorMatrix[20];
		uint64_t Owner;
	};

	// Copy the entire list in one call. Text views never escape into managed storage.
	extern "C" FUNKE_PACKAGE_API int Funke_UI_Paint(uint64_t id, DrawRecord* records, int capacity,
		char* utf8, int bytes, int* required, int stride) noexcept {
		if (!required || stride != sizeof(DrawRecord) || capacity < 0 || bytes < 0) return -1;
		return WithTree(id, [&](Document& tree) {
			auto draws = tree.Paint();
			int length = 0;
			for (const auto& draw : draws) {
				if (draw.Text.size() + draw.Stops.size() > size_t(INT32_MAX - length)) return -1;
				length += int(draw.Text.size() + draw.Stops.size());
			}
			*required = length;
			if (draws.size() > INT32_MAX) return -1;
			const int count = int(draws.size());
			if (count > capacity || length > bytes) return count;
			if ((count && !records) || (length && !utf8)) return -1;
			int offset = 0;
			for (Draw draw : draws) {
				// Stops are text and keep their own alpha; the record's colors carry the opacity.
				draw.ApplyFade();
				const uint32_t flags = uint32_t(draw.Rich) | (uint32_t(draw.Left) << 1) | (uint32_t(draw.Path) << 2)
					| (uint32_t(draw.Radial) << 3) | (uint32_t(draw.EvenOdd) << 4) | (uint32_t(draw.Merge) << 5) | (uint32_t(draw.Conic) << 6)
					| (uint32_t(draw.Inset) << 7) | (uint32_t(draw.Cornered) << 8) | (uint32_t(draw.Filter) << 9)
					| (uint32_t(!draw.MaskPath.empty() || draw.MaskTexture) << 10);
				const int stops = offset + int(draw.Text.size());
				*records++ = { draw.Bounds, draw.Clip, draw.Texture, draw.Material, draw.Color, draw.FontSize,
					offset, int(draw.Text.size()), flags, draw.Radius, draw.Ring,
					draw.ColorEnd, draw.Angle, draw.Blur, draw.Slice, draw.Fit, draw.Font, draw.Style, uint32_t(draw.Right),
					draw.Mask, draw.MaskRadius, draw.Rotation, uint32_t(draw.Rtl), draw.View, draw.Stroke, draw.StrokeWidth,
					draw.Dash, draw.DashOffset, draw.Backdrop, draw.Refraction, draw.Opacity, draw.Blend, draw.InsetX, draw.InsetY,
					stops, int(draw.Stops.size()), { draw.Corners[0], draw.Corners[1], draw.Corners[2], draw.Corners[3] },
					draw.StrokeEnd, draw.FilterBlur, {}, draw.Owner };
				std::memcpy(records[-1].ColorMatrix, draw.ColorMatrix, sizeof(draw.ColorMatrix));
				if (!draw.Text.empty()) std::memcpy(utf8 + offset, draw.Text.data(), draw.Text.size());
				if (!draw.Stops.empty()) std::memcpy(utf8 + stops, draw.Stops.data(), draw.Stops.size());
				offset += int(draw.Text.size() + draw.Stops.size());
			}
			return count;
		});
	}

	extern "C" FUNKE_PACKAGE_API int Funke_UI_SetMeasure(uint64_t id, WidthCallback width, StepCallback step, uint64_t revision) noexcept {
		return WithTree(id, [&](Document& tree) {
			auto& b = s_Bindings.at(id);
			if (!b.Detached) return false;
			b.Callbacks = { width || step ? id : 0, width, step };
			tree.SetMeasure(width ? MeasureLabel<false> : nullptr, revision,
				width ? MeasureLabel<true> : nullptr, step ? StepLabel : nullptr);
			return true;
		});
	}

	extern "C" FUNKE_PACKAGE_API int Funke_UI_MeasureText(uint64_t id, const char* utf8, int bytes, float size, uint64_t font, float* width) noexcept {
		if (bytes < 0 || (bytes && !utf8) || !width || !(size > 0) || !std::isfinite(size)) return 0;
		return WithTree(id, [&](Document& tree) {
			*width = tree.MeasureText({ utf8, size_t(bytes) }, size, font);
			return true;
		});
	}

	extern "C" FUNKE_PACKAGE_API int Funke_UI_PreviewV3(uint64_t id, float width, float height, float dt,
		float x, float y, float wheel, uint32_t flags, const Insets* safe, int stages) noexcept {
		if (stages != 1 && stages != 2 && stages != 7) return 0;
		if (!safe || !(safe->Left >= 0 && safe->Right >= 0 && safe->Top >= 0 && safe->Bottom >= 0)
			|| safe->Left + safe->Right > width || safe->Top + safe->Bottom > height) return 0;
		if (!(width > 0 && height > 0 && dt >= 0) || !std::isfinite(width + height + dt)
			|| !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(wheel)) return 0;
		return WithTree(id, [&](Document& tree) {
			auto it = s_Bindings.find(id);
			if (!it->second.Detached) return 0;
			if (stages & 1) tree.Layout(width, height, *safe);
			if (!(stages & 2)) return 1;
			auto bit = [&](int n) { return (flags & (1u << n)) != 0; };
			auto capture = tree.Update({ x, y, wheel, bit(0), bit(1), bit(2), bit(3), bit(4),
				bit(5), bit(6), bit(7), bit(8), !bit(9), bit(10), bit(11), bit(12) }, dt);
			if (stages & 4) tree.Paint();
			return 1 | (capture.Pointer ? 2 : 0) | (capture.Navigation ? 4 : 0);
		});
	}
}
