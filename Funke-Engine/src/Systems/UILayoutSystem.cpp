#include "pch.hpp"
#include "Systems/UILayoutSystem.hpp"

#include "Collections/Viewport.hpp"
#include "Components/General/HierarchyComponent.hpp"
#include "Components/General/RectTransform2DComponent.hpp"
#include "Components/Tags.hpp"
#include "Components/Graphics/TextRendererComponent.hpp"
#include "Components/UI/ContentSizeFitterComponent.hpp"
#include "Components/UI/GridLayoutGroupComponent.hpp"
#include "Components/UI/InputFieldComponent.hpp"
#include "Components/UI/HorizontalLayoutGroupComponent.hpp"
#include "Components/UI/VerticalLayoutGroupComponent.hpp"
#include "Components/UI/WidthConstraintComponent.hpp"
#include "Core/Application.hpp"
#include "Core/Window.hpp"
#include "Graphics/Text/Font.hpp"
#include "Graphics/Text/TextRenderer.hpp"
#include "Math/Trigonometry.hpp"
#include "Profiling/Profiler.hpp"
#include "Project/FunkeProject.hpp"
#include "Project/ProjectManager.hpp"
#include "Scene/Scene.hpp"

#include "Core/EngineModules.hpp"
#if FUNKE_WITH_2D
#include "Components/General/Transform2DComponent.hpp"
#include "Components/Graphics/Camera2DComponent.hpp"
#endif
#if FUNKE_WITH_3D
#include "Components/General/Transform3DComponent.hpp"
#include "Components/Graphics/Camera3DComponent.hpp"
#include "Graphics/Renderer3D.hpp"
#include "Systems/Transform3DHierarchySystem.hpp"
#endif
#include <glm/gtc/matrix_transform.hpp>
#include <entt/container/dense_set.hpp>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <tuple>
#include <type_traits>
#include <unordered_set>

namespace Funke {

	namespace WorldUI {
		// These pools can be absent, including in builds without one of the transform modules.
		// Resolve them for this layout pass only. All callers have already found a rect.
		struct RectPools {
			const entt::registry& Registry;
			const entt::storage_for_t<DisabledTag>* Disabled = Registry.storage<DisabledTag>();
#if FUNKE_WITH_2D
			const entt::storage_for_t<Transform2DComponent>* Transforms2D = Registry.storage<Transform2DComponent>();
#endif
#if FUNKE_WITH_3D
			const entt::storage_for_t<Transform3DComponent>* Transforms3D = Registry.storage<Transform3DComponent>();
#endif

			bool IsWorldRoot(EntityHandle entity) const {
#if FUNKE_WITH_2D
				if (Transforms2D && Transforms2D->contains(entity)) return true;
#endif
#if FUNKE_WITH_3D
				if (Transforms3D && Transforms3D->contains(entity)) return true;
#endif
				return false;
			}

			uint8_t Flags(EntityHandle entity) const {
				return (IsWorldRoot(entity) ? 1 : 0) | (Disabled && Disabled->contains(entity) ? 2 : 0);
			}
		};

		EntityHandle FindRoot(const entt::registry& registry, EntityHandle entity) {
			const RectPools pools{ registry };
			for (int depth = 0; depth < 1024 && registry.valid(entity); ++depth) {
				if (registry.all_of<RectTransform2DComponent>(entity) && pools.IsWorldRoot(entity)) return entity;
				const auto* hierarchy = registry.try_get<HierarchyComponent>(entity);
				if (!hierarchy) break;
				entity = hierarchy->Parent;
			}
			return entt::null;
		}

		glm::mat4 CanvasToWorld(const entt::registry& registry, EntityHandle root) {
			glm::mat4 world(1.0f);
#if FUNKE_WITH_3D
			if (registry.all_of<Transform3DComponent>(root))
				world = Transform3DHierarchySystem::ComputeWorldMatrix(registry, root);
#endif
#if FUNKE_WITH_2D
			if (const auto* transform = registry.try_get<Transform2DComponent>(root)) {
				const glm::mat3 model = transform->GetModelMatrix();
				world[0] = glm::vec4(model[0].x, model[0].y, 0.0f, 0.0f);
				world[1] = glm::vec4(model[1].x, model[1].y, 0.0f, 0.0f);
				world[3] = glm::vec4(model[2].x, model[2].y, 0.0f, 1.0f);
			}
#endif
			return glm::scale(world, glm::vec3(k_PixelsToWorld, k_PixelsToWorld, 1.0f));
		}

		bool CameraViewProjection(Scene& scene, float aspect, glm::mat4& vp) {
#if FUNKE_WITH_3D
			if (EngineModules::IsActive(EngineModule::ThreeD)) {
				const EntityHandle camera = Camera3DComponent::FindMain(scene);
				if (camera != entt::null) {
					const auto view = Renderer3D::MakeView(Transform3DHierarchySystem::ComputeWorldMatrix(scene.GetRegistry(), camera),
						scene.GetRegistry().get<Camera3DComponent>(camera), aspect);
					vp = view.Projection * view.View;
					return true;
				}
			}
#endif
#if FUNKE_WITH_2D
			if (EngineModules::IsActive(EngineModule::TwoD)) {
				if (auto* camera = Camera2DComponent::GetMain()) {
					vp = camera->GetViewProjectionMatrix();
					return true;
				}
			}
#endif
			return false;
		}

