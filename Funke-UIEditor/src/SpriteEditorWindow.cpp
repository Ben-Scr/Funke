#include "SpriteEditorWindow.hpp"
#include "SpriteCanvas.hpp"
#include "EditorIcons.hpp"
#include "Utils/ExpressionEvaluator.hpp"
#include "EditorContext.hpp"
#include "Preferences.hpp"

#include "Assets/AssetRegistry.hpp"
#include "Core/Log.hpp"
#include "Core/MouseButton.hpp"
#include "Gui/AsyncTexturePreview.hpp"
#include "Graphics/SpriteUVResolver.hpp"
#include "Graphics/TextureManager.hpp"
#include "Gui/UIWindow.hpp"
#include "Serialization/FileStamp.hpp"
#include "Serialization/Path.hpp"

#include <WidgetTree.hpp>

#include <charconv>
#include <cstdio>
#include <memory>
#include <utility>

namespace Funke::UIEditor::SpriteEditorWindow {
	namespace {
		using UI::Key;
		using UI::Kind;
		using UI::Widget;
		using UI::EventType;
		namespace Kit = UI::Kit;

		enum : Key {
			Root = 1, Main, TitleBar, CloseButton, Body, Header, Toolbar, Slice, ApplyButton, RevertButton,
			Minus, Plus, FitButton, Split, Frame, Canvas, Side, ListHeader, All, List, Remove, Retry,
			Popup, Mode, Keep, Execute, Dialog, Save, Discard, Cancel, Lead, Tail,
			CellW = 50, CellH, Columns, Rows, PadX, PadY, OffsetX, OffsetY, Alpha, MinSize,
			FirstRow = 1000, Stride = 20, Art = 1u << 29
		};
		constexpr float k_RowHeight = 130;
		constexpr Key RowKey(size_t i) { return FirstRow + Key(i) * Stride; }
		enum class SliceMode { Manual, Size, Count, Auto };

		struct Options {
			SliceMode Method = SliceMode::Size;
			int Values[10] = { 32, 32, 8, 8, 0, 0, 0, 0, 1, 2 };
			bool Append = false;
		};
		Options s_Options;

		struct Texture {
			uint64_t Id = 0;
			~Texture() { Reset(); }
			void Reset(uint64_t id = 0) {
				if (Id) TextureManager::DestroyRuntimeTexture(Id);
				Id = id;
			}
		};

		bool Control(const UIWindow& window) {
#ifdef FNK_PLATFORM_MACOS
			return window.GetKey(KeyCode::LeftSuper) || window.GetKey(KeyCode::RightSuper);
#else
			return window.GetKey(KeyCode::LeftControl) || window.GetKey(KeyCode::RightControl);
#endif
		}

		class Editor {
		public:
			explicit Editor(EditorContext& context) : m_Context(context) {}
			~Editor() { if (m_Document) UI::CloseWindow(*m_Document); }

			bool Show(const std::string& path, const Kit::Palette& palette, float scale) {
				if (!m_Document) {
					UI::WindowOptions options;
					options.Title = "Sprite Editor";
					options.Width = 1150;
					options.Height = 650;
					options.MinWidth = 640;
					options.MinHeight = 480;
					options.CustomTitleBar = true;
					options.TitleBarHeight = 30;
					options.Background = palette.Background;
					m_Document = UI::OpenWindow(options);
					if (!m_Document) return false;
					Style(palette, scale);
				}
				Window()->Focus();
				if (!path.empty() && path != m_File && !m_Prompt) {
					CommitFocused();
					if (m_Dirty) Ask(path);
					else Load(path);
				}
				Build();
				return true;
			}

			bool Dirty() const { return m_Dirty; }
			bool ApplyPending() { return Apply(); }
			bool Confirm(std::function<void()> proceed) {
				CommitFocused();
				if (!m_Dirty) return false;
				Ask({});
				m_AfterClose = std::move(proceed);
				Window()->Focus();
				return true;
			}

			UIWindow* Window() const { return m_Document ? UI::GetWindow(*m_Document) : nullptr; }

			void Update(float dt, const Kit::Palette& palette, float scale) {
				UIWindow* window = Window();
				if (!window) { m_Document = nullptr; m_Closing = true; return; }
				if (palette.ToTheme() != m_Palette.ToTheme() || palette.Background != m_Palette.Background || palette.Glass != m_Palette.Glass
					|| scale != m_Scale || Preferences::Revision() != m_FontRevision) Style(palette, scale);
				if (window->TakeCloseRequest()) RequestClose();
				Refresh(dt);
				std::array<UI::Event, 64> events;
				while (size_t count = m_Document->Poll(events)) {
					for (size_t i = 0; i < count && !m_Closing; ++i) Dispatch(events[i]);
				}
				if (m_Closing) return;
				UI::Rect bounds;
				if (m_Document->GetBounds(Canvas, bounds) && (bounds.Width != m_View.Size.x || bounds.Height != m_View.Size.y)) {
					m_View.Size = { bounds.Width, bounds.Height };
					if (m_Sheet.Id && m_AutoFit) m_View.Fit();
					m_Rebuild = true;
				}
				UI::ScrollMetrics scroll;
				if (m_Document->GetScroll(List, scroll)) {
					const int first = std::max(0, int(scroll.Offset / k_RowHeight) - 1);
					const int last = int((scroll.Offset + scroll.Viewport) / k_RowHeight) + 2;
					if (first != m_FirstRow || last != m_LastRow) { m_FirstRow = first; m_LastRow = last; m_Rebuild = true; }
				}
				Input(*window, bounds);
				if (m_Rebuild) Build();
				if (m_Reveal >= 0 && m_Document->SetScroll(List, k_RowHeight * m_Reveal)) m_Reveal = -1;
			}

