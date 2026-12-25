#define FUNKE_UI_BUILD
#include "Canvas.hpp"
#include "WidgetAuthoring.hpp"
#include "Gui/ScreenOverlay.hpp"
#include "Scene/SceneExtensions.hpp"
#include "Scene/Scene.hpp"
#include "Systems/UILayoutSystem.hpp"
#include <algorithm>
#include <atomic>
#include <optional>
#include <mutex>
#include <unordered_map>
#include "Packages/PackageRegistration.hpp"
#include "Serialization/Json.hpp"
#include <cmath>

namespace Funke::UI {
	uint64_t NextCanvasRevision() {
		static std::atomic_uint64_t revision{ 1 };
		return revision.fetch_add(1, std::memory_order_relaxed);
	}

	bool Canvas::Apply(Document& doc) const {
		WidgetTree builder;
		for (const auto& item : Items) builder.Add(item.Spec, item.Text, item.AccessibleName, item.Hint);
		return builder.Submit(doc) && doc.SetTheme(Palette);
	}

	namespace {
		using Json::Value;
		struct Field { const char* Name; float Widget::* Member; };
		constexpr Field k_Fields[] = {
			{ "Width", &Widget::Width }, { "Height", &Widget::Height }, { "X", &Widget::X }, { "Y", &Widget::Y },
			{ "AlignX", &Widget::AlignX }, { "AlignY", &Widget::AlignY }, { "Padding", &Widget::Padding },
			{ "Gap", &Widget::Gap }, { "Weight", &Widget::Weight }, { "Value", &Widget::Value },
			{ "FontSize", &Widget::FontSize }, { "Duration", &Widget::Duration }, { "RowHeight", &Widget::RowHeight },
			{ "Radius", &Widget::Radius }, { "BorderWidth", &Widget::BorderWidth },
			{ "GradientAngle", &Widget::GradientAngle }, { "ShadowBlur", &Widget::ShadowBlur },
			{ "ShadowX", &Widget::ShadowX }, { "ShadowY", &Widget::ShadowY }, { "Slice", &Widget::Slice },
			{ "MinWidth", &Widget::MinWidth }, { "MaxWidth", &Widget::MaxWidth }, { "MinHeight", &Widget::MinHeight },
			{ "MaxHeight", &Widget::MaxHeight }, { "Aspect", &Widget::Aspect },
			{ "WidthPercent", &Widget::WidthPercent }, { "HeightPercent", &Widget::HeightPercent },
			{ "CaretBlink", &Widget::CaretBlink }, { "BackdropBlur", &Widget::BackdropBlur }, { "Refraction", &Widget::Refraction },
			{ "RadiusTopLeft", &Widget::RadiusTopLeft }, { "RadiusTopRight", &Widget::RadiusTopRight },
			{ "RadiusBottomRight", &Widget::RadiusBottomRight }, { "RadiusBottomLeft", &Widget::RadiusBottomLeft },
			{ "BorderDash", &Widget::BorderDash }, { "FilterBlur", &Widget::FilterBlur }, { "Grayscale", &Widget::Grayscale },
			{ "Sepia", &Widget::Sepia }, { "Invert", &Widget::Invert }, { "Brightness", &Widget::Brightness },
			{ "Contrast", &Widget::Contrast }, { "Saturation", &Widget::Saturation }, { "HueRotate", &Widget::HueRotate },
			{ "BorderSweep", &Widget::BorderSweep }, { "TextOutline", &Widget::TextOutline }
		};
		struct ColorField { const char* Name; uint32_t Theme::* Member; };
		constexpr ColorField k_Colors[] = {
			{ "surface", &Theme::Surface }, { "foreground", &Theme::Foreground }, { "accent", &Theme::Accent },
			{ "hover", &Theme::Hover }, { "pressed", &Theme::Pressed }, { "focus", &Theme::Focus },
			{ "border", &Theme::Border }, { "scrim", &Theme::Scrim }, { "link", &Theme::Link },
			{ "scrollbar", &Theme::Scrollbar }, { "scrollbarHover", &Theme::ScrollbarHover }
		};
		constexpr std::string_view k_ScaleModes[] = { "Project", "Display", "Fixed" };
		Value Serialize(const Canvas& canvas) {
			Value out = Value::MakeObject();
			out.AddMember("width", Value(double(canvas.Width)));
			out.AddMember("height", Value(double(canvas.Height)));
			Value theme = Value::MakeObject();
			for (const auto& color : k_Colors)
				theme.AddMember(color.Name, Value(uint64_t(canvas.Palette.*color.Member)));
			theme.AddMember("fontSize", Value(double(canvas.Palette.FontSize)));
			theme.AddMember("radius", Value(double(canvas.Palette.Radius)));
			theme.AddMember("borderWidth", Value(double(canvas.Palette.BorderWidth)));
			theme.AddMember("transition", Value(double(canvas.Palette.Transition)));
			theme.AddMember("scrollbarWidth", Value(double(canvas.Palette.ScrollbarWidth)));
			out.AddMember("theme", std::move(theme));
			Value scaling = Value::MakeObject();
			scaling.AddMember("mode", Value(std::string(k_ScaleModes[uint32_t(canvas.Scale.Mode)])));
			scaling.AddMember("factor", Value(double(canvas.Scale.Factor)));
			out.AddMember("scaling", std::move(scaling));
			Value list = Value::MakeArray();
			for (const auto& item : canvas.Items) {
				const auto& w = item.Spec;
				Value row = Value::MakeObject();
				row.AddMember("id", Value(w.Id));
				row.AddMember("parent", Value(w.Parent));
				row.AddMember("kind", Value(int(w.Type)));
				row.AddMember("options", Value(uint64_t(w.Options)));
				row.AddMember("texture", Value(w.Texture));
				row.AddMember("material", Value(w.Material));
				row.AddMember("background", Value(uint64_t(w.Background)));
				row.AddMember("foreground", Value(uint64_t(w.Foreground)));
				row.AddMember("accent", Value(uint64_t(w.Accent)));
				row.AddMember("text", Value(item.Text));
				row.AddMember("accessibleName", Value(item.AccessibleName));
				row.AddMember("hint", Value(item.Hint));
				row.AddMember("backgroundEnd", Value(uint64_t(w.BackgroundEnd)));
				row.AddMember("shadowColor", Value(uint64_t(w.ShadowColor)));
				row.AddMember("font", Value(w.Font));
				row.AddMember("fit", Value(uint64_t(w.Fit)));
				row.AddMember("align", Value(uint64_t(w.Align)));
				row.AddMember("overflow", Value(uint64_t(w.Overflow)));
				row.AddMember("style", Value(uint64_t(w.Style)));
				row.AddMember("input", Value(uint64_t(w.Input)));
				row.AddMember("maxLength", Value(uint64_t(w.MaxLength)));
				row.AddMember("zIndex", Value(double(w.ZIndex)));
				row.AddMember("columns", Value(uint64_t(w.Columns)));
				row.AddMember("dragGroup", Value(uint64_t(w.DragGroup)));
				row.AddMember("borderColor", Value(uint64_t(w.BorderColor)));
				row.AddMember("caretColor", Value(uint64_t(w.CaretColor)));
				row.AddMember("borderColorEnd", Value(uint64_t(w.BorderColorEnd)));
				row.AddMember("foregroundEnd", Value(uint64_t(w.ForegroundEnd)));
				row.AddMember("textOutlineColor", Value(uint64_t(w.TextOutlineColor)));
				for (const auto& f : k_Fields) row.AddMember(f.Name, Value(double(w.*f.Member)));
				list.Append(std::move(row));
			}
			out.AddMember("widgets", std::move(list));
			return out;
		}