		bool ProjectPointer(const glm::mat4& canvasVP, const Vec2& ndc, Vec2& canvas) {
			if (std::abs(glm::determinant(canvasVP)) < 1e-12f) return false;
			const glm::mat4 inverse = glm::inverse(canvasVP);
			glm::vec4 nearPoint = inverse * glm::vec4(ndc.x, ndc.y, 0.0f, 1.0f);
			glm::vec4 farPoint = inverse * glm::vec4(ndc.x, ndc.y, 1.0f, 1.0f);
			if (std::abs(nearPoint.w) < 1e-8f || std::abs(farPoint.w) < 1e-8f) return false;
			nearPoint /= nearPoint.w;
			farPoint /= farPoint.w;
			const glm::vec3 direction(farPoint - nearPoint);
			if (std::abs(direction.z) < 1e-8f) return false;
			const float t = -nearPoint.z / direction.z;
			if (t < 0.0f || t > 1.0f) return false;
			canvas = { nearPoint.x + t * direction.x, nearPoint.y + t * direction.y };
			return std::isfinite(canvas.x) && std::isfinite(canvas.y);
		}
	}

	namespace {
		// Set per ComputeUILayout call: the full UI surface and its safe-area part, in UI space.
		Vec2 s_ScreenMin, s_ScreenMax, s_SafeMin, s_SafeMax;

		// Edges of the parent that stop at the safe area reach the screen edge instead.
		void ExtendToScreenEdges(Vec2& parentMin, Vec2& parentMax) {
			constexpr float k_Tolerance = 0.5f;
			if (std::abs(parentMin.x - s_SafeMin.x) < k_Tolerance) parentMin.x = s_ScreenMin.x;
			if (std::abs(parentMin.y - s_SafeMin.y) < k_Tolerance) parentMin.y = s_ScreenMin.y;
			if (std::abs(parentMax.x - s_SafeMax.x) < k_Tolerance) parentMax.x = s_ScreenMax.x;
			if (std::abs(parentMax.y - s_SafeMax.y) < k_Tolerance) parentMax.y = s_ScreenMax.y;
		}


		// Width/height: SizeDelta*worldScale (parent*local); parent resolved size does NOT propagate, but world scale does.
		// Rotation: child world = parent.Rotation+LocalRotation; pivot rotated around parentPivot; ResolvedMin/Max stay axis-aligned.
				void ResolveRect(RectTransform2DComponent& rect,
			const Vec2& parentMin, const Vec2& parentMax,
			float parentRotation, const Vec2& parentScale,
			const Vec2& parentPivot)
		{
			rect.Rotation = parentRotation + rect.LocalRotation;
			rect.Scale = Vec2{ parentScale.x * rect.LocalScale.x,
			                   parentScale.y * rect.LocalScale.y };

			const Vec2 parentSize{ parentMax.x - parentMin.x, parentMax.y - parentMin.y };

			// Inverted anchors tolerated (inspector allows mid-drag inversion); use clamped local copies, preserve authored values.
			const Vec2 normMin{
				std::min(rect.AnchorMin.x, rect.AnchorMax.x),
				std::min(rect.AnchorMin.y, rect.AnchorMax.y)
			};
			const Vec2 normMax{
				std::max(rect.AnchorMin.x, rect.AnchorMax.x),
				std::max(rect.AnchorMin.y, rect.AnchorMax.y)
			};

			const Vec2 anchorBL{
				parentMin.x + parentSize.x * normMin.x,
				parentMin.y + parentSize.y * normMin.y
			};
			const Vec2 anchorTR{
				parentMin.x + parentSize.x * normMax.x,
				parentMin.y + parentSize.y * normMax.y
			};

			// finalSize = SizeDelta*worldScale: world = parent*local; parent scale must resize children too.
			const Vec2 finalSize{
				rect.FillWidth ? parentSize.x : rect.SizeDelta.x * rect.Scale.x,
				rect.FillHeight ? parentSize.y : rect.SizeDelta.y * rect.Scale.y
			};

			// Anchor centre — the reference point that AnchoredPosition
			// is offset from.
			const Vec2 anchorCenter{
				(anchorBL.x + anchorTR.x) * 0.5f,
				(anchorBL.y + anchorTR.y) * 0.5f
			};

			// Pivot world position in pre-rotation parent-local space:
			// anchor centre + AnchoredPosition scaled by parent's world
			// scale so a scaled parent moves its children proportionally.
			Vec2 pivotWorld{
				anchorCenter.x + rect.AnchoredPosition.x * parentScale.x,
				anchorCenter.y + rect.AnchoredPosition.y * parentScale.y
			};

			if (rect.FillWidth || rect.FillHeight) {
				// parentMin/Max are already world-space, so the parent's rotation is not applied a second time.
				if (rect.FillWidth) pivotWorld.x = parentMin.x + parentSize.x * rect.Pivot.x;
				if (rect.FillHeight) pivotWorld.y = parentMin.y + parentSize.y * rect.Pivot.y;
			}
			// Rotate pivotWorld around parentPivot; without this, children stay at their unrotated slot and float visually.
			else if (parentRotation != 0.0f) {
				const float c = std::cos(parentRotation);
				const float s = std::sin(parentRotation);
				const float dx = pivotWorld.x - parentPivot.x;
				const float dy = pivotWorld.y - parentPivot.y;
				pivotWorld = {
					parentPivot.x + c * dx - s * dy,
					parentPivot.y + s * dx + c * dy
				};
			}

			const Vec2 bottomLeft{
				pivotWorld.x - finalSize.x * rect.Pivot.x,
				pivotWorld.y - finalSize.y * rect.Pivot.y
			};
			const Vec2 topRight{
				bottomLeft.x + finalSize.x,
				bottomLeft.y + finalSize.y
			};

			rect.ResolvedMin = bottomLeft;
			rect.ResolvedMax = topRight;
			rect.ResolvedPivot = pivotWorld;
			rect.ResolvedValid = true;
		}

		std::vector<EntityHandle> CollectLaidOutChildren(entt::registry& registry, EntityHandle entity) {
			std::vector<EntityHandle> out;
			if (auto* hierarchy = registry.try_get<HierarchyComponent>(entity)) {
				out.reserve(hierarchy->Children.size());
				for (EntityHandle child : hierarchy->Children) {
					if (!registry.valid(child)) continue;
					if (!registry.all_of<RectTransform2DComponent>(child)) continue;
					if (registry.all_of<DisabledTag>(child)) continue;
					out.push_back(child);
				}
			}
			return out;
		}