			bool m_Closing = false;
			std::function<void()> m_AfterClose;
		private:
			UI::Document* m_Document = nullptr;

			void Style(const Kit::Palette& palette, float scale) {
				m_Palette = palette;
				m_Scale = scale;
				m_FontRevision = Preferences::Revision();
				m_Document->SetTheme(m_Palette.ToTheme(), m_Palette.Popup, m_Palette.Shadow);
				m_Document->SetFlatControls(!m_Palette.IsGlass());
				UI::SetScaling(*m_Document, { UI::ScaleMode::Display, scale });
				m_Rebuild = true;
			}

			void Load(const std::string& path) {
				m_File = path;
				m_Slices = AssetRegistry::ReadTextureMeta(m_File).Sprites;
				m_Selection.Clear();
				m_Dirty = false;
				ResetList();
				BeginDecode();
			}

			void BeginDecode() {
				m_Stamp = FileStamp::Read(m_File);
				m_MetaStamp = FileStamp::Read(AssetRegistry::GetMetaPath(m_File));
				const auto meta = AssetRegistry::ReadTextureMeta(m_File);
				const auto sampling = meta.HasImportBlock ? meta.Import.FilterMode : Filter::Point;
				m_Sheet.Reset();
				m_Message.clear();
				m_AutoFit = true;
				ResetDrag();
				// The original editor's decode queue keeps full-resolution, top-down pixels for auto slicing.
				m_Preview = std::make_shared<TexturePreview>(m_File, sampling, true);
				m_Decode.Enqueue(m_Preview, true);
				m_Rebuild = true;
			}

			bool Loading() const { return m_Preview && m_Preview->State == TexturePreview::Status::Loading; }

			void Refresh(float dt) {
				if (m_File.empty()) return;
				PreviewDecodeQueue::Result result;
				if (Loading() && m_Decode.Take(result) && result.Request.lock() == m_Preview) {
					m_Preview->Pixels = std::move(result.Image);
					if (const auto& image = m_Preview->Pixels) {
						m_View.Width = image->Width;
						m_View.Height = image->Height;
						m_Sheet.Reset(TextureManager::CreateRuntimeTexture(image->Width, image->Height, image->Pixels, m_Preview->Sampling));
						if (m_View.Size.x > 0 && m_View.Size.y > 0) m_View.Fit();
					}
					m_Preview->State = m_Sheet.Id ? TexturePreview::Status::Ready : TexturePreview::Status::Failed;
					m_Rebuild = true;
				}
				if ((m_PollTime -= dt) > 0 || Loading()) return;
				m_PollTime = .5f;
				const auto metaStamp = FileStamp::Read(AssetRegistry::GetMetaPath(m_File));
				bool reload = m_Stamp != FileStamp::Read(m_File);
				if (metaStamp != m_MetaStamp) {
					m_MetaStamp = metaStamp;
					const auto meta = AssetRegistry::ReadTextureMeta(m_File);
					if (!m_Dirty && !m_Document->FocusedField() && !m_Dragging && !m_Drawing) {
						m_Slices = meta.Sprites;
						m_Selection.Clear();
						m_Rebuild = true;
					}
					reload |= m_Preview->Sampling != (meta.HasImportBlock ? meta.Import.FilterMode : Filter::Point);
				}
				if (reload) BeginDecode();
			}

			void ResetList() {
				m_PopupOpen = false;
				m_FirstRow = 0;
				m_LastRow = 8;
				m_Reveal = 0;
				ResetDrag();
				m_Rebuild = true;
			}

			bool Apply() {
				if (!m_Dirty) return true;
				auto meta = AssetRegistry::ReadTextureMeta(m_File);
				meta.Sprites = m_Slices;
				std::shared_ptr<AssetFileHistory::Change> change;
				try {
					change = m_Context.AssetHistory().Begin({ AssetRegistry::GetMetaPath(m_File) },
						"Edit slices of " + Path::ToUtf8(Path::FromUtf8(m_File).filename()));
				} catch (const std::exception& e) {
					m_Message = e.what();
					m_Rebuild = true;
					return false;
				}
				if (!FileStamp::Read(m_File).Exists || !AssetRegistry::WriteTextureMeta(m_File, meta)) {
					m_Message = "Could not save sprite metadata. Check the texture and file permissions.";
					m_Rebuild = true;
					return false;
				}
				m_MetaStamp = FileStamp::Read(AssetRegistry::GetMetaPath(m_File));
				NotifySpriteSliceEpochBumped();
				m_Message.clear();
				try {
					change->Applied = [](bool) { NotifySpriteSliceEpochBumped(); };
					m_Context.AssetHistory().Commit(change);
					m_Context.AssetEditRecorded();
				} catch (const std::exception& e) {
					m_Message = std::string("Slices saved without undo history. ") + e.what();
					FNK_CORE_WARN_TAG("UIEditor", "{}", m_Message);
				}
				m_Dirty = false;
				m_Rebuild = true;
				return true;
			}

			void Ask(std::string path) {
				m_Pending = std::move(path);
				m_Message.clear();
				m_Prompt = true;
				m_PopupOpen = false;
				m_Rebuild = true;
			}

			void RequestClose() {
				if (m_Prompt) return;
				CommitFocused();
				if (m_Dirty) Ask({});
				else m_Closing = true;
			}

			void ResolvePrompt(Key choice) {
				if (choice == Save && !Apply()) return;
				m_Prompt = false;
				m_Rebuild = true;
				if (choice == Cancel) { m_Pending.clear(); m_AfterClose = {}; return; }
				if (m_Pending.empty()) m_Closing = true;
				else Load(std::exchange(m_Pending, {}));
			}

