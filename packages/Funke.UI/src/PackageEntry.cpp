#define FUNKE_UI_BUILD
#include "FunkeUI.hpp"
#include "Bridge.hpp"
#include "Canvas.hpp"
#include "Core/Application.hpp"
#include "Core/Input.hpp"
#include "Core/KeyCode.hpp"
#include "Core/MouseButton.hpp"
#include "Components/Tags.hpp"
#include "Gui/InputFieldEditing.hpp"
#include "Scene/Scene.hpp"
#include "Scripting/ScriptEntityReference.hpp"
#include "Systems/UILayoutSystem.hpp"
#include "Core/Window.hpp"
#include "Graphics/Instance44.hpp"
#include "Graphics/Text/FontManager.hpp"
#include "Graphics/Text/TextRenderer.hpp"
#include "Graphics/TextureManager.hpp"
#include "Gui/ScreenOverlay.hpp"
#include "Packages/PackageApi.hpp"
#include "Scene/SceneExtensions.hpp"
#include <algorithm>
#include <list>
#include <limits>
#include <unordered_map>

namespace Funke::UI {
	namespace {
		template<bool Rich>
		float MeasureLabel(std::string_view text, float size) {
			auto* font = FontManager::GetFont(FontManager::GetDefaultFont());
			if (!font || !font->IsLoaded() || !font->GetPixelSize()) return size * .6f * text.size();
			return TextRenderer::MeasureNaturalSize(*font, text, 0, 0, Rich, size).x * size / font->GetPixelSize();
		}
		Color Unpack(uint32_t c) {
			return { (c >> 24) / 255.f, ((c >> 16) & 255) / 255.f, ((c >> 8) & 255) / 255.f, (c & 255) / 255.f };
		}
		struct CachedTexture {
			TextureHandle Handle;
			bool Visible = false;
		};
		int CaretBoundary(std::string_view text, int pos, bool forward) {
			return forward ? InputFieldEditing::NextCaretStop(text, pos) : InputFieldEditing::PrevCaretStop(text, pos);
		}

		struct Host final : ScreenOverlay {
			Scene& Owner;
			EntityHandle Entity;
			float Width, Height;
			uint64_t Revision = 0;
			static constexpr int64_t k_None = std::numeric_limits<int64_t>::min();
			int64_t MouseFinger = k_None;
			std::vector<int64_t> Captured;
			Document Tree;
			Host(Scene& scene, EntityHandle root, EntityHandle entity, float width, float height)
				: Owner(scene), Entity(entity), Width(width), Height(height) { WorldRoot = root; }

			bool Refresh() {
				const auto& registry = Owner.GetRegistry();
				if (WorldRoot != entt::null && (!registry.valid(WorldRoot) || registry.all_of<DisabledTag>(WorldRoot)
					|| WorldUI::FindRoot(registry, WorldRoot) != WorldRoot)) return false;
				if (Entity == entt::null) return true;
				if (!registry.valid(Entity) || registry.all_of<DisabledTag>(Entity)) return false;
				const auto* canvas = registry.try_get<Canvas>(Entity);
				if (!canvas) return false;
				if (canvas->Revision != Revision) {
					if (!canvas->Apply(Tree)) return false;
					Revision = canvas->Revision;
					Width = canvas->Width;
					Height = canvas->Height;
				}
				return true;
			}
			std::unordered_map<uint64_t, CachedTexture> Textures;

			Font* Prepare(float width, float height) {
				const auto handle = FontManager::GetDefaultFont();
				auto* font = FontManager::GetFont(handle);
				const bool ready = font && font->IsLoaded() && font->GetPixelSize() > 0;
				const auto revision = FontManager::GetFallbackRevision() * 0x9e3779b97f4a7c15ull
					^ (uint64_t(handle.generation) << 16) ^ handle.index;
				Tree.SetMeasure(ready ? MeasureLabel<false> : nullptr, revision,
					ready ? MeasureLabel<true> : nullptr, CaretBoundary);
				if (WorldRoot != entt::null) {
					Tree.Layout(Width, Height);
					return ready ? font : nullptr;
				}
				const auto safe = Window::GetSafeAreaInsets();
				Tree.Layout(width, height, { safe.Left, safe.Top, safe.Right, safe.Bottom });
				return ready ? font : nullptr;
			}