		// Divides by parentScale before storing so ResolveRect's multiply doesn't double-scale child dimensions.
				void PinChildToTopLeft(RectTransform2DComponent& rect,
			float xLeft, float yTop, float width, float height, float parentScale,
			bool controlWidth = true, bool controlHeight = true, bool useScaleWidth = false, bool useScaleHeight = false)
		{
			const float invScale = parentScale != 0.0f ? 1.0f / parentScale : 1.0f;
			rect.AnchorMin = Vec2{ 0.0f, 1.0f };
			rect.AnchorMax = Vec2{ 0.0f, 1.0f };
			rect.Pivot     = Vec2{ 0.0f, 1.0f };
			rect.AnchoredPosition = Vec2{ xLeft * invScale, -yTop * invScale };
			const float sx = useScaleWidth ? std::abs(rect.LocalScale.x) : 1.0f;
			const float sy = useScaleHeight ? std::abs(rect.LocalScale.y) : 1.0f;
			if (controlWidth && sx > 1e-6f) rect.SizeDelta.x = width * invScale / sx;
			if (controlHeight && sy > 1e-6f) rect.SizeDelta.y = height * invScale / sy;
		}

		// Rewrites child anchors/positions for one row; Padding/Spacing are scaled by parentWorldScale to match resolved frame units.
				void ApplyHorizontalLayout(entt::registry& registry, EntityHandle entity,
			const HorizontalLayoutGroupComponent& layout, const Vec2& parentMin, const Vec2& parentMax,
			float parentWorldScale)
		{
			auto children = CollectLaidOutChildren(registry, entity);
			if (children.empty()) return;
			if (layout.ReverseArrangement) std::reverse(children.begin(), children.end());

			const float s = parentWorldScale;
			const float frameWidth  = (parentMax.x - parentMin.x) - (layout.PaddingLeft + layout.PaddingRight) * s;
			const float frameHeight = (parentMax.y - parentMin.y) - (layout.PaddingTop  + layout.PaddingBottom) * s;
			const float frameLeft   = layout.PaddingLeft * s;
			const float frameTop    = layout.PaddingTop  * s;
			if (frameWidth <= 0.0f || frameHeight <= 0.0f) return;

			const int n = static_cast<int>(children.size());
			const float totalSpacing = layout.Spacing * s * static_cast<float>(std::max(0, n - 1));

			const bool equalSlots = layout.ControlChildWidth && layout.ChildForceExpandWidth;
			std::vector<float> widths(n);
			float sumWidth = 0.0f;
			if (equalSlots) {
				const float slot = (frameWidth - totalSpacing) / static_cast<float>(n);
				for (float& w : widths) { w = std::max(0.0f, slot); sumWidth += w; }
			}
			else {
				for (int i = 0; i < n; ++i) {
					const auto& cr = registry.get<RectTransform2DComponent>(children[i]);
					// UseChildScale: fold LocalScale into the natural size so
					// a scaled-up child reserves more space along the axis.
					const float scale = layout.UseChildScaleWidth ? std::abs(cr.LocalScale.x) : 1.0f;
					widths[i] = cr.SizeDelta.x * scale * s;
					sumWidth += widths[i];
				}
			}
			const float usedWidth = sumWidth + totalSpacing;

			// Horizontal alignment of the row block inside the frame.
			float xCursor = frameLeft;
			const int alignIdx = static_cast<int>(layout.ChildAlignment);
			const int hAlign = alignIdx % 3; // 0=Left,1=Center,2=Right
			if (hAlign == 1)      xCursor = frameLeft + (frameWidth - usedWidth) * 0.5f;
			else if (hAlign == 2) xCursor = frameLeft + (frameWidth - usedWidth);

			// Vertical alignment of each child inside the row's height.
			const int vAlign = alignIdx / 3; // 0=Upper,1=Middle,2=Lower

			for (int i = 0; i < n; ++i) {
				auto& cr = registry.get<RectTransform2DComponent>(children[i]);
				float w = widths[i];
				const float heightScale = layout.UseChildScaleHeight ? std::abs(cr.LocalScale.y) : 1.0f;
				float h = layout.ControlChildHeight ? frameHeight : cr.SizeDelta.y * heightScale * s;
				if (layout.ControlChildHeight && layout.ChildForceExpandHeight) {
					h = frameHeight;
				}
				h = std::max(0.0f, h);
				float yTop = frameTop;
				if (vAlign == 1)      yTop = frameTop + (frameHeight - h) * 0.5f;
				else if (vAlign == 2) yTop = frameTop + (frameHeight - h);
				PinChildToTopLeft(cr, xCursor, yTop, w, h, s, layout.ControlChildWidth, layout.ControlChildHeight, layout.UseChildScaleWidth, layout.UseChildScaleHeight);
				xCursor += w + layout.Spacing * s;
			}
		}