			void SliceTexture() {
				const auto& v = s_Options.Values;
				auto slices = s_Options.Append ? m_Slices : std::vector<SpriteSlice>{};
				const std::string stem = Path::ToUtf8(Path::FromUtf8(m_File).stem());
				const int w = m_View.Width, h = m_View.Height;
				switch (s_Options.Method) {
				case SliceMode::Manual: return;
				case SliceMode::Size:
				case SliceMode::Count: {
					const int added = s_Options.Method == SliceMode::Size
						? SpriteSlicing::ByGridSize(slices, stem, w, h, v[0], v[1], v[4], v[5], v[6], v[7])
						: SpriteSlicing::ByGridCount(slices, stem, w, h, v[2], v[3], v[4], v[5]);
					if (added <= 0) {
						m_Message = "This grid does not fit the texture.";
						m_Rebuild = true;
						return;
					}
					break;
				}
				case SliceMode::Auto:
					SpriteSlicing::ByAlpha(slices, stem, m_Preview->Pixels->Pixels, w, h, uint8_t(v[8]), v[9]);
					break;
				}
				m_Slices = std::move(slices);
				m_Selection.Clear();
				ResetList();
				m_Message.clear();
				m_Dirty = true;
				m_PopupOpen = false;
			}

			static bool IsRow(Key key) { return key >= FirstRow && key < Art; }
			static int RowIndex(Key key) { return int((key - FirstRow) / Stride); }
			static int Part(Key key) { return int((key - FirstRow) % Stride); }
			static bool IsPivot(Key key) { return IsRow(key) && (Part(key) == 10 || Part(key) == 11); }

			float Value(Key key) const {
				if (!IsRow(key)) return float(s_Options.Values[key - CellW]);
				const auto& s = m_Slices[size_t(RowIndex(key))];
				const float values[] = { float(s.X), float(s.Y), float(s.W), float(s.H), s.PivotX, s.PivotY,
					float(s.Border.Left), float(s.Border.Bottom), float(s.Border.Right), float(s.Border.Top) };
				return values[Part(key) - 6];
			}

			std::string Number(Key key) const {
				char text[48];
				std::snprintf(text, sizeof text, IsPivot(key) ? "%.2f" : "%.0f", double(Value(key)));
				return text;
			}

			void SetNumber(Key key, float value) {
				if (!std::isfinite(value)) return;
				const int n = int(std::round(std::clamp(value, 0.f, 65535.f)));
				if (!IsRow(key)) {
					const int maxValue = key == CellW || key == OffsetX ? m_View.Width :
						key == CellH || key == OffsetY ? m_View.Height : key == Alpha ? 255 : 256;
					s_Options.Values[key - CellW] = std::clamp(n, key <= Rows || key == MinSize ? 1 : 0, maxValue);
				} else {
					auto& s = m_Slices[size_t(RowIndex(key))];
					const float before = Value(key);
					switch (Part(key)) {
					case 6: s.X = n; break;
					case 7: s.Y = n; break;
					case 8: s.W = n; break;
					case 9: s.H = n; break;
					case 10: s.PivotX = std::clamp(value, 0.f, 1.f); break;
					case 11: s.PivotY = std::clamp(value, 0.f, 1.f); break;
					case 12: s.Border.Left = n; break;
					case 13: s.Border.Bottom = n; break;
					case 14: s.Border.Right = n; break;
					case 15: s.Border.Top = n; break;
					}
					m_View.Clamp(s);
					m_Dirty |= before != Value(key);
				}
				m_Rebuild = true;
			}

			void Commit(Key key) {
				std::string_view text;
				if (!key || !m_Document->GetText(key, text)) return;
				if (IsRow(key)) {
					if (size_t(RowIndex(key)) >= m_Slices.size()) return;
					if (Part(key) == 2) {
						auto& name = m_Slices[size_t(RowIndex(key))].Name;
						if (!text.empty() && text != name) {
							std::string proposed(text);
							name.clear();
							name = SpriteSlicing::MakeUniqueName(m_Slices, std::move(proposed));
							m_Dirty = true;
						}
						m_Document->SetText(key, name);
						m_Rebuild = true;
						return;
					}
					if (Part(key) < 6 || Part(key) > 15) return;
				} else if (key < CellW || key > MinSize) return;
				double value = 0, current = 0;
				const auto shown = Number(key);
				ExpressionEvaluator::Evaluate(shown, 0, current);
				if (text != shown && ExpressionEvaluator::Evaluate(text, current, value) && std::isfinite(float(value))) SetNumber(key, float(value));
				m_Document->SetText(key, Number(key));
			}

			void CommitFocused() { Commit(m_Document->FocusedField()); }

			void Select(int index, bool toggle) {
				if (!toggle) m_Selection.Clear();
				m_Selection.Toggle(index);
				m_Rebuild = true;
			}

			void DeleteSelection() {
				if (m_Selection.Empty()) return;
				m_Selection.DeleteFrom(m_Slices);
				m_Rebuild = m_Dirty = true;
			}