			EntityHandle DesignOwner() const override { return Entity; }
			bool DesignSize(float& width, float& height) override {
				if (Entity == entt::null || !Refresh()) return false;
				Prepare(width, height);
				if (WorldRoot != entt::null) { width = Width; height = Height; }
				return true;
			}
			bool DesignItem(float x, float y, OverlayItem& item) override {
				if (!item.Id) item.Id = Tree.HitTest(x, y);
				Rect b;
				if (!Tree.GetBounds(item.Id, b)) return false;
				item = { item.Id, b.X, b.Y, b.Width, b.Height };
				return true;
			}
			bool CapturesTouch(int64_t id) const override {
				return std::find(Captured.begin(), Captured.end(), id) != Captured.end();
			}
			bool Local(const ScreenInput& input, float& x, float& y) {
				if (WorldRoot == entt::null) return true;
				if (x < 0 || y < 0 || !Project(Owner, WorldRoot, input.Width, input.Height, x, y)) {
					x = y = -1;
					return false;
				}
				x += Width * .5f;
				y += Height * .5f;
				return true;
			}
			void ReleaseMissingContacts(int count) {
				// Focus loss can clear the platform's touch list without an Ended phase.
				for (auto id : Captured) {
					Funke::Touch touch;
					bool present = false;
					for (int i = 0; i < count; ++i) {
						if (Funke::Input::GetTouch(i, touch) && touch.Id == id) { present = true; break; }
					}
					if (!present) Tree.Touch(id, Contact::Cancel, 0, 0);
				}
				Captured.clear();
			}
			void Contacts(const ScreenInput& input) {
				const int count = Funke::Input::GetTouchCount();
				ReleaseMissingContacts(count);
				bool primary = false;
				for (int i = 0; i < count; ++i) {
					Funke::Touch t;
					if (!Funke::Input::GetTouch(i, t)) continue;
					if (MouseFinger == k_None && t.Phase == TouchPhase::Began) MouseFinger = t.Id;
					if (MouseFinger == t.Id) { primary = t.Phase != TouchPhase::Ended; continue; }
					bool blocked = false;
					for (auto* front : All(Owner)) {
						if (front == this) break;
						if (front->CapturesTouch(t.Id)) { blocked = true; break; }
					}
					float x = t.Position.x, y = t.Position.y;
					const bool enabled = !blocked && input.Enabled && Local(input, x, y);
					const Contact phase = !enabled ? Contact::Cancel : t.Phase == TouchPhase::Began ? Contact::Begin
						: t.Phase == TouchPhase::Ended ? Contact::End : Contact::Move;
					if (Tree.Touch(t.Id, phase, x, y)) Captured.push_back(t.Id);
				}
				if (!primary) MouseFinger = k_None;
			}
			void Keyboard(bool shift) {
				using K = KeyCode;
				using I = Funke::Input;
				const bool shortcut = I::GetKey(K::LeftControl) || I::GetKey(K::RightControl)
					|| I::GetKey(K::LeftSuper) || I::GetKey(K::RightSuper);
				if (I::GetKeyDown(K::Home)) Tree.Edit(shortcut ? EditAction::DocumentStart : EditAction::Home, {}, shift);
				if (I::GetKeyDown(K::End)) Tree.Edit(shortcut ? EditAction::DocumentEnd : EditAction::End, {}, shift);
				if (I::GetKeyDown(K::Backspace)) Tree.Edit(EditAction::Backspace);
				if (I::GetKeyDown(K::Delete)) Tree.Edit(EditAction::Delete);
				if (shortcut) {
					if (I::GetKeyDown(K::A)) Tree.Edit(EditAction::SelectAll);
					auto* window = Application::GetWindow();
					if (!window) return;
					if ((I::GetKeyDown(K::C) || I::GetKeyDown(K::X)) && !Tree.Selection().empty()) {
						window->SetClipboardString(std::string(Tree.Selection()));
						if (I::GetKeyDown(K::X)) Tree.Edit(EditAction::Delete);
					}
					if (I::GetKeyDown(K::V)) Tree.Edit(EditAction::Insert, window->GetClipboardString());
				} else if (auto text = I::GetTypedTextUtf8(); !text.empty()) Tree.Edit(EditAction::Insert, text);
			}
			void Update(const ScreenInput& input) override {
				// Keep directional input on the focused canvas, even when a HUD is in front.
				bool navigate = true;
				if (input.Next || input.Previous || input.Left || input.Right) {
					for (auto* layer : All(Owner)) {
						if (!layer->NavigationCaptured) continue;
						navigate = layer == this;
						break;
					}
				}
				PointerCaptured = NavigationCaptured = false;
				if (!Refresh()) {
					ReleaseMissingContacts(0);
					MouseFinger = k_None;
					return;
				}
				Prepare(input.Width, input.Height);
				using I = Funke::Input;
				const bool shift = I::GetKey(KeyCode::LeftShift) || I::GetKey(KeyCode::RightShift);
				float x = input.X, y = input.Y;
				Local(input, x, y);
				const bool space = Tree.FocusedField() && I::GetKeyDown(KeyCode::Space);
				const bool multi = Tree.IsMultiline() && input.Enabled;
				const bool vertical = multi && (I::GetKeyDown(KeyCode::Up) || I::GetKeyDown(KeyCode::Bottom));
				const bool enter = multi && input.Activate && (I::GetKeyDown(KeyCode::Enter) || I::GetKeyDown(KeyCode::KpEnter));
				const bool submit = I::GetKey(KeyCode::LeftControl) || I::GetKey(KeyCode::RightControl)
					|| I::GetKey(KeyCode::LeftSuper) || I::GetKey(KeyCode::RightSuper);
				const bool lostPress = !input.Down && input.Enabled && I::GetMouseDown(MouseButton::Left);
				const Capture result = Tree.Update({ x, y, input.Wheel, input.Down || lostPress, input.Held,
					input.Up, input.Next && navigate && !vertical, input.Previous && navigate && !vertical, input.Left && navigate,
					input.Right && navigate, input.Activate && !space && (!enter || submit),
					input.Cancel, input.Enabled, shift }, input.Seconds);
				PointerCaptured = result.Pointer;
				NavigationCaptured = result.Navigation;
				Contacts(input);
				if (input.Enabled && Tree.FocusedField()) {
					if (vertical) Tree.Edit(I::GetKeyDown(KeyCode::Up) ? EditAction::Up : EditAction::Down, {}, shift);
					if (enter && !submit) Tree.Edit(EditAction::NewLine);
					Keyboard(shift);
				}
			}