		void ApplyVerticalLayout(entt::registry& registry, EntityHandle entity,
			const VerticalLayoutGroupComponent& layout, const Vec2& parentMin, const Vec2& parentMax,
			float parentWorldScale)
		{
			auto children = CollectLaidOutChildren(registry, entity);
			if (children.empty()) return;
			if (layout.ReverseArrangement) std::reverse(children.begin(), children.end());

			const float s = parentWorldScale;
			const float frameWidth  = (parentMax.x - parentMin.x) - (layout.PaddingLeft + layout.PaddingRight) * s;
			const float frameHeight = (parentMax.y - parentMin.y) - (layout.PaddingTop  + layout.PaddingBottom) * s;
			const float frameLeft   = layout.PaddingLeft * s;
			const float frameTop    = layout.PaddingTop  * s;
			if (frameWidth <= 0.0f || frameHeight <= 0.0f) return;

			const int n = static_cast<int>(children.size());
			const float totalSpacing = layout.Spacing * s * static_cast<float>(std::max(0, n - 1));

			const bool equalSlots = layout.ControlChildHeight && layout.ChildForceExpandHeight;
			std::vector<float> heights(n);
			float sumHeight = 0.0f;
			if (equalSlots) {
				const float slot = (frameHeight - totalSpacing) / static_cast<float>(n);
				for (float& h : heights) { h = std::max(0.0f, slot); sumHeight += h; }
			}
			else {
				for (int i = 0; i < n; ++i) {
					const auto& cr = registry.get<RectTransform2DComponent>(children[i]);
					const float scale = layout.UseChildScaleHeight ? std::abs(cr.LocalScale.y) : 1.0f;
					heights[i] = cr.SizeDelta.y * scale * s;
					sumHeight += heights[i];
				}
			}
			const float usedHeight = sumHeight + totalSpacing;

			float yCursor = frameTop;
			const int alignIdx = static_cast<int>(layout.ChildAlignment);
			const int vAlign = alignIdx / 3; // 0=Upper,1=Middle,2=Lower
			if (vAlign == 1)      yCursor = frameTop + (frameHeight - usedHeight) * 0.5f;
			else if (vAlign == 2) yCursor = frameTop + (frameHeight - usedHeight);

			const int hAlign = alignIdx % 3; // 0=Left,1=Center,2=Right

			for (int i = 0; i < n; ++i) {
				auto& cr = registry.get<RectTransform2DComponent>(children[i]);
				float h = heights[i];
				const float widthScale = layout.UseChildScaleWidth ? std::abs(cr.LocalScale.x) : 1.0f;
				float w = layout.ControlChildWidth ? frameWidth : cr.SizeDelta.x * widthScale * s;
				if (layout.ControlChildWidth && layout.ChildForceExpandWidth) {
					w = frameWidth;
				}
				w = std::max(0.0f, w);
				float xLeft = frameLeft;
				if (hAlign == 1)      xLeft = frameLeft + (frameWidth - w) * 0.5f;
				else if (hAlign == 2) xLeft = frameLeft + (frameWidth - w);
				PinChildToTopLeft(cr, xLeft, yCursor, w, h, s, layout.ControlChildWidth, layout.ControlChildHeight, layout.UseChildScaleWidth, layout.UseChildScaleHeight);
				yCursor += h + layout.Spacing * s;
			}
		}

		void ApplyGridLayout(entt::registry& registry, EntityHandle entity,
			const GridLayoutGroupComponent& layout, const Vec2& parentMin, const Vec2& parentMax,
			float parentWorldScale)
		{
			auto children = CollectLaidOutChildren(registry, entity);
			if (children.empty()) return;

			const float s = parentWorldScale;
			const float frameWidth  = (parentMax.x - parentMin.x) - (layout.PaddingLeft + layout.PaddingRight) * s;
			const float frameHeight = (parentMax.y - parentMin.y) - (layout.PaddingTop  + layout.PaddingBottom) * s;
			const float frameLeft   = layout.PaddingLeft * s;
			const float frameTop    = layout.PaddingTop  * s;
			if (frameWidth <= 0.0f || frameHeight <= 0.0f) return;

			const int n = static_cast<int>(children.size());
			const float cellW = std::max(1.0f, layout.CellSize.x) * s;
			const float cellH = std::max(1.0f, layout.CellSize.y) * s;
			const float spacingX = layout.Spacing.x * s;
			const float spacingY = layout.Spacing.y * s;

			// Grid capacity from the constraint (a Flexible grid holds as many cells as fit).
			int cellsX = 1;
			int cellsY = 1;
			switch (layout.Constraint) {
			case GridLayoutConstraint::FixedColumnCount:
				cellsX = std::max(1, layout.ConstraintCount);
				if (n > cellsX) cellsY = (n + cellsX - 1) / cellsX;
				break;
			case GridLayoutConstraint::FixedRowCount:
				cellsY = std::max(1, layout.ConstraintCount);
				if (n > cellsY) cellsX = (n + cellsY - 1) / cellsY;
				break;
			case GridLayoutConstraint::Flexible:
			default:
				cellsX = std::max(1, static_cast<int>(std::floor((frameWidth + spacingX + 0.001f) / (cellW + spacingX))));
				cellsY = std::max(1, static_cast<int>(std::floor((frameHeight + spacingY + 0.001f) / (cellH + spacingY))));
				break;
			}

			// Like Unity's GridLayoutGroup, alignment places the occupied cells, not the empty capacity: one
			// child in a two-column grid is centred, not pinned to the left column.
			const bool horizontal = layout.StartAxis == GridLayoutStartAxis::Horizontal;
			const int cellsPerLine = horizontal ? cellsX : cellsY;
			const int lines = (n + cellsPerLine - 1) / cellsPerLine;
			int cols = 0;
			int rows = 0;
			if (horizontal) {
				cols = std::clamp(cellsX, 1, n);
				rows = layout.Constraint == GridLayoutConstraint::FixedRowCount
					? std::min(cellsY, n) : std::clamp(cellsY, 1, lines);
			}
			else {
				rows = std::clamp(cellsY, 1, n);
				cols = layout.Constraint == GridLayoutConstraint::FixedColumnCount
					? std::min(cellsX, n) : std::clamp(cellsX, 1, lines);
			}

			const float usedWidth  = static_cast<float>(cols) * cellW + static_cast<float>(std::max(0, cols - 1)) * spacingX;
			const float usedHeight = static_cast<float>(rows) * cellH + static_cast<float>(std::max(0, rows - 1)) * spacingY;

			const int alignIdx = static_cast<int>(layout.ChildAlignment);
			const int hAlign = alignIdx % 3;
			const int vAlign = alignIdx / 3;
			float originX = frameLeft;
			float originY = frameTop;
			if (hAlign == 1)      originX = frameLeft + (frameWidth - usedWidth) * 0.5f;
			else if (hAlign == 2) originX = frameLeft + (frameWidth - usedWidth);
			if (vAlign == 1)      originY = frameTop + (frameHeight - usedHeight) * 0.5f;
			else if (vAlign == 2) originY = frameTop + (frameHeight - usedHeight);

			const bool flipX = (layout.StartCorner == GridLayoutStartCorner::UpperRight)
				|| (layout.StartCorner == GridLayoutStartCorner::LowerRight);
			const bool flipY = (layout.StartCorner == GridLayoutStartCorner::LowerLeft)
				|| (layout.StartCorner == GridLayoutStartCorner::LowerRight);

			for (int i = 0; i < n; ++i) {
				int col = 0;
				int row = 0;
				if (horizontal) {
					col = i % cellsPerLine;
					row = i / cellsPerLine;
				}
				else {
					row = i % cellsPerLine;
					col = i / cellsPerLine;
				}
				if (flipX) col = (cols - 1) - col;
				if (flipY) row = (rows - 1) - row;
				const float x = originX + static_cast<float>(col) * (cellW + spacingX);
				const float y = originY + static_cast<float>(row) * (cellH + spacingY);
				const int childIdx = layout.Reverse ? (n - 1 - i) : i;
				auto& cr = registry.get<RectTransform2DComponent>(children[childIdx]);
				PinChildToTopLeft(cr, x, y, cellW, cellH, s);
			}
		}