			void Dispatch(const UI::Event& e) {
				const Key key = e.Id;
				if (m_Prompt) {
					if (e.Type == EventType::Cancel && key == Dialog) ResolvePrompt(Cancel);
					if (e.Type == EventType::Click && (key == Save || key == Discard || key == Cancel)) ResolvePrompt(key);
					return;
				}
				if (e.Type == EventType::Blur || e.Type == EventType::Submitted) {
					Commit(key);
					return;
				}
				if (key == Popup && e.Type == EventType::Cancel) {
					m_PopupOpen = false;
					m_Message.clear();
					m_Rebuild = true;
				}
				if (e.Type == EventType::Change) {
					if (key == Mode) { s_Options.Method = SliceMode(int(e.Value)); m_Message.clear(); m_Rebuild = true; }
					if (key == Keep) { s_Options.Append = e.Value != 0; m_Rebuild = true; }
				}
				if (e.Type != EventType::Click) return;
				if (key == CloseButton) { RequestClose(); return; }
				if (key == Retry) { BeginDecode(); return; }
				if (!m_Sheet.Id) return;
				if (IsRow(key) && Part(key) == 0 && size_t(RowIndex(key)) < m_Slices.size()) {
					const bool ctrl = Control(*Window());
					Select(RowIndex(key), ctrl);
					if (!ctrl) { m_View.Fit(&m_Slices[size_t(RowIndex(key))]); m_AutoFit = false; }
					return;
				}
				switch (key) {
				case Slice: m_PopupOpen = true; m_Message.clear(); break;
				case Execute: SliceTexture(); break;
				case ApplyButton: Apply(); break;
				case RevertButton:
					m_Slices = AssetRegistry::ReadTextureMeta(m_File).Sprites;
					m_Selection.Clear();
					ResetList();
					m_Dirty = false;
					m_Message.clear();
					break;
				case Plus: case Minus: m_View.ZoomAt(key == Plus ? 1.25f : .8f, m_View.Pan); m_AutoFit = false; break;
				case FitButton: m_View.Fit(); m_AutoFit = true; break;
				case All: m_Selection.SelectAll(m_Slices.size()); break;
				case Remove: DeleteSelection(); break;
				default: return;
				}
				m_Rebuild = true;
			}

			void ResetDrag() {
				m_Dragging = m_Drawing = m_Panning = false;
				m_Scrub = 0;
			}

			void Input(UIWindow& window, const UI::Rect& bounds) {
				if (!m_Sheet.Id || m_Prompt) return;
				constexpr int left = int(MouseButton::Left), middle = int(MouseButton::Middle);
				const auto mouse = window.GetMousePosition() / UI::GetScale(*m_Document);
				const auto local = mouse - Vec2(bounds.X, bounds.Y);
				const auto pixel = m_View.Pixel(local);
				const bool over = !m_PopupOpen && window.HasMouse() && local.x >= 0 && local.y >= 0 &&
					local.x < bounds.Width && local.y < bounds.Height;
				const bool ctrl = Control(window);
				if (window.GetMouseDown(left)) {
					const Key key = m_Document->HitTest(mouse.x, mouse.y);
					if ((key >= CellW && key <= MinSize) || (IsRow(key) && Part(key) >= 6 && Part(key) <= 15
						&& size_t(RowIndex(key)) < m_Slices.size())) {
						m_Scrub = key;
						m_ScrubStart = mouse.x;
						m_ScrubValue = Value(key);
						m_Scrubbing = false;
					}
				}
				if (m_Scrub) {
					const float dx = mouse.x - m_ScrubStart;
					if (window.GetMouse(left) && (m_Scrubbing || std::abs(dx) >= 3)) {
						m_Scrubbing = true;
						const float step = IsPivot(m_Scrub) ? .01f : IsRow(m_Scrub) && Part(m_Scrub) >= 12 ? .25f : 1.f;
						SetNumber(m_Scrub, m_ScrubValue + dx * step);
						m_Document->SetText(m_Scrub, Number(m_Scrub));
						window.SetCursor(SystemCursor::ResizeHorizontal);
					}
					if (!window.GetMouse(left)) m_Scrub = 0;
					return;
				}
				if (m_PopupOpen) return;
				if (over && window.GetMouseDown(middle)) { m_Panning = true; m_Previous = local; }
				if (!window.GetMouse(middle)) m_Panning = false;
				if (m_Panning) {
					m_View.Pan += local - m_Previous;
					m_Previous = local;
					m_AutoFit = false;
					m_Rebuild = true;
				}
				if (over && window.GetWheel() != 0) {
					m_View.ZoomAt(window.GetWheel() > 0 ? 1.15f : 1.f / 1.15f, local);
					m_AutoFit = false;
					m_Rebuild = true;
				}
				if (over && !m_Dragging && !m_Drawing) {
					const auto hover = m_View.Pick(m_Slices, m_Selection.Primary(), local);
					if (hover.Index >= 0) {
						using Edge = SpriteCanvas;
						const int edge = hover.Edges;
						window.SetCursor(!edge ? SystemCursor::Move :
							edge == Edge::Left || edge == Edge::Right ? SystemCursor::ResizeHorizontal :
							edge == Edge::Top || edge == Edge::Bottom ? SystemCursor::ResizeVertical :
							edge == (Edge::Top | Edge::Left) || edge == (Edge::Bottom | Edge::Right)
								? SystemCursor::ResizeDiagonal : SystemCursor::ResizeAntiDiagonal);
					}
					m_Hit = hover;
				}
				if (over && window.GetMouseDown(left)) {
					m_Start = pixel;
					m_WasDirty = m_Dirty;
					if (m_Hit.Index >= 0) {
						if (ctrl || !m_Selection.Contains(m_Hit.Index)) Select(m_Hit.Index, ctrl);
						m_Original = m_Slices[size_t(m_Hit.Index)];
						m_Dragging = true;
						m_Reveal = m_Hit.Index;
					} else if (s_Options.Method == SliceMode::Manual && pixel.x >= 0 && pixel.y >= 0
						&& pixel.x <= m_View.Width && pixel.y <= m_View.Height) m_Drawing = true;
					else if (!ctrl) { m_Selection.Clear(); m_Rebuild = true; }
				}
				if (m_Dragging || m_Drawing) {
					m_Rebuild = true;
					if (window.GetKeyDown(KeyCode::Esc)) {
						if (m_Dragging) m_Slices[size_t(m_Hit.Index)] = m_Original;
						m_Dirty = m_WasDirty;
						ResetDrag();
						return;
					}
					if (m_Dragging) {
						auto& s = m_Slices[size_t(m_Hit.Index)];
						s = m_View.Drag(m_Original, m_Hit.Edges, pixel - m_Start);
						m_Dirty = m_WasDirty || s.X != m_Original.X || s.Y != m_Original.Y || s.W != m_Original.W || s.H != m_Original.H;
					} else m_Draft = m_View.Draw(m_Start, pixel);
					if (window.GetMouseUp(left) || !window.GetMouse(left)) {
						if (m_Drawing && m_Draft.W > 0 && m_Draft.H > 0) {
							m_Draft.Name = SpriteSlicing::MakeUniqueName(m_Slices, "slice_1");
							m_Slices.push_back(m_Draft);
							m_Reveal = int(m_Slices.size()) - 1;
							Select(m_Reveal, false);
							m_Dirty = true;
						}
						ResetDrag();
					}
					return;
				}
				if (m_Document->FocusedField()) return;
				if (over && ctrl && window.GetKeyDown(KeyCode::A)) {
					m_Selection.SelectAll(m_Slices.size());
					m_Rebuild = true;
				}
				if (over && ctrl && window.GetKeyDown(KeyCode::D) && !m_Selection.Empty()) {
					m_Selection.Duplicate(m_Slices, m_View.Width, m_View.Height);
					m_Reveal = m_Selection.Primary();
					m_Rebuild = m_Dirty = true;
				}
#ifdef FNK_PLATFORM_MACOS
				if (ctrl && window.GetKeyDown(KeyCode::Backspace)) DeleteSelection();
#else
				if (window.GetKeyDown(KeyCode::Delete)) DeleteSelection();
#endif
			}