			void Paint(float width, float height, std::vector<Instance44>& images,
				std::vector<TextDrawCmd>& labels) override {
				if (!Refresh()) return;
				auto* font = Prepare(width, height);
				if (WorldRoot != entt::null) { width = Width; height = Height; }
				const float halfW = width * .5f, halfH = height * .5f;
				uint32_t order = 0x80000000u;
				for (auto& [id, texture] : Textures) texture.Visible = false;
				for (const auto& draw : Tree.Paint()) {
					const auto& b = draw.Bounds;
					if (!(draw.Color & 255) || b.Width <= 0 || b.Height <= 0) continue;
					const Vec2 center{ b.X + b.Width * .5f - halfW, halfH - b.Y - b.Height * .5f };
					auto finish = [&](auto& cmd) {
						cmd.SortingLayer = 255;
						cmd.SortingOrder = 32767;
						cmd.DrawIndex = order++;
						const auto& clip = draw.Clip;
						cmd.HasClip = !draw.Text.empty() || b.X < clip.X || b.Y < clip.Y
							|| b.X + b.Width > clip.X + clip.Width || b.Y + b.Height > clip.Y + clip.Height;
						cmd.ClipMin = { clip.X - halfW, halfH - clip.Y - clip.Height };
						cmd.ClipMax = { clip.X + clip.Width - halfW, halfH - clip.Y };
					};
					if (!draw.Text.empty()) {
						if (!font) continue;
						auto& cmd = labels.emplace_back();
						cmd.FontPtr = font;
						cmd.FontSize = draw.FontSize;
						cmd.Text = draw.Text;
						cmd.RichText = draw.Rich;
						cmd.X = draw.Left ? b.X - halfW : center.x;
						cmd.Y = center.y - draw.FontSize * .35f;
						cmd.Scale = draw.FontSize / font->GetPixelSize();
						cmd.Tint = Unpack(draw.Color);
						cmd.Align = draw.Left ? TextAlignment::Left : TextAlignment::Center;
						cmd.VAlign = TextVerticalAlignment::Middle;
						finish(cmd);
					} else {
						TextureHandle texture{};
						if (draw.Texture) {
							auto& cached = Textures[draw.Texture];
							if (!cached.Handle.IsValid() || !TextureManager::GetTexture(cached.Handle))
								cached.Handle = TextureManager::LoadTextureByUUID(draw.Texture);
							cached.Visible = true;
							texture = cached.Handle;
							if (!texture.IsValid()) continue;
						}
						auto& cmd = images.emplace_back(center, Vec2{ b.Width, b.Height }, 0.f,
							Unpack(draw.Color), texture, 0, 0);
						cmd.Material = draw.Material;
						finish(cmd);
					}
				}
				std::erase_if(Textures, [](const auto& pair) { return !pair.second.Visible; });
			}
		};
		std::list<Host> s_Hosts;
		uint32_t s_Provider = 0;
		Document* Attach(Scene& scene, EntityHandle root, EntityHandle entity, float width, float height) {
			auto& host = s_Hosts.emplace_back(scene, root, entity, width, height);
			if (!ScreenOverlay::Attach(scene, host)) {
				s_Hosts.pop_back();
				return nullptr;
			}
			return &host.Tree;
		}
		void Remove(Host& host) {
			ScreenOverlay::Detach(host.Owner, host);
			ForgetBinding(host.Tree);
		}
		void Removed(Scene& scene, entt::registry&, EntityHandle entity) {
			s_Hosts.remove_if([&](Host& host) {
				if (&host.Owner != &scene || host.Entity != entity) return false;
				Remove(host);
				return true;
			});
		}
		void Added(Scene& scene, entt::registry&, EntityHandle entity) {
			RefreshCanvas(scene, entity);
		}
		void Connect(Scene& scene) {
			BeginCanvasSession(scene);
			auto& r = scene.GetRegistry();
			r.on_construct<Canvas>().connect<&Added>(scene);
			r.on_destroy<Canvas>().connect<&Removed>(scene);
		}
		void Restore(Scene& scene) {
			for (auto entity : scene.GetRegistry().view<Canvas>()) RefreshCanvas(scene, entity);
		}
		void Disconnect(Scene& scene) {
			EndCanvasSession(scene);
			auto& r = scene.GetRegistry();
			r.on_construct<Canvas>().disconnect<&Added>(scene);
			r.on_destroy<Canvas>().disconnect<&Removed>(scene);
			Unmount(scene);
		}
	}