		// Sizes rect to the measured text when WrapMode::None; runs before ContentSizeFitter so a parent fitter sees fresh dimensions.
				void FitTextNaturalSize(entt::registry& registry, EntityHandle entity)
		{
			auto* text = registry.try_get<TextRendererComponent>(entity);
			auto* rect = registry.try_get<RectTransform2DComponent>(entity);
			if (!text || !rect) return;
			if (text->WrapMode != TextWrapMode::None) return;
			if (!text->AutoSize) return; // manual sizing: leave SizeDelta to the user

			Font* font = TextRenderer::ResolveFont(*text);
			if (!font || !font->IsLoaded()) return;

			bool richText = text->RichText;
			if (richText) {
				for (const auto& [fieldEntity, field] : registry.view<InputFieldComponent>().each()) {
					if (field.TextEntity == entity) { richText = false; break; }
				}
			}
			const Vec2 naturalAtlasPx = TextRenderer::MeasureNaturalSize(
				*font, text->GetDisplayText(), text->LetterSpacing, text->LineSpacing, richText, text->FontSize, text->Bold, text->Italic);

			const float bakedSize = font->GetPixelSize() > 0.0f
				? font->GetPixelSize()
				: text->FontSize;
			const float pxScale = bakedSize > 0.0f ? (text->FontSize / bakedSize) : 1.0f;

			rect->SizeDelta.x = naturalAtlasPx.x * pxScale;
			rect->SizeDelta.y = naturalAtlasPx.y * pxScale;
		}

		// Bottom-up pass: updates SizeDelta on fitter entities before the top-down ResolveHierarchy so layout-groups see fitted sizes.
				void FitContentSize(entt::registry& registry, EntityHandle entity)
		{
			if (auto* hierarchy = registry.try_get<HierarchyComponent>(entity)) {
				for (EntityHandle child : hierarchy->Children) {
					if (registry.valid(child)) {
						FitContentSize(registry, child);
					}
				}
			}

			FitTextNaturalSize(registry, entity);

			auto* rect = registry.try_get<RectTransform2DComponent>(entity);
			if (!rect) return;

			if (auto* csf = registry.try_get<ContentSizeFitterComponent>(entity);
				csf && (csf->HorizontalFit || csf->VerticalFit))
			{
				float minLeft = 0.0f;
				float maxRight = 0.0f;
				float minTop = 0.0f;
				float maxBottom = 0.0f;
				bool anyChild = false;
				if (auto* hierarchy = registry.try_get<HierarchyComponent>(entity)) {
					for (EntityHandle child : hierarchy->Children) {
						if (!registry.valid(child)) continue;
						if (registry.all_of<DisabledTag>(child)) continue;
						auto* childRect = registry.try_get<RectTransform2DComponent>(child);
						if (!childRect) continue;
						const float w = childRect->SizeDelta.x * childRect->LocalScale.x;
						const float h = childRect->SizeDelta.y * childRect->LocalScale.y;
						const float left   = childRect->AnchoredPosition.x - w * childRect->Pivot.x;
						const float right  = childRect->AnchoredPosition.x + w * (1.0f - childRect->Pivot.x);
						const float top    = -childRect->AnchoredPosition.y - h * (1.0f - childRect->Pivot.y);
						const float bottom = -childRect->AnchoredPosition.y + h * childRect->Pivot.y;
						minLeft   = std::min(minLeft, left);
						maxRight  = std::max(maxRight, right);
						minTop    = std::min(minTop, top);
						maxBottom = std::max(maxBottom, bottom);
						anyChild = true;
					}
				}
				if (anyChild) {
					if (csf->HorizontalFit) {
						rect->SizeDelta.x = std::max(0.0f, maxRight - minLeft) + csf->PaddingLeft + csf->PaddingRight;
					}
					if (csf->VerticalFit) {
						rect->SizeDelta.y = std::max(0.0f, maxBottom - minTop) + csf->PaddingTop + csf->PaddingBottom;
					}
				}
			}

			// WidthConstraint clamps SizeDelta.x after CSF so a fitted row can still be capped at MaxWidth.
			if (auto* wc = registry.try_get<WidthConstraintComponent>(entity)) {
				if (wc->MinWidth >= 0.0f) {
					rect->SizeDelta.x = std::max(rect->SizeDelta.x, wc->MinWidth);
				}
				if (wc->MaxWidth >= 0.0f) {
					rect->SizeDelta.x = std::min(rect->SizeDelta.x, wc->MaxWidth);
				}
			}
		}