			Widget Node(Key key, Key parent, Kind type, float w = 0, float h = 0) {
				Widget widget{ .Id = key, .Parent = parent, .Type = type };
				widget.Width = w;
				widget.Height = h;
				return widget;
			}

			void Label(Key parent, std::string_view text, float width = 0, uint32_t color = 0, UI::TextAlign align = UI::TextAlign::Left) {
				auto w = Node(m_NextKey++, parent, Kind::Text, width, 22);
				w.AlignY = .5f;
				w.FontSize = 14.5f;
				w.Foreground = color ? color : m_Palette.Text;
				w.Align = align;
				w.Overflow = UI::TextOverflow::Ellipsis;
				m_Tree.Add(w, text);
			}

			void Button(Key key, Key parent, std::string_view name, float width, bool enabled = true, bool primary = false) {
				auto w = Node(key, parent, Kind::Button, width, 29);
				w.Options = enabled ? 0u : uint32_t(UI::Disabled);
				w.FontSize = 14.5f;
				w.AlignY = .5f;
				w.BorderWidth = -1;
				w.Radius = 4;
				w.Foreground = primary ? m_Palette.OnAccent : m_Palette.Text;
				w.Background = primary ? m_Palette.Accent : m_Palette.Surface;
				w.Padding = 2;
				if (key == Slice || key == RevertButton || key == Minus || key == Plus || key == FitButton)
					w.Background = 0x00000001;
				if (key == ApplyButton && !enabled) { w.Background = m_Palette.Surface; w.Foreground = m_Palette.Text; }
				if (key == Remove || key == Discard) { w.Foreground = m_Palette.Error; w.Background = Kit::Fade(m_Palette.Error, 0x28); }
				m_Tree.Add(w, name);
			}

			void Field(Key key, Key parent, std::string_view name, float width = 0) {
				const bool rename = IsRow(key) && Part(key) == 2;
				auto field = Node(key, parent, Kind::TextField, width, 26);
				field.Foreground = m_Palette.Text;
				field.Background = m_Palette.FieldFill();
				field.Padding = 5;
				field.BorderWidth = m_Palette.IsGlass() ? -1.f : 1.f;
				field.BorderColor = m_Palette.Line;
				field.Radius = 4;
				field.AlignY = .5f;
				field.FontSize = 14;
				if (!rename) field.Input = IsPivot(key) ? UI::InputType::Decimal : UI::InputType::Number;
				const std::string value = rename ? m_Slices[size_t(RowIndex(key))].Name : Number(key);
				m_Tree.Add(field, value, name, name);
			}