		void Deserialize(Canvas& canvas, const Value& value) {
			Canvas next;
			if (auto* width = value.FindMember("width")) next.Width = float(width->AsDoubleOr(480));
			if (auto* height = value.FindMember("height")) next.Height = float(height->AsDoubleOr(270));
			if (!(next.Width > 0 && next.Width <= 1e7f && next.Height > 0 && next.Height <= 1e7f)) return;
			if (auto* theme = value.FindMember("theme")) {
				for (const auto& color : k_Colors)
					if (auto* v = theme->FindMember(color.Name)) next.Palette.*color.Member = uint32_t(v->AsUInt64Or(next.Palette.*color.Member));
				if (auto* v = theme->FindMember("fontSize")) next.Palette.FontSize = float(v->AsDoubleOr(18));
				if (auto* v = theme->FindMember("radius")) next.Palette.Radius = float(v->AsDoubleOr(0));
				if (auto* v = theme->FindMember("borderWidth")) next.Palette.BorderWidth = float(v->AsDoubleOr(0));
				if (auto* v = theme->FindMember("transition")) next.Palette.Transition = float(v->AsDoubleOr(.22));
				if (auto* v = theme->FindMember("scrollbarWidth")) next.Palette.ScrollbarWidth = float(v->AsDoubleOr(6));
			}
			// Canvases saved before scaling existed were laid out in window pixels.
			next.Scale = { ScaleMode::Fixed, 1 };
			if (auto* scaling = value.FindMember("scaling")) {
				next.Scale = {};
				if (auto* mode = scaling->FindMember("mode")) {
					const std::string name = mode->AsStringOr();
					const auto it = std::find(std::begin(k_ScaleModes), std::end(k_ScaleModes), std::string_view(name));
					if (it == std::end(k_ScaleModes)) return;
					next.Scale.Mode = ScaleMode(it - std::begin(k_ScaleModes));
				}
				if (auto* factor = scaling->FindMember("factor")) next.Scale.Factor = float(factor->AsDoubleOr(1));
				if (!next.Scale.IsValid()) return;
			}
			const auto* list = value.FindMember("widgets");
			if (!list || !list->IsArray()) return;
			for (const auto& row : list->GetArray()) {
				if (!row.IsObject()) return;
				auto number = [&](const char* key) -> uint64_t {
					auto* v = row.FindMember(key);
					return v ? v->AsUInt64Or(0) : 0;
				};
				auto& item = next.Items.emplace_back();
				auto& w = item.Spec;
				w.Id = number("id");
				w.Parent = number("parent");
				w.Type = Kind(number("kind"));
				w.Options = uint32_t(number("options"));
				w.Texture = number("texture");
				w.Material = number("material");
				w.Background = uint32_t(number("background"));
				w.Foreground = uint32_t(number("foreground"));
				w.Accent = uint32_t(number("accent"));
				if (auto* text = row.FindMember("text")) item.Text = text->AsStringOr();
				if (auto* name = row.FindMember("accessibleName")) item.AccessibleName = name->AsStringOr();
				if (auto* hint = row.FindMember("hint")) item.Hint = hint->AsStringOr();
				w.BackgroundEnd = uint32_t(number("backgroundEnd"));
				w.ShadowColor = uint32_t(number("shadowColor"));
				w.Font = number("font");
				w.Fit = ImageFit(number("fit"));
				w.Align = TextAlign(number("align"));
				w.Overflow = TextOverflow(number("overflow"));
				w.Style = uint32_t(number("style"));
				w.Input = InputType(number("input"));
				w.MaxLength = uint32_t(number("maxLength"));
				if (auto* z = row.FindMember("zIndex")) w.ZIndex = int32_t(z->AsDoubleOr(0));
				if (row.FindMember("columns")) w.Columns = uint32_t(number("columns"));
				w.DragGroup = uint32_t(number("dragGroup"));
				w.BorderColor = uint32_t(number("borderColor"));
				w.CaretColor = uint32_t(number("caretColor"));
				w.BorderColorEnd = uint32_t(number("borderColorEnd"));
				w.ForegroundEnd = uint32_t(number("foregroundEnd"));
				w.TextOutlineColor = uint32_t(number("textOutlineColor"));
				for (const auto& f : k_Fields)
					if (auto* v = row.FindMember(f.Name)) w.*f.Member = float(v->AsDoubleOr(w.*f.Member));
			}
			Document check;
			if (!next.Apply(check)) return;
			canvas = std::move(next);
		}
	}