		void ResolveHierarchy(entt::registry& registry, const WorldUI::RectPools& pools, EntityHandle entity,
			const Vec2& parentMin, const Vec2& parentMax,
			float parentRotation, const Vec2& parentScale,
			const Vec2& parentPivot, bool inWorldCanvas)
		{
			RectTransform2DComponent* rect = registry.try_get<RectTransform2DComponent>(entity);

			Vec2 childParentMin = parentMin;
			Vec2 childParentMax = parentMax;
			float childParentRotation = parentRotation;
			Vec2 childParentScale = parentScale;
			Vec2 childParentPivot = parentPivot;

			if (rect) {
				const bool worldRoot = pools.IsWorldRoot(entity);
				inWorldCanvas = inWorldCanvas || worldRoot;
				Vec2 resolveMin = parentMin;
				Vec2 resolveMax = parentMax;
				if (worldRoot) {
					resolveMin = { -rect->SizeDelta.x * 0.5f, -rect->SizeDelta.y * 0.5f };
					resolveMax = { rect->SizeDelta.x * 0.5f, rect->SizeDelta.y * 0.5f };
					parentRotation = 0.0f;
				}
				else if (rect->IgnoreSafeArea && !inWorldCanvas)
					ExtendToScreenEdges(resolveMin, resolveMax);
				ResolveRect(*rect, resolveMin, resolveMax, parentRotation,
					worldRoot ? Vec2{ 1.0f, 1.0f } : parentScale, worldRoot ? Vec2{} : parentPivot);
				childParentMin = rect->ResolvedMin;
				childParentMax = rect->ResolvedMax;
				childParentRotation = rect->Rotation;
				childParentScale = rect->Scale;
				childParentPivot = rect->ResolvedPivot;

				// Apply layout-group rewrites AFTER parent resolves but BEFORE children, so rewritten anchors/sizes propagate.
				const float layoutScale = childParentScale.x;
				if (auto* h = registry.try_get<HorizontalLayoutGroupComponent>(entity)) {
					ApplyHorizontalLayout(registry, entity, *h, childParentMin, childParentMax, layoutScale);
				}
				else if (auto* v = registry.try_get<VerticalLayoutGroupComponent>(entity)) {
					ApplyVerticalLayout(registry, entity, *v, childParentMin, childParentMax, layoutScale);
				}
				else if (auto* g = registry.try_get<GridLayoutGroupComponent>(entity)) {
					ApplyGridLayout(registry, entity, *g, childParentMin, childParentMax, layoutScale);
				}
			}

			if (auto* hierarchy = registry.try_get<HierarchyComponent>(entity)) {
				for (EntityHandle child : hierarchy->Children) {
					if (registry.valid(child)) {
						ResolveHierarchy(registry, pools, child,
							childParentMin, childParentMax,
							childParentRotation, childParentScale,
							childParentPivot, inWorldCanvas);
					}
				}
			}
		}

		uint64_t s_UILayoutEpoch = 1;

		auto LayoutKey(const RectTransform2DComponent& c) {
			return std::tie(c.AnchorMin, c.AnchorMax, c.Pivot, c.AnchoredPosition, c.SizeDelta,
				c.LocalRotation, c.LocalScale, c.IgnoreSafeArea, c.FillWidth, c.FillHeight,
				c.Rotation, c.Scale, c.ResolvedMin, c.ResolvedMax, c.ResolvedPivot, c.ResolvedValid);
		}

		auto LayoutKey(const ContentSizeFitterComponent& c) {
			return std::tie(c.HorizontalFit, c.VerticalFit, c.PaddingLeft, c.PaddingRight, c.PaddingTop, c.PaddingBottom);
		}

		template<class T>
		auto LinearLayoutKey(const T& c) {
			return std::tie(c.PaddingLeft, c.PaddingRight, c.PaddingTop, c.PaddingBottom, c.Spacing,
				c.ChildAlignment, c.ReverseArrangement, c.ControlChildWidth, c.ControlChildHeight,
				c.UseChildScaleWidth, c.UseChildScaleHeight, c.ChildForceExpandWidth, c.ChildForceExpandHeight);
		}

		auto LayoutKey(const HorizontalLayoutGroupComponent& c) { return LinearLayoutKey(c); }
		auto LayoutKey(const VerticalLayoutGroupComponent& c) { return LinearLayoutKey(c); }

		auto LayoutKey(const GridLayoutGroupComponent& c) {
			return std::tie(c.PaddingLeft, c.PaddingRight, c.PaddingTop, c.PaddingBottom, c.CellSize,
				c.Spacing, c.StartCorner, c.StartAxis, c.ChildAlignment, c.Constraint, c.ConstraintCount, c.Reverse);
		}

		auto LayoutKey(const WidthConstraintComponent& c) { return std::tie(c.MinWidth, c.MaxWidth); }

		auto LayoutKey(const TextRendererComponent& c) {
			return std::tie(c.GetDisplayText(), c.FontAssetId, c.FontSize, c.LetterSpacing, c.LineSpacing, c.WrapMode, c.AutoSize,
				c.RichText, c.Bold, c.Italic);
		}

		template<class T>
		struct LayoutPoolSnapshot {
			std::vector<std::pair<EntityHandle, T>> Items;

			static auto View(entt::registry& registry) {
				if constexpr (std::is_same_v<T, RectTransform2DComponent>) return registry.view<T>();
				else return registry.view<T, RectTransform2DComponent>();
			}

			static bool Relevant(const T& component) {
				if constexpr (std::is_same_v<T, TextRendererComponent>) return component.AutoSize && component.WrapMode == TextWrapMode::None;
				else return true;
			}

