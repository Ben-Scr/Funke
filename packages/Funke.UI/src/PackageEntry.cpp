#define FUNKE_UI_BUILD
#include "FunkeUI.hpp"
#include "Bridge.hpp"
#include "Canvas.hpp"
#include "ScreenProjection.hpp"
#include "Core/Application.hpp"
#include "Core/Input.hpp"
#include "Core/Platform.hpp"
#include "Core/Platform/Accessibility.hpp"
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

#if defined(FNK_PLATFORM_WINDOWS)
		constexpr auto k_Adapter = ScreenReaderAdapter::WindowsMSAA;
#elif defined(FNK_PLATFORM_ANDROID)
		constexpr auto k_Adapter = ScreenReaderAdapter::Android;
#elif defined(FNK_PLATFORM_IOS)
		constexpr auto k_Adapter = ScreenReaderAdapter::VoiceOver;
#else
		constexpr auto k_Adapter = ScreenReaderAdapter::None;
#endif
		void DispatchReader(bool enabled);

		struct Host final : ScreenOverlay {
			Scene& Owner;
			EntityHandle Entity;
			float Width, Height;
			uint64_t Revision = 0;
			static constexpr int64_t k_None = std::numeric_limits<int64_t>::min();
			int64_t MouseFinger = k_None;
			Key KeyboardOwner = 0;
			ScreenReaderAdapter Adapter = ScreenReaderAdapter::None;
			bool Painted = false;
			uint64_t FocusCamera = 0;
			OverlayPresentation KeyboardView{};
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
			void EndKeyboard() {
				if (!KeyboardOwner) return;
#if defined(FNK_PLATFORM_IOS) || defined(FNK_PLATFORM_ANDROID)
				Platform::EndKeyboardField(this);
#endif
				if (auto* window = Application::GetWindow()) window->EndTextEditing(this);
				Tree.CancelComposition();
				KeyboardOwner = 0;
			}
			void SyncKeyboard(bool enabled) {
				auto* window = Application::GetWindow();
				if (!window) return;
				if (window->WasTextEditingDismissed(this)) Tree.SetFocus(0);
				const auto key = enabled && Tree.CanEdit() ? Tree.FocusedField() : 0;
				if (key != KeyboardOwner) EndKeyboard();
				if (!key) return;
				Rect b;
				if (!Tree.GetBounds(key, b)) return;
				if (WorldRoot != entt::null) {
					Platform::AccessibleShape shape;
					if (!KeyboardView.Layer || !ProjectWidget(KeyboardView, Width, Height, b, b, shape)) b = {};
#if !defined(FNK_PLATFORM_IOS)
					// Window::BeginTextEditing adds the viewport offset before converting to SDL units.
					else {
						const auto region = Window::GetUIRegion();
						const auto* viewport = Window::GetMainViewport();
						b.X -= region.IsActive() ? region.OffsetX : (viewport ? viewport->GetOffsetX() : 0);
						b.Y -= region.IsActive() ? region.OffsetY : (viewport ? viewport->GetOffsetY() : 0);
					}
#endif
				}
				KeyboardOwner = key;
#if defined(FNK_PLATFORM_IOS) || defined(FNK_PLATFORM_ANDROID)
				KeyboardState field;
				if (Tree.GetKeyboardState(field)) Platform::SyncKeyboardField(this, key, field.Text, field.Anchor, field.Caret,
					Tree.IsMultiline(), field.MarkStart, field.MarkEnd);
#endif
#if defined(FNK_PLATFORM_IOS)
				Platform::MoveKeyboardArea(int(b.X), int(b.Y), int(b.Width), int(b.Height));
#else
				Window::TextEditRequest request;
				request.Multiline = Tree.IsMultiline();
				request.Left = b.X;
				request.Top = b.Y;
				request.Width = b.Width;
				request.Height = b.Height;
				window->BeginTextEditing(request, this);
#endif
			}
			bool Compose() {
#if defined(FNK_PLATFORM_IOS) || defined(FNK_PLATFORM_ANDROID)
				KeyboardState field;
				if (!KeyboardOwner || Tree.FocusedField() != KeyboardOwner || !Tree.GetKeyboardState(field)) return false;
				if (auto edit = Platform::PollKeyboardField(this, KeyboardOwner, field.Text, field.Anchor, field.Caret,
					field.MarkStart, field.MarkEnd)) {
					if (Tree.ApplyKeyboardEdit({ edit->Text, edit->Anchor, edit->Caret, edit->MarkStart, edit->MarkEnd })) {
						if (edit->Submit) Tree.Edit(EditAction::Submit);
						if (edit->Dismiss) Tree.SetFocus(0);
					}
				}
				Composition marked;
				return Tree.GetComposition(marked);
#else
				auto* window = Application::GetWindow();
				if (!window || !Tree.CanEdit()) return false;
				std::string_view text;
				int start, length;
				Composition current;
				const bool active = Tree.GetComposition(current);
				const bool changed = window->GetTextComposition(text, start, length);
				if (!active && !changed) return false;
				const auto typed = Funke::Input::GetTypedTextUtf8();
				if (!typed.empty()) {
					if (active) Tree.CommitComposition(typed);
					else Tree.Edit(EditAction::Insert, typed);
				}
				if (changed) {
					// SDL reports character counts. Document ranges use UTF-8 bytes.
					auto advance = [&](size_t at, int count) {
						while (count-- > 0 && at < text.size()) {
							do { ++at; } while (at < text.size() && (text[at] & 0xc0) == 0x80);
						}
						return at;
					};
					const size_t pos = start < 0 ? text.size() : advance(0, start);
					Tree.SetComposition(text, int(pos), int(advance(pos, std::max(0, length)) - pos));
				}
				return true;
#endif
			}
			void Keyboard(bool shift) {
				using K = KeyCode;
				using I = Funke::Input;
				const bool shortcut = I::GetKey(K::LeftControl) || I::GetKey(K::RightControl)
					|| I::GetKey(K::LeftSuper) || I::GetKey(K::RightSuper);
				if (I::GetKeyDown(K::Home)) Tree.Edit(shortcut ? EditAction::DocumentStart : EditAction::Home, {}, shift);
				if (I::GetKeyDown(K::End)) Tree.Edit(shortcut ? EditAction::DocumentEnd : EditAction::End, {}, shift);
				if (I::GetKeyDown(K::Backspace)) Tree.Edit(shortcut ? EditAction::DeleteWordLeft : EditAction::Backspace);
				if (I::GetKeyDown(K::Delete)) Tree.Edit(shortcut ? EditAction::DeleteWordRight : EditAction::Delete);
				if (shortcut) {
					if (I::GetKeyDown(K::Z)) Tree.Edit(shift ? EditAction::Redo : EditAction::Undo);
					if (I::GetKeyDown(K::Y)) Tree.Edit(EditAction::Redo);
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
					EndKeyboard();
					ReleaseMissingContacts(0);
					MouseFinger = k_None;
					return;
				}
				Prepare(input.Width, input.Height);
				if (Adapter != ScreenReaderAdapter::None) DispatchReader(input.Enabled);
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
				const bool composing = input.Enabled && Compose();
				if (composing) navigate = false;
				const bool word = navigate && input.Enabled && submit && Tree.FocusedField() && (input.Left || input.Right);
				const Capture result = Tree.Update({ x, y, input.Wheel, input.Down || lostPress, input.Held,
					input.Up, input.Next && navigate && !vertical, input.Previous && navigate && !vertical, input.Left && navigate && !word,
					input.Right && navigate && !word, !composing && input.Activate && !space && (!enter || submit),
					input.Cancel && !composing, input.Enabled, shift }, input.Seconds);
				PointerCaptured = result.Pointer;
				NavigationCaptured = result.Navigation;
				Contacts(input);
#if !defined(FNK_PLATFORM_IOS)
				if (input.Enabled && !composing && Tree.FocusedField()) {
					if (word) Tree.Edit(input.Left ? EditAction::WordLeft : EditAction::WordRight, {}, shift);
					if (vertical) Tree.Edit(I::GetKeyDown(KeyCode::Up) ? EditAction::Up : EditAction::Down, {}, shift);
					if (enter && !submit) Tree.Edit(EditAction::NewLine);
					Keyboard(shift);
				}
#endif
				SyncKeyboard(input.Enabled);
			}

			void Paint(float width, float height, std::vector<Instance44>& images,
				std::vector<TextDrawCmd>& labels) override {
				if (!Refresh()) return;
				auto* font = Prepare(width, height);
				if (WorldRoot != entt::null) { width = Width; height = Height; }
				const float halfW = width * .5f, halfH = height * .5f;
				uint32_t order = 0x80000000u;
				for (auto& [id, texture] : Textures) texture.Visible = false;
				auto draws = Tree.Paint();
				Painted = true;
				for (const auto& draw : draws) {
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
		std::unordered_map<ScreenOverlay*, Host*> s_Layers;

		struct ReaderPass {
			Host* Layer = nullptr;
			uint64_t Revision = 0;
			OverlayPresentation View{};
			float Width = 0, Height = 0;
			std::vector<Platform::AccessibleItem> Items;
			std::vector<Key> Keys;
			std::unordered_map<Key, uint64_t> Ids;

			bool Update(Host& host, const OverlayPresentation& pass, uint64_t& next) {
				const auto stats = host.Tree.GetStats();
				const auto revision = stats.Paints + stats.Patches;
				if (Layer && Revision == revision && View.CanvasToClip == pass.CanvasToClip &&
					View.X == pass.X && View.Y == pass.Y && View.Width == pass.Width && View.Height == pass.Height &&
					Width == host.Width && Height == host.Height) return false;
				Layer = &host;
				View = pass;
				Revision = revision;
				Width = host.Width;
				Height = host.Height;
				const bool world = host.WorldRoot != entt::null;
				Items.clear();
				Keys.clear();
				for (const auto& n : host.Tree.Semantics()) {
					if (n.Name.empty() && n.Text.empty() && (n.Type == Role::Group || n.Type == Role::Image ||
						n.Type == Role::Grid || n.Type == Role::Label) && !(n.Actions & uint32_t(Action::Focus))) continue;
					Rect b = n.Bounds;
					Platform::AccessibleShape shape;
					if (world) {
						if ((n.State & IsOffscreen) || !ProjectWidget(pass, Width, Height, n.Bounds, b, shape)) continue;
					} else {
						b.X += pass.X;
						b.Y += pass.Y;
					}
					auto [it, added] = Ids.try_emplace(n.Id, next);
					if (added) ++next;
					Keys.push_back(n.Id);
					Items.push_back({ it->second, uint32_t(n.Type), n.State, n.Actions, b.X, b.Y,
						b.Width, b.Height, n.Value, std::string(n.Name), std::string(n.Text), shape });
					if (n.Type == Role::Slider || n.Type == Role::Progress)
						Items.back().Text = std::to_string(int(n.Value * 100 + .5f)) + "%";
				}
				// Retire disappeared keys so pending OS actions cannot reach replacement widgets.
				if (Ids.size() != Keys.size()) {
					Ids.clear();
					for (size_t i = 0; i < Keys.size(); ++i) Ids.emplace(Keys[i], Items[i].Id);
				}
				return true;
			}
		};

		// Native accessibility has a single window root, shared by every loaded scene.
		struct WindowReader {
			uint64_t Next = 1;
			std::vector<ReaderPass> Passes;
			std::vector<Platform::AccessibleItem> Snapshot;
			bool Attached = false;

			void Publish() {
				Snapshot.clear();
				for (const auto& pass : Passes)
					Snapshot.insert(Snapshot.end(), pass.Items.begin(), pass.Items.end());
				auto* window = Application::GetWindow();
				Attached = Platform::PublishAccessibility(this, window ? window->GetNativeWindow() : nullptr, Snapshot);
				for (auto& host : s_Hosts) host.Adapter = ScreenReaderAdapter::None;
				if (Attached) for (auto& pass : Passes)
					if (!pass.Items.empty()) pass.Layer->Adapter = k_Adapter;
			}

			void Present(std::span<const OverlayPresentation> presentations) {
				size_t count = 0;
				bool changed = false;
				for (auto& host : s_Hosts) host.KeyboardView.Layer = nullptr;
				for (const auto& view : presentations) {
					auto it = s_Layers.find(view.Layer);
					if (it == s_Layers.end()) continue;
					auto* host = it->second;
					if (!host->Painted) continue;
					if (host->WorldRoot != entt::null && (!host->KeyboardView.Layer || view.Camera == host->FocusCamera))
						host->KeyboardView = view;
					if (!host->Tree.ScreenReaderEnabled()) continue;
					auto first = Passes.begin() + count;
					auto found = std::find_if(first, Passes.end(), [&](const ReaderPass& p) {
						return p.Layer == host && p.View.Camera == view.Camera;
					});
					if (found == Passes.end()) {
						Passes.emplace_back();
						if (count + 1 < Passes.size()) std::swap(Passes[count], Passes.back());
					} else if (found != first) {
						std::iter_swap(first, found);
						changed = true;
					}
					changed |= Passes[count++].Update(*host, view, Next);
				}
				for (auto& host : s_Hosts) host.Painted = false;
				changed |= Passes.size() != count;
				Passes.resize(count);
				if (changed || (!Attached && !Snapshot.empty())) Publish();
			}

			void Forget(Host& host) {
				if (std::erase_if(Passes, [&](const auto& p) { return p.Layer == &host; })) Publish();
			}

			void Dispatch(bool enabled) {
				if (!Attached) return;
				Platform::AccessibleAction request;
				while (Platform::PollAccessibility(this, request)) {
					if (!enabled) continue;
					for (const auto& pass : Passes) {
						auto& host = *pass.Layer;
						auto item = std::find_if(pass.Items.begin(), pass.Items.end(), [&](const auto& n) { return n.Id == request.Id; });
						if (item == pass.Items.end()) continue;
						if (!host.Tree.ScreenReaderEnabled() || !host.Refresh()) break;
						const Key key = pass.Keys[item - pass.Items.begin()];
						const auto action = Action(request.Action);
						if (!host.Tree.Perform(key, action)) break;
						if (host.Tree.Focused() == key && (action == Action::Focus || action == Action::Activate ||
							action == Action::PickUp || action == Action::Drop)) {
							for (auto& other : s_Hosts) {
								if (&other == &host || (&other.Owner != &host.Owner && other.Adapter == ScreenReaderAdapter::None)) continue;
								other.Tree.SetFocus(0);
								other.NavigationCaptured = false;
								other.EndKeyboard();
							}
							host.FocusCamera = pass.View.Camera;
							host.KeyboardView = pass.View;
						}
						break;
					}
				}
			}
		};
		WindowReader s_Reader;
		void DispatchReader(bool enabled) { s_Reader.Dispatch(enabled); }
		void PresentReader(std::span<const OverlayPresentation> passes) { s_Reader.Present(passes); }

		uint32_t s_Provider = 0;
		Document* Attach(Scene& scene, EntityHandle root, EntityHandle entity, float width, float height) {
			auto& host = s_Hosts.emplace_back(scene, root, entity, width, height);
			if (!ScreenOverlay::Attach(scene, host)) {
				s_Hosts.pop_back();
				return nullptr;
			}
			s_Layers.emplace(&host, &host);
			return &host.Tree;
		}
		void Remove(Host& host) {
			s_Layers.erase(&host);
			s_Reader.Forget(host);
			host.EndKeyboard();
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

	ScreenReaderAdapter GetScreenReaderAdapter(const Document& document) {
		for (const auto& host : s_Hosts)
			if (&host.Tree == &document) return host.Adapter;
		return ScreenReaderAdapter::None;
	}

	bool GetScreenReaderBounds(const Document& document, Key key, Rect& bounds, uint32_t view) {
		if (!s_Reader.Attached || !document.ScreenReaderEnabled()) return false;
		for (const auto& pass : s_Reader.Passes) {
			if (&pass.Layer->Tree != &document) continue;
			auto it = std::find(pass.Keys.begin(), pass.Keys.end(), key);
			if (it == pass.Keys.end()) continue;
			const auto& item = pass.Items[it - pass.Keys.begin()];
			if (item.State & IsOffscreen) continue;
			if (view) { --view; continue; }
			bounds = { item.X, item.Y, item.Width, item.Height };
			return true;
		}
		return false;
	}

	Key ScreenReaderHitTest(const Document& document, float x, float y) {
		if (!s_Reader.Attached || !document.ScreenReaderEnabled()) return 0;
		for (auto it = s_Reader.Passes.rbegin(); it != s_Reader.Passes.rend(); ++it) {
			if (&it->Layer->Tree != &document) continue;
			for (size_t i = it->Items.size(); i > 0; --i)
				if (it->Items[i - 1].Contains(x, y)) return it->Keys[i - 1];
		}
		return 0;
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
	if constexpr (UI::k_Adapter != UI::ScreenReaderAdapter::None) ScreenOverlay::SetPresentationCallback(UI::PresentReader);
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
	if constexpr (UI::k_Adapter != UI::ScreenReaderAdapter::None) ScreenOverlay::SetPresentationCallback(nullptr);
	SceneExtensions::Unregister("Funke.UI");
	while (!UI::s_Hosts.empty()) UI::Unmount(UI::s_Hosts.front().Owner);
	UI::ClearBindings();
}