	namespace {
		std::mutex s_SessionMutex;
		std::unordered_map<Scene*, uint64_t> s_Sessions;

		uint64_t Session(Scene& scene) {
			std::lock_guard lock(s_SessionMutex);
			const auto it = s_Sessions.find(&scene);
			return it == s_Sessions.end() ? 0 : it->second;
		}

		struct Change {
			Scene& Target;
			EntityHandle Owner;
			std::optional<Canvas> Next;

			static void Swap(void* payload) {
				auto& change = *static_cast<Change*>(payload);
				auto& r = change.Target.GetRegistry();
				auto* current = r.try_get<Canvas>(change.Owner);
				if (!current) {
					r.emplace<Canvas>(change.Owner, std::move(*change.Next));
					change.Next.reset();
				} else if (!change.Next) {
					change.Next.emplace(std::move(*current));
					r.remove<Canvas>(change.Owner);
				} else {
					std::swap(*current, *change.Next);
				}
			}
		};
	}

	void BeginCanvasSession(Scene& scene) {
		std::lock_guard lock(s_SessionMutex);
		s_Sessions[&scene] = NextCanvasRevision();
	}
	void EndCanvasSession(Scene& scene) {
		std::lock_guard lock(s_SessionMutex);
		s_Sessions.erase(&scene);
	}
	Scene* EditingScene() {
		const auto& editor = SceneExtensions::Editor();
		EntityHandle owner = entt::null;
		uint64_t key = 0;
		return editor.Context ? editor.Context(editor.Host, owner, key) : nullptr;
	}
	bool GetEditorSelection(EditorSelection& selection) {
		const auto& editor = SceneExtensions::Editor();
		selection = {};
		EntityHandle owner = entt::null;
		Scene* scene = editor.Context ? editor.Context(editor.Host, owner, selection.WidgetId) : nullptr;
		if (!scene) return false;
		if (owner != entt::null) {
			selection.Owner = scene->GetEntityPersistentID(owner);
			if (selection.WidgetId) {
				const auto* canvas = scene->GetRegistry().try_get<Canvas>(owner);
				if (!canvas || std::none_of(canvas->Items.begin(), canvas->Items.end(),
					[&](const Item& item) { return item.Spec.Id == selection.WidgetId; })) selection.WidgetId = 0;
			}
		}
		selection.Dirty = scene->IsDirty();
		return true;
	}
	bool RunSceneAction(SceneAction action) {
		const auto& editor = SceneExtensions::Editor();
		auto* scene = EditingScene();
		if (!scene || !editor.Run || action > SceneAction::Save) return false;
		return editor.Run(editor.Host, *scene, SceneExtensions::EditorAction(action));
	}
	EditResult ReadCanvas(uint64_t owner, CanvasSettings& settings, WidgetTree& tree) {
		auto* scene = EditingScene();
		if (!scene) return EditResult::Unavailable;
		EntityHandle handle;
		if (!owner || !scene->TryResolveEntityRef(owner, handle)) return EditResult::Invalid;
		settings = { owner, Session(*scene), scene->GetContentGeneration(), 0 };
		if (!settings.Session) return EditResult::Unavailable;
		tree.Clear();
		if (auto* canvas = scene->GetRegistry().try_get<Canvas>(handle)) {
			settings.Revision = canvas->Revision;
			settings.Width = canvas->Width;
			settings.Height = canvas->Height;
			settings.Palette = canvas->Palette;
			settings.Scale = canvas->Scale;
			for (const auto& item : canvas->Items) tree.Add(item.Spec, item.Text, item.AccessibleName, item.Hint);
		}
		return EditResult::Applied;
	}
	EditResult CommitCanvas(CanvasSettings& settings, std::span<const Widget> widgets,
		std::string_view labels, const char* label, bool remove) {
		auto& editor = SceneExtensions::Editor();
		auto* scene = EditingScene();
		if (!scene || !editor.Apply) return EditResult::Unavailable;
		EntityHandle handle;
		if (!settings.Session || settings.Session != Session(*scene) || settings.Generation != scene->GetContentGeneration()
			|| !settings.Owner || !scene->TryResolveEntityRef(settings.Owner, handle)) return EditResult::Stale;
		auto* current = scene->GetRegistry().try_get<Canvas>(handle);
		if ((current ? current->Revision : 0) != settings.Revision) return EditResult::Stale;
		Change change{ *scene, handle, {} };
		uint64_t revision = 0;
		if (remove) {
			if (!current) return EditResult::Unchanged;
		} else {
			const auto root = WorldUI::FindRoot(scene->GetRegistry(), handle);
			// Screen canvases stack as layers; a world root holds one canvas.
			const auto* mounted = root != entt::null ? ScreenOverlay::Find(*scene, root) : nullptr;
			if (mounted && mounted->DesignOwner() != handle) return EditResult::Conflict;
			Document check;
			if (!(settings.Width > 0 && settings.Width <= 1e7f && settings.Height > 0 && settings.Height <= 1e7f)
				|| !settings.Scale.IsValid() || !check.SetTheme(settings.Palette) || !check.Submit(widgets, labels)
				|| !check.Duplicates().empty()) return EditResult::Invalid;
			auto& next = change.Next.emplace();
			next.Width = settings.Width;
			next.Height = settings.Height;
			next.Palette = settings.Palette;
			next.Scale = settings.Scale;
			next.Items.reserve(widgets.size());
			for (auto spec : widgets) {
				auto text = labels.substr(spec.TextOffset, spec.TextLength);
				auto name = labels.substr(spec.NameOffset, spec.NameLength);
				auto hint = labels.substr(spec.HintOffset, spec.HintLength);
				spec.NameOffset = spec.NameLength = 0;
				spec.TextOffset = spec.TextLength = 0;
				spec.HintOffset = spec.HintLength = 0;
				next.Items.push_back({ spec, std::string(text), std::string(name), std::string(hint) });
			}
			if (current && current->Width == next.Width && current->Height == next.Height
				&& current->Palette == next.Palette && current->Scale == next.Scale && current->Items == next.Items) return EditResult::Unchanged;
			revision = next.Revision;
		}
		if (!editor.Apply(editor.Host, *scene, handle, label && *label ? label : "Edit Widget Canvas", Change::Swap, &change))
			return EditResult::Failed;
		settings.Revision = revision;
		if (!remove) RefreshCanvas(*scene, handle);
		return EditResult::Applied;
	}

	void RegisterCanvas() {
		Package::RegisterSerializableComponent<Canvas>("Widget Canvas", "UI", "WidgetCanvas",
			nullptr, Serialize, Deserialize);
		ComponentRestoreContract contract;
		contract.Version = 1;
		contract.Validate = [](const Value& data, std::string& error) {
			Canvas check;
			const auto revision = check.Revision;
			Deserialize(check, data);
			if (check.Revision != revision) return true;
			error = "Invalid Widget Canvas snapshot";
			return false;
		};
		contract.OnRestored = [](Entity entity) {
			if (auto* scene = entity.GetScene()) RefreshCanvas(*scene, entity.GetHandle());
		};
		Package::SetRestoreContract<Canvas>(std::move(contract));
	}
}