			bool Matches(entt::registry& registry) const {
				const auto view = View(registry);
				size_t index = 0;
				for (EntityHandle entity : view) {
					const auto& component = view.template get<T>(entity);
					if (!Relevant(component)) continue;
					if (index == Items.size()) return false;
					const auto& previous = Items[index++];
					if (previous.first != entity || LayoutKey(previous.second) != LayoutKey(component)) return false;
				}
				return index == Items.size();
			}

			void Capture(entt::registry& registry) {
				const auto view = View(registry);
				size_t index = 0;
				for (EntityHandle entity : view) {
					const auto& component = view.template get<T>(entity);
					if (!Relevant(component)) continue;
					if (index == Items.size()) Items.emplace_back();
					auto& previous = Items[index++];
					previous.first = entity;
					previous.second = component;
				}
				Items.resize(index);
			}
		};

		struct LayoutInputs {
			struct HierarchyInput {
				EntityHandle Entity = entt::null;
				bool HasHierarchy = false;
				EntityHandle Parent = entt::null;
				std::vector<EntityHandle> Children;
			};
			LayoutPoolSnapshot<RectTransform2DComponent> Rects;
			LayoutPoolSnapshot<ContentSizeFitterComponent> Fitters;
			LayoutPoolSnapshot<HorizontalLayoutGroupComponent> Horizontal;
			LayoutPoolSnapshot<VerticalLayoutGroupComponent> Vertical;
			LayoutPoolSnapshot<GridLayoutGroupComponent> Grid;
			LayoutPoolSnapshot<WidthConstraintComponent> Widths;
			LayoutPoolSnapshot<TextRendererComponent> Text;
			std::vector<HierarchyInput> Hierarchies;
			std::vector<uint8_t> RectFlags;
			entt::dense_set<EntityHandle> Visited;
			std::vector<uint8_t> VisitedSlots;
			uint64_t Revision = 0;
			bool Settled = false;

			bool Matches(entt::registry& registry, const WorldUI::RectPools& pools) const {
				if (!Rects.Matches(registry) || !Fitters.Matches(registry) || !Horizontal.Matches(registry)
					|| !Vertical.Matches(registry) || !Grid.Matches(registry) || !Widths.Matches(registry) || !Text.Matches(registry)) return false;
				for (size_t i = 0; i < Rects.Items.size(); ++i)
					if (RectFlags[i] != pools.Flags(Rects.Items[i].first)) return false;
				for (const auto& previous : Hierarchies) {
					if (!registry.valid(previous.Entity)) return false;
					const auto* current = registry.try_get<HierarchyComponent>(previous.Entity);
					if (previous.HasHierarchy != (current != nullptr)) return false;
					if (current && (previous.Parent != current->Parent || previous.Children != current->Children)) return false;
				}
				return true;
			}

			void Capture(entt::registry& registry, const WorldUI::RectPools& pools) {
				Rects.Capture(registry);
				Fitters.Capture(registry);
				Horizontal.Capture(registry);
				Vertical.Capture(registry);
				Grid.Capture(registry);
				Widths.Capture(registry);
				Text.Capture(registry);
				RectFlags.resize(Rects.Items.size());
				size_t hierarchyCount = 0;
				const auto captureHierarchy = [&](auto visit) {
					for (size_t i = 0; i < Rects.Items.size(); ++i) {
						EntityHandle entity = Rects.Items[i].first;
						RectFlags[i] = pools.Flags(entity);
						for (int depth = 0; depth < 1024 && registry.valid(entity) && visit(entity); ++depth) {
							if (hierarchyCount == Hierarchies.size()) Hierarchies.emplace_back();
							auto& input = Hierarchies[hierarchyCount++];
							input.Entity = entity;
							const auto* hierarchy = registry.try_get<HierarchyComponent>(entity);
							input.HasHierarchy = hierarchy != nullptr;
							input.Parent = hierarchy ? hierarchy->Parent : entt::null;
							if (hierarchy) input.Children = hierarchy->Children;
							else input.Children.clear();
							entity = input.Parent;
						}
					}
				};
				static const bool reuseVisits = [] {
					const char* reference = std::getenv("FUNKE_REFERENCE_LAYOUT_VISITS");
					return !reference || std::string_view(reference) != "1";
				}();
				// Index live entities directly when the UI is dense. Keep sparse scenes
				// proportional to the UI size even if they contain many unrelated entities.
				const auto live = registry.view<entt::entity>().size();
				if (reuseVisits && live <= 4 * Rects.Items.size()) {
					const auto& entities = registry.storage<entt::entity>();
					VisitedSlots.assign(live, 0);
					captureHierarchy([&](EntityHandle entity) {
						auto& slot = VisitedSlots[entities.index(entity)];
						if (slot) return false;
						slot = 1;
						return true;
					});
				}
				else if (reuseVisits) {
					Visited.clear();
					Visited.reserve(Rects.Items.size());
					captureHierarchy([&](EntityHandle entity) { return Visited.insert(entity).second; });
				}
				else {
					std::unordered_set<EntityHandle> visited;
					visited.reserve(Rects.Items.size());
					captureHierarchy([&](EntityHandle entity) { return visited.insert(entity).second; });
				}
				Hierarchies.resize(hierarchyCount);
				++Revision;
			}
		};

		// Inputs a layout pass depends on besides the entities themselves; stored in the registry context.
		struct UILayoutStamp {
			uint64_t Epoch = 0;
			uint64_t DefaultFontAssetId = 0;
			int Width = 0, Height = 0;
			float InsetLeft = 0.0f, InsetRight = 0.0f, InsetTop = 0.0f, InsetBottom = 0.0f;
			float UIScale = 0.0f;

			bool operator==(const UILayoutStamp&) const = default;
		};

		void LayoutScene(Scene& scene);

	} // namespace

	void InvalidateUILayout() {
		++s_UILayoutEpoch;
	}