			void BuildList() {
				auto side = Node(Side, Split, Kind::Column, 260);
				side.Padding = 10;
				side.Gap = 6;
				side.BorderWidth = 1;
				side.BorderColor = m_Palette.Line;
				side.Radius = 4;
				m_Tree.Add(side);
				m_Tree.Add(Node(ListHeader, Side, Kind::Row, 0, 29));
				Label(ListHeader, "Slices", 0, m_Palette.MutedText);
				Button(All, ListHeader, "All", 38, !m_Slices.empty());
				auto divider = Node(m_NextKey++, Side, Kind::Box, 0, 1);
				divider.Background = m_Palette.Line;
				m_Tree.Add(divider);
				m_Tree.Add(Node(List, Side, Kind::Scroll));
				if (m_Slices.empty()) {
					m_Tree.Add(Node(m_NextKey++, List, Kind::Spacer, 0, 22));
					Label(List, "No slices", 0, 0, UI::TextAlign::Center);
					auto hint = Node(m_NextKey++, List, Kind::Text, 0, 52);
					hint.Foreground = m_Palette.MutedText;
					hint.FontSize = 14;
					hint.Overflow = UI::TextOverflow::Wrap;
					hint.Align = UI::TextAlign::Left;
					m_Tree.Add(hint, "Use Slice, or drag on the canvas in Manual mode.");
				}
				// Keep the total scroll extent while materializing only the visible rows and one neighbour.
				const int count = int(m_Slices.size());
				const int first = std::min(m_FirstRow, count), last = std::min(m_LastRow, count);
				if (first) m_Tree.Add(Node(Lead, List, Kind::Spacer, 0, first * k_RowHeight));
				constexpr const char* names[] = { "X", "Y", "Width", "Height", "Pivot X", "Pivot Y",
					"Border left", "Border bottom", "Border right", "Border top" };
				for (int i = first; i < last; ++i) {
					const auto key = RowKey(i);
					auto row = Node(key, List, Kind::Button, 0, k_RowHeight);
					row.Background = m_Selection.Contains(i) ? m_Palette.Accent : 0x00000001;
					row.Padding = 0;
					row.Radius = 4;
					row.BorderWidth = -1;
					m_Tree.Add(row, {}, m_Slices[size_t(i)].Name, "Select and frame slice");
					auto content = Node(key + 1, key, Kind::Column);
					content.Padding = 7;
					content.Gap = 4;
					m_Tree.Add(content);
					Field(key + 2, content.Id, "Slice name");
					int component = 0;
					for (int group = 0; group < 3; ++group) {
						auto line = Node(key + 3 + group, content.Id, Kind::Row, 0, 26);
						line.Gap = 4;
						m_Tree.Add(line);
						const int n = group == 1 ? 2 : 4;
						for (int j = 0; j < n; ++j, ++component) Field(key + 6 + component, line.Id, names[component]);
					}
				}
				if (last < count) m_Tree.Add(Node(Tail, List, Kind::Spacer, 0, (count - last) * k_RowHeight));
				Button(Remove, Side, "Delete Selected", 0, !m_Selection.Empty());
			}

			void BuildDialogs() {
				if (m_Prompt) {
					auto modal = Node(Dialog, Root, Kind::Column, 368, -1);
					modal.AlignX = modal.AlignY = .5f;
					modal.Options = UI::Modal;
					modal.Background = m_Palette.Popup;
					modal.Radius = 4;
					modal.Padding = 16;
					modal.Gap = 10;
					m_Tree.Add(modal);
					Label(Dialog, "Unsaved Sprite Edits");
					auto text = Node(m_NextKey++, Dialog, Kind::Text, 0, -1);
					text.Foreground = m_Message.empty() ? m_Palette.MutedText : m_Palette.Error;
					text.FontSize = 15;
					text.Overflow = UI::TextOverflow::Wrap;
					text.Align = UI::TextAlign::Left;
					m_Tree.Add(text, !m_Message.empty() ? m_Message : m_Pending.empty() ? "Save slice edits before closing?" : "Save slice edits before switching textures?");
					auto actions = Node(m_NextKey++, Dialog, Kind::Row, 0, 29);
					actions.Gap = 8;
					m_Tree.Add(actions);
					Button(Save, actions.Id, "Save", 0, true, true);
					Button(Discard, actions.Id, "Discard", 0);
					Button(Cancel, actions.Id, "Cancel", 0);
				} else if (m_PopupOpen) {
					auto popup = Node(Popup, Root, Kind::Column, 320, -1);
					popup.X = 12;
					popup.Y = 100;
					popup.Options = UI::Popover;
					popup.Background = m_Palette.Popup;
					popup.BorderWidth = 1;
					popup.BorderColor = m_Palette.Border;
					popup.ShadowColor = m_Palette.Shadow;
					popup.ShadowBlur = 12;
					popup.ShadowY = 4;
					popup.Radius = 4;
					popup.Padding = 12;
					popup.Gap = 6;
					m_Tree.Add(popup);
					Label(Popup, "Mode", 0, m_Palette.MutedText);
					auto drop = Node(Mode, Popup, Kind::Dropdown, 0, 28);
					drop.FontSize = 14.5f;
					drop.Padding = 6;
					drop.Radius = 4;
					drop.Value = float(s_Options.Method);
					m_Tree.Add(drop, "Manual\nGrid By Cell Size\nGrid By Cell Count\nAuto (Transparent Gutters)", "Slice mode");
					auto option = [&](Key key, const char* label) {
						auto line = Node(m_NextKey++, Popup, Kind::Row, 0, 26);
						m_Tree.Add(line);
						Label(line.Id, label, 148);
						Field(key, line.Id, label);
					};
					switch (s_Options.Method) {
					case SliceMode::Manual: {
						auto hint = Node(m_NextKey++, Popup, Kind::Text, 0, -1);
						hint.Foreground = m_Palette.Text;
						hint.FontSize = 14;
						hint.Overflow = UI::TextOverflow::Wrap;
						m_Tree.Add(hint, "Drag a rectangle on the canvas to add a new slice.");
						break;
					}
					case SliceMode::Size: case SliceMode::Count:
						if (s_Options.Method == SliceMode::Size) { option(CellW, "Cell W"); option(CellH, "Cell H"); }
						else { option(Columns, "Columns"); option(Rows, "Rows"); }
						option(PadX, "Padding X");
						option(PadY, "Padding Y");
						if (s_Options.Method == SliceMode::Size) { option(OffsetX, "Offset X"); option(OffsetY, "Offset Y"); }
						break;
					case SliceMode::Auto: option(Alpha, "Alpha Threshold"); option(MinSize, "Min Slice Size"); break;
					}
					auto toggle = Node(Keep, Popup, Kind::Toggle, 0, 26);
					toggle.Value = s_Options.Append ? 1.f : 0.f;
					toggle.FontSize = 14;
					m_Tree.Add(toggle, "Keep existing slices");
					if (!m_Message.empty()) Label(Popup, m_Message, 0, m_Palette.Error);
					Button(Execute, Popup, "Slice", 0, s_Options.Method != SliceMode::Manual, true);
				}
			}