	void RefreshCanvas(Scene& scene, EntityHandle owner) {
		const auto root = WorldUI::FindRoot(scene.GetRegistry(), owner);
		for (auto& host : s_Hosts) {
			if (&host.Owner != &scene || host.Entity != owner) continue;
			if (host.WorldRoot == root) { host.Revision = 0; host.Refresh(); return; }
			Removed(scene, scene.GetRegistry(), owner);
			break;
		}
		Attach(scene, root, owner, 0, 0);
	}

	Document* Authored(Scene& scene, uint64_t entityId) {
		EntityHandle entity;
		if (!entityId || !scene.TryResolveEntityRef(entityId, entity)) return nullptr;
		for (auto& host : s_Hosts)
			if (&host.Owner == &scene && host.Entity == entity && host.Refresh()) return &host.Tree;
		return nullptr;
	}
	Document* Mount(Scene& scene) {
		return Attach(scene, entt::null, entt::null, 0, 0);
	}
	Document* MountWorld(Scene& scene, uint64_t entityId, float width, float height) {
		Scene* source = nullptr;
		EntityHandle root;
		if (!(width > 0 && width <= 1e7f && height > 0 && height <= 1e7f)
			|| !ResolveEntityReference(entityId, source, root) || source != &scene
			|| WorldUI::FindRoot(scene.GetRegistry(), root) != root) return nullptr;
		return Attach(scene, root, entt::null, width, height);
	}
	void Unmount(Document& tree) {
		s_Hosts.remove_if([&](Host& host) {
			if (&host.Tree != &tree || host.Entity != entt::null) return false;
			Remove(host);
			return true;
		});
	}
	void Unmount(Scene& scene) {
		s_Hosts.remove_if([&](Host& host) {
			if (&host.Owner != &scene) return false;
			Remove(host);
			return true;
		});
	}
	bool RestoreAuthored(Scene& scene) {
		auto& registry = scene.GetRegistry();
		bool complete = true;
		for (auto owner : registry.view<Canvas>()) {
			if (std::any_of(s_Hosts.begin(), s_Hosts.end(), [&](const Host& host) {
				return &host.Owner == &scene && host.Entity == owner;
			})) continue;
			if (!Attach(scene, WorldUI::FindRoot(registry, owner), owner, 0, 0)) complete = false;
		}
		return complete;
	}
}

extern "C" FUNKE_PACKAGE_API int FunkePackage_OnLoad() {
	using namespace Funke;
	UI::RegisterCanvas();
	SceneExtensions::Register({ "Funke.UI", UI::Connect, UI::Restore, UI::Disconnect });
	UI::s_Provider = TextureManager::AddReferenceProvider([](const TextureManager::ReferenceEmitter& emit) {
		for (const auto& host : UI::s_Hosts)
			for (const auto& [id, entry] : host.Textures)
				if (entry.Handle.IsValid()) emit(entry.Handle);
	});
	return 0;
}

extern "C" FUNKE_PACKAGE_API void FunkePackage_OnUnload() {
	using namespace Funke;
	TextureManager::RemoveReferenceProvider(UI::s_Provider);
	SceneExtensions::Unregister("Funke.UI");
	while (!UI::s_Hosts.empty()) UI::Unmount(UI::s_Hosts.front().Owner);
	UI::ClearBindings();
}