	void ComputeUILayout(Scene& scene) {
		LayoutScene(scene);
	}

	void UpdateUILayout(Scene& scene) {
		LayoutScene(scene);
	}

	uint64_t GetUILayoutRevision(const Scene& scene) {
		const auto* inputs = scene.GetRegistry().ctx().find<LayoutInputs>();
		return inputs ? inputs->Revision : 0;
	}

	namespace {

	void LayoutScene(Scene& scene) {
		entt::registry& registry = scene.GetRegistry();
		if (registry.view<RectTransform2DComponent>().size() == 0) {
			return;
		}

		// Use window viewport (not camera): UIRegion overrides with panel rect in editor mode so layout matches the visible sub-panel.
		const Window::UIRegion uiRegion = Window::GetUIRegion();
		int vpW = 0;
		int vpH = 0;
		if (uiRegion.IsActive()) {
			vpW = uiRegion.Width;
			vpH = uiRegion.Height;
		}
		else {
			Window* window = Application::GetWindow();
			Viewport* vp = window ? Window::GetMainViewport() : nullptr;
			if (!vp || vp->GetWidth() <= 0 || vp->GetHeight() <= 0) {
				return;
			}
			vpW = vp->GetWidth();
			vpH = vp->GetHeight();
		}

		const float halfW = static_cast<float>(vpW) * 0.5f;
		const float halfH = static_cast<float>(vpH) * 0.5f;
		const Vec2 windowMin{ -halfW, -halfH };
		const Vec2 windowMax{ +halfW, +halfH };
		// UI space is y-up, so the top inset lowers the max edge.
		const Window::SafeAreaInsets insets = Window::GetSafeAreaInsets();
		s_ScreenMin = windowMin;
		s_ScreenMax = windowMax;
		s_SafeMin = Vec2{ windowMin.x + insets.Left, windowMin.y + insets.Bottom };
		s_SafeMax = Vec2{ windowMax.x - insets.Right, windowMax.y - insets.Top };

		// Scaled against the safe area so Fit keeps the reference resolution clear of notches too.
		const FunkeProject* project = ProjectManager::GetCurrentProject();
		const float uiScale = project
			? project->ComputeUIScale(s_SafeMax.x - s_SafeMin.x, s_SafeMax.y - s_SafeMin.y)
			: 1.0f;

		const UILayoutStamp stamp{ s_UILayoutEpoch, project ? project->DefaultFontAssetId : 0, vpW, vpH,
			insets.Left, insets.Right, insets.Top, insets.Bottom, uiScale };
		auto* inputs = registry.ctx().find<LayoutInputs>();
		const auto* last = registry.ctx().find<UILayoutStamp>();
		const WorldUI::RectPools pools{ registry };
		const bool inputsMatch = last && *last == stamp && inputs && inputs->Matches(registry, pools);
		if (inputsMatch && inputs->Settled) return;
		registry.ctx().insert_or_assign(stamp);

		auto rectView = registry.view<RectTransform2DComponent>();
		// Root = no RectTransform anywhere above. ResolveHierarchy recurses through plain (rect-less) entities,
		// so a rect under a plain child of a UI rect is already resolved there; treating it as a root too laid it
		// out twice, with the EnTT pool order deciding which result won.
		auto isUIRoot = [&](EntityHandle entity) {
			EntityHandle current = entity;
			for (int depth = 0; depth < 1024; ++depth) {
				const HierarchyComponent* hierarchy = registry.try_get<HierarchyComponent>(current);
				if (!hierarchy || hierarchy->Parent == entt::null || !registry.valid(hierarchy->Parent)) return true;
				if (registry.all_of<RectTransform2DComponent>(hierarchy->Parent)) return false;
				current = hierarchy->Parent;
			}
			return true;
		};

		thread_local std::vector<EntityHandle> t_Roots;
		t_Roots.clear();
		for (auto [entity, rect] : rectView.each()) {
			rect.ResolvedValid = false;
			if (isUIRoot(entity)) t_Roots.push_back(entity);
		}

		// Only these three component types can write SizeDelta in the bottom-up pass.
		if (!registry.view<ContentSizeFitterComponent>().empty() || !registry.view<WidthConstraintComponent>().empty()
			|| !registry.view<TextRendererComponent>().empty()) {
			for (EntityHandle entity : t_Roots) {
				FitContentSize(registry, entity);
			}
		}

		const Vec2 windowCenter{
			(windowMin.x + windowMax.x) * 0.5f,
			(windowMin.y + windowMax.y) * 0.5f
		};
		for (EntityHandle entity : t_Roots) {
			// parentPivot=windowCenter so root rotation pivots at screen center; parentScale=uiScale propagates reference-res scaling.
			ResolveHierarchy(registry, pools, entity, s_SafeMin, s_SafeMax, 0.0f, Vec2{ uiScale, uiScale }, windowCenter, false);
		}
		if (!inputs) inputs = &registry.ctx().emplace<LayoutInputs>();
		// Fitters can feed layout-written child positions back into the next pass.
		const bool settled = inputsMatch && inputs->Matches(registry, pools);
		// Layout groups rewrite authored rect fields; snapshot the resulting state, not the inputs before layout.
		inputs->Capture(registry, pools);
		inputs->Settled = settled || inputs->Fitters.Items.empty()
			|| (inputs->Horizontal.Items.empty() && inputs->Vertical.Items.empty() && inputs->Grid.Items.empty());
	}

	} // namespace

	void UILayoutSystem::Update(Scene& scene) {
		if (scene.GetRegistry().view<RectTransform2DComponent>().size() == 0) return;
		// Scope after the gate — non-zero readings prove the gate fired and
		// ComputeUILayout actually ran. Stays 0.0 in scenes with no UI.
		FUNKE_PROFILE_SCOPE("UILayout");
		UpdateUILayout(scene);
	}

}