			void BuildCanvas() {
				auto frame = Node(Frame, Split, Kind::Stack);
				frame.Padding = 1;
				frame.BorderWidth = 1;
				frame.BorderColor = m_Palette.Line;
				frame.Radius = 4;
				m_Tree.Add(frame);
				auto canvas = Node(Canvas, Frame, Kind::Stack);
				canvas.Options = UI::ClipChildren | UI::PointerEvents;
				m_Tree.Add(canvas, {}, "Sprite canvas");
				if (m_View.Size.x <= 0 || m_View.Size.y <= 0) return;
				Key id = Art;
				auto rect = [&](Vec2 pos, Vec2 extent, uint32_t fill, uint32_t border = 0, float stroke = 1, uint64_t image = 0) {
					auto w = Node(id++, Canvas, image ? Kind::Image : Kind::Box, extent.x, extent.y);
					w.X = pos.x;
					w.Y = pos.y;
					w.Background = fill;
					w.BorderWidth = border ? stroke : 0;
					w.BorderColor = border;
					w.Texture = image;
					w.Options = UI::ExcludeSemantics;
					m_Tree.Add(w);
				};
				// Tile a point-sampled checker so the transparency grid stays fixed while the sheet pans.
				if (!m_Checker.Id) {
					std::array<uint8_t, 16 * 16 * 4> pixels{};
					for (int i = 0; i < 256; ++i) {
						const uint8_t c = ((i / 16 + i) % 2) ? 55 : 40;
						pixels[i * 4] = pixels[i * 4 + 1] = pixels[i * 4 + 2] = c;
						pixels[i * 4 + 3] = 255;
					}
					m_Checker.Reset(TextureManager::CreateRuntimeTexture(16, 16, pixels.data(), Filter::Point));
				}
				for (float y = 0; y < m_View.Size.y; y += 256)
					for (float x = 0; x < m_View.Size.x; x += 256) rect({ x, y }, { 256, 256 }, 0, 0, 0, m_Checker.Id);
				const Vec2 size = Vec2(m_View.Width, m_View.Height) * m_View.Zoom;
				rect(m_View.Pan, size, 0, 0, 0, m_Sheet.Id);
				rect(m_View.Pan, size, 0, 0xb4b4b4c8);
				for (int i = 0; i < int(m_Slices.size()); ++i) {
					const auto& s = m_Slices[size_t(i)];
					const Vec2 a = m_View.Screen({ s.X, s.Y });
					const Vec2 extent = Vec2(s.W, s.H) * m_View.Zoom;
					if (a.x + extent.x < -5 || a.y + extent.y < -5 || a.x > m_View.Size.x + 5 || a.y > m_View.Size.y + 5) continue;
					const bool selected = m_Selection.Contains(i);
					rect(a, extent, selected ? Kit::Fade(m_Palette.Accent, 0x36) : 0xf0c83c1e, selected ? m_Palette.Accent : 0xf0c83cff, selected ? 2.f : 1.f);
					const auto& b = s.Border;
					const uint32_t guide = selected ? 0x50dc78ff : 0x50dc78a0;
					if (b.Left) rect(a + Vec2(b.Left * m_View.Zoom, 0), { 1, extent.y }, guide);
					if (b.Right) rect(a + Vec2((s.W - b.Right) * m_View.Zoom, 0), { 1, extent.y }, guide);
					if (b.Top) rect(a + Vec2(0, b.Top * m_View.Zoom), { extent.x, 1 }, guide);
					if (b.Bottom) rect(a + Vec2(0, (s.H - b.Bottom) * m_View.Zoom), { extent.x, 1 }, guide);
				}
				if (!m_Selection.Empty()) {
					for (int edge : SpriteCanvas::Handles)
						rect(m_View.Handle(m_Slices[size_t(m_Selection.Primary())], edge) - Vec2(4), { 8, 8 }, 0xffffffff, 0x000000ff);
				}
				if (m_Drawing && m_Draft.W > 0 && m_Draft.H > 0)
					rect(m_View.Screen({ m_Draft.X, m_Draft.Y }), Vec2(m_Draft.W, m_Draft.H) * m_View.Zoom, 0, 0xffffffe6, 1.5f);
			}

			void Build() {
				m_Rebuild = false;
				m_Tree.Clear();
				m_NextKey = 100;
				auto root = Node(Root, 0, Kind::Stack);
				root.Background = m_Palette.Background;
				m_Tree.Add(root);
				if (m_Palette.IsGlass()) Kit::AddBackdrop(m_Tree, 900, Root, m_Palette);
				m_Tree.Add(Node(Main, Root, Kind::Column));
				auto bar = Node(TitleBar, Main, Kind::Row, 0, 30);
				bar.Gap = 8;
				bar.Background = m_Palette.IsGlass() ? m_Palette.Panel : m_Palette.Background;
				m_Tree.Add(bar);
				m_Tree.Add(Node(m_NextKey++, TitleBar, Kind::Spacer, 4));
				Kit::AddIcon(m_Tree, m_NextKey++, TitleBar, EditorIcons::Get("image", 15, Kit::Icons::File), 15, m_Palette.Text);
				Label(TitleBar, "Sprite Editor");
				auto close = Node(CloseButton, TitleBar, Kind::Button, 38, 30);
				close.Options = UI::TitleBarButton;
				close.Background = 1;
				close.Radius = close.BorderWidth = -1;
				m_Tree.Add(close, {}, "Close");
				Kit::AddIcon(m_Tree, m_NextKey++, CloseButton, Kit::Icons::Close, 14, m_Palette.Text, 1.5f);
				auto body = Node(Body, Main, Kind::Column);
				body.Background = m_Palette.PanelFill();
				body.Padding = 12;
				body.Gap = 8;
				m_Tree.Add(body);
				if (!m_Sheet.Id) {
					m_Tree.Add(Node(m_NextKey++, Body, Kind::Spacer));
					Label(Body, m_File.empty() ? "No texture open" : Loading() ? "Loading texture..." : "Texture could not be loaded", 0, m_Palette.Text, UI::TextAlign::Center);
					Label(Body, m_File.empty() ? "Select a texture asset and click \"Open Sprite Editor\"." : m_File, 0, m_Palette.MutedText, UI::TextAlign::Center);
					if (!m_File.empty() && !Loading()) Button(Retry, Body, "Retry", 0);
					m_Tree.Add(Node(m_NextKey++, Body, Kind::Spacer));
				} else {
					m_Tree.Add(Node(Header, Body, Kind::Row, 0, 22));
					Label(Header, Path::ToProjectRelativeDisplay(m_File), 0, m_Palette.MutedText);
					Label(Header, "Slices: " + std::to_string(m_Slices.size()) + (m_Dirty ? " *" : ""), 120, m_Palette.MutedText, UI::TextAlign::Right);
					auto toolbar = Node(Toolbar, Body, Kind::Row, 0, 30);
					toolbar.Gap = 8;
					m_Tree.Add(toolbar);
					Button(Slice, Toolbar, "Slice", 56);
					auto separator = Node(m_NextKey++, Toolbar, Kind::Box, 1, 21);
					separator.Background = m_Palette.Line;
					separator.AlignY = .5f;
					m_Tree.Add(separator);
					Button(ApplyButton, Toolbar, "Apply", 58, m_Dirty, true);
					Button(RevertButton, Toolbar, "Revert", 65, m_Dirty);
					m_Tree.Add(Node(m_NextKey++, Toolbar, Kind::Spacer));
					Button(Minus, Toolbar, "\xE2\x88\x92", 28);
					Label(Toolbar, std::to_string(std::lround(m_View.Zoom * UI::GetScale(*m_Document) * 100)) + "%", 50, m_Palette.Text, UI::TextAlign::Center);
					Button(Plus, Toolbar, "+", 28);
					Button(FitButton, Toolbar, "Fit", 46);
					if (!m_Message.empty() && !m_PopupOpen && !m_Prompt) Label(Body, m_Message, 0, m_Palette.Error);
					auto split = Node(Split, Body, Kind::Row);
					split.Gap = 10;
					m_Tree.Add(split);
					BuildCanvas();
					BuildList();
				}
				BuildDialogs();
				Preferences::ApplyEditorFont(m_Tree);
				if (!m_Tree.Submit(*m_Document)) FNK_CORE_ERROR_TAG("UIEditor", "Sprite Editor document submission failed");
			}

			EditorContext& m_Context;
			Kit::Palette m_Palette;
			float m_Scale = 1, m_PollTime = 0;
			uint64_t m_FontRevision = 0;
			UI::WidgetTree m_Tree;
			Key m_NextKey = 100;
			std::string m_File, m_Pending, m_Message;
			FileStamp m_Stamp, m_MetaStamp;
			PreviewDecodeQueue m_Decode;
			std::shared_ptr<TexturePreview> m_Preview;
			Texture m_Sheet, m_Checker;
			SpriteCanvas m_View;
			std::vector<SpriteSlice> m_Slices;
			SpriteSlicing::Selection m_Selection;
			int m_FirstRow = 0, m_LastRow = 8, m_Reveal = -1;
			bool m_Prompt = false, m_PopupOpen = false, m_Rebuild = true, m_Dirty = false, m_AutoFit = true;
			bool m_Dragging = false, m_Drawing = false, m_Panning = false, m_WasDirty = false;
			SpriteCanvas::Hit m_Hit;
			Vec2 m_Start{}, m_Previous{};
			SpriteSlice m_Original, m_Draft;
			Key m_Scrub = 0;
			float m_ScrubStart = 0, m_ScrubValue = 0;
			bool m_Scrubbing = false;
		};

		std::unique_ptr<Editor> s_Editor;
	}

	bool Open(EditorContext& context, const std::string& path, const Kit::Palette& palette, float scale) {
		if (!s_Editor) s_Editor = std::make_unique<Editor>(context);
		if (s_Editor->Show(path, palette, scale)) return true;
		s_Editor.reset();
		return false;
	}

	void Update(float dt, const Kit::Palette& palette, float scale) {
		if (!s_Editor) return;
		s_Editor->Update(dt, palette, scale);
		if (s_Editor->m_Closing) {
			auto proceed = std::move(s_Editor->m_AfterClose);
			s_Editor.reset();
			if (proceed) proceed();
		}
	}

	bool HasUnsavedChanges() { return s_Editor && s_Editor->Dirty(); }
	bool SaveChanges() { return !s_Editor || s_Editor->ApplyPending(); }
	bool ConfirmClose(std::function<void()> proceed) { return s_Editor && s_Editor->Confirm(std::move(proceed)); }
	void Shutdown() { s_Editor.reset(); }

	bool RunCommand(std::string_view command) {
		if (!s_Editor || !command.starts_with("sprite.")) return false;
		if (command.starts_with("sprite.shot ")) {
			s_Editor->Window()->RequestCapture(std::string(command.substr(12)));
			return true;
		}
		return false;
	}
}
