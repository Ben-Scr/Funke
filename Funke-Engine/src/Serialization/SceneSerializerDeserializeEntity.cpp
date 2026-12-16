#include "pch.hpp"
#include "Serialization/SceneSerializer.hpp"
#include "Serialization/SceneSerializerDeserializeInternal.hpp"
#include "Serialization/SceneSerializerShared.hpp"
#include "Serialization/EntityReferenceSerialization.hpp"
#include "Scene/Scene.hpp"
#include "Components/General/NameComponent.hpp"
#if FUNKE_WITH_2D
#include "Components/General/Transform2DComponent.hpp"
#endif
#include "Components/Graphics/TextRendererComponent.hpp"
#if FUNKE_WITH_PHYSICS2D
#include "Components/Physics/Rigidbody2DComponent.hpp"
#include "Components/Physics/BoxCollider2DComponent.hpp"
#include "Components/Physics/CircleCollider2DComponent.hpp"
#include "Components/Physics/PolygonCollider2DComponent.hpp"
#endif
#include "Components/General/RectTransform2DComponent.hpp"
#include "Components/General/PrefabInstanceComponent.hpp"
#include "Components/Graphics/ImageComponent.hpp"
#include "Components/General/UUIDComponent.hpp"
#include "Scene/Entity.hpp"
#include "Components/Tags.hpp"
#include "Scripting/ScriptComponent.hpp"
#include "Scripting/ScriptEngine.hpp"
#include "Graphics/TextureManager.hpp"
#include "Physics/PhysicsTypes.hpp"
#include "Core/Application.hpp"
#include "Core/EngineModules.hpp"
#include "Scene/SceneManager.hpp"
#include "Scene/ComponentRegistry.hpp"
#include "Scene/ComponentInfo.hpp"

#include <algorithm>
#include <atomic>
#include <charconv>
#include <cmath>
#include <exception>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <typeindex>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace Funke {
	using namespace SceneSerializerShared;
	using namespace SceneSerializerInternal;
	using Detail::RemoveObjectMember;

#if FUNKE_WITH_PHYSICS2D
	namespace {
		// "points" is path 0; "paths" holds further paths as flat [x0, y0, x1, y1, ...] arrays.
		void ReadPolygonColliderPaths(const Json::Value& value, PolygonCollider2DComponent& collider, Scene& scene) {
			constexpr std::size_t k_MaxPoints = static_cast<std::size_t>(PolygonCollider2DComponent::k_MaxPathPoints);
			std::vector<std::vector<Vec2>> paths;
			if (const Json::Value* pointsArr = value.FindMember("points"); pointsArr && pointsArr->IsArray()) {
				const auto& arr = pointsArr->GetArray();
				if (arr.size() > k_MaxPoints) {
					FNK_CORE_WARN_TAG("Serialization", "Polygon collider point count {} exceeds max {}; truncating", arr.size(), k_MaxPoints);
				}
				const std::size_t take = std::min(arr.size(), k_MaxPoints);
				std::vector<Vec2> points;
				points.reserve(take);
				for (std::size_t i = 0; i < take; ++i) {
					points.push_back(Vec2{ SceneSerializerShared::GetFloatMember(arr[i], "x", 0.0f), SceneSerializerShared::GetFloatMember(arr[i], "y", 0.0f) });
				}
				if (!points.empty()) paths.push_back(std::move(points));
			}
			if (const Json::Value* pathsArr = value.FindMember("paths"); pathsArr && pathsArr->IsArray() && !paths.empty()) {
				for (const Json::Value& flat : pathsArr->GetArray()) {
					if (!flat.IsArray()) continue;
					if (paths.size() >= static_cast<std::size_t>(PolygonCollider2DComponent::k_MaxPaths)) break;
					const auto& coords = flat.GetArray();
					const std::size_t count = std::min(coords.size() / 2, k_MaxPoints);
					std::vector<Vec2> path;
					path.reserve(count);
					for (std::size_t i = 0; i < count; ++i) {
						path.push_back(Vec2{ static_cast<float>(coords[i * 2].AsDoubleOr(0.0)), static_cast<float>(coords[i * 2 + 1].AsDoubleOr(0.0)) });
					}
					paths.push_back(std::move(path));
				}
			}
			if (!paths.empty()) collider.SetPaths(paths, scene);
		}
	}
#endif

	namespace {
		// Absent keys mean a Simple image with the standard shader (files from before 9-slice and materials).
		void ReadImageSlicingAndMaterial(const Value& imageValue, ImageComponent& image) {
			image.Material = GetUInt64Member(imageValue, "materialAsset", 0);
			const int type = GetIntMember(imageValue, "imageType", 0);
			image.Type = type == static_cast<int>(ImageType::Sliced) || type == static_cast<int>(ImageType::Tiled)
				? static_cast<ImageType>(type) : ImageType::Simple;
			float border[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
			if (const Value* values = GetArrayMember(imageValue, "border")) {
				const auto& items = values->GetArray();
				for (size_t i = 0; i < items.size() && i < 4; ++i) {
					border[i] = std::max(static_cast<float>(items[i].AsDoubleOr(0.0)), 0.0f);
				}
			}
			image.BorderLeft = border[0];
			image.BorderBottom = border[1];
			image.BorderRight = border[2];
			image.BorderTop = border[3];
			image.BorderScale = std::max(GetFloatMember(imageValue, "borderScale", 1.0f), 0.0f);
		}

#if FUNKE_WITH_2D
		// BoxCollider2D size: prefer the exact local size written since localSizeX/Y were
		// added. Legacy files only carry world-scaled scaleX/Y, which must be divided by the
		// entity's world scale — but during a full scene load parenting isn't wired yet, so
		// transform.Scale is still the *local* scale and a child of a scaled parent used to
		// grow by the parent's scale on every save/load cycle.
		Vec2 ReadBoxColliderLocalSize(const Value& colliderValue, const Transform2DComponent& transform) {
			if (colliderValue.FindMember("localSizeX") && colliderValue.FindMember("localSizeY")) {
				return {
					GetFloatMember(colliderValue, "localSizeX", 1.0f),
					GetFloatMember(colliderValue, "localSizeY", 1.0f)
				};
			}

			const Vec2 savedScale{
				GetFloatMember(colliderValue, "scaleX", transform.Scale.x),
				GetFloatMember(colliderValue, "scaleY", transform.Scale.y)
			};
			Vec2 localScale{ 1.0f, 1.0f };
			if (std::fabs(transform.Scale.x) > k_MinScaleAxis) {
				localScale.x = savedScale.x / transform.Scale.x;
			}
			if (std::fabs(transform.Scale.y) > k_MinScaleAxis) {
				localScale.y = savedScale.y / transform.Scale.y;
			}
			return localScale;
		}
#endif

		// Destroys the in-progress entity if construction throws before Commit(); prevents half-baked orphans.
		class EntityRollbackGuard {
		public:
			EntityRollbackGuard(Scene& scene, EntityHandle entity, bool wasDirty, bool wasUiDirty)
				: m_Scene(&scene), m_Entity(entity),
				m_FixupStart(scene.GetPendingEntityRefFixupCount()),
				m_WasDirty(wasDirty), m_WasUiDirty(wasUiDirty) {}
			~EntityRollbackGuard() noexcept {
				if (m_Committed) return;
				if (m_Entity == entt::null) return;
				try {
					m_Scene->DiscardPendingEntityRefFixupsFrom(m_FixupStart);
					if (m_Scene && m_Scene->GetRegistry().valid(m_Entity)) {
						if (m_Scene->GetRegistry().all_of<UUIDComponent>(m_Entity)) {
							m_Scene->GetRegistry().get<UUIDComponent>(m_Entity).Id = UUID(0);
						}
						m_Scene->DestroyEntity(m_Entity);
					}
				}
				catch (...) {}
				if (m_WasDirty) m_Scene->MarkDirty(); else m_Scene->ClearDirty();
				if (m_WasUiDirty) m_Scene->MarkUIDirty(); else m_Scene->ClearUIDirty();
			}
			EntityRollbackGuard(const EntityRollbackGuard&) = delete;
			EntityRollbackGuard& operator=(const EntityRollbackGuard&) = delete;
			void Commit() { m_Committed = true; }
		private:
			Scene*       m_Scene = nullptr;
			EntityHandle m_Entity = entt::null;
			std::size_t  m_FixupStart = 0;
			bool         m_WasDirty = false;
			bool         m_WasUiDirty = false;
			bool         m_Committed = false;
		};

		void ReadTextEffects(const Value& textValue, TextRendererComponent& text) {
			const TextRendererComponent d;
			text.OutlineWidth = std::max(GetFloatMember(textValue, "outlineWidth", d.OutlineWidth), 0.0f);
			text.OutlineColor = Color{
				GetFloatMember(textValue, "outlineR", d.OutlineColor.r), GetFloatMember(textValue, "outlineG", d.OutlineColor.g),
				GetFloatMember(textValue, "outlineB", d.OutlineColor.b), GetFloatMember(textValue, "outlineA", d.OutlineColor.a) };
			text.ShadowOffset = Vec2{
				GetFloatMember(textValue, "shadowX", d.ShadowOffset.x), GetFloatMember(textValue, "shadowY", d.ShadowOffset.y) };
			text.ShadowColor = Color{
				GetFloatMember(textValue, "shadowR", d.ShadowColor.r), GetFloatMember(textValue, "shadowG", d.ShadowColor.g),
				GetFloatMember(textValue, "shadowB", d.ShadowColor.b), GetFloatMember(textValue, "shadowA", d.ShadowColor.a) };
		}

		// A script field that stores entity ids, so a clone or prefab instance retargets them onto its own entities.
		struct ScriptEntityRefField {
			std::string Key;
			bool List = false;    // List<T> / T[]: '\n'-marked elements
			bool BareIds = false; // "<id>" refs (Entity) besides "<id>:<Component>" ones
			// Object lists: per inner field 0 = no ref, 1 = entity, 2 = component.
			std::vector<uint8_t> ObjectFieldRefs;
		};

		// The list codec of ScriptInstanceManager.EncodeListString / DecodeListString, byte for byte.
		std::vector<std::string> DecodeScriptFieldList(std::string_view text) {
			std::vector<std::string> items;
			if (text.empty()) return items;
			std::string current;
			for (std::size_t i = text[0] == '\n' ? 1 : 0; i < text.size(); ++i) {
				const char c = text[i];
				if (c == '\\' && i + 1 < text.size() && (text[i + 1] == 'n' || text[i + 1] == '\\')) {
					current += text[++i] == 'n' ? '\n' : '\\';
					continue;
				}
				if (c == '\n') {
					items.push_back(std::move(current));
					current.clear();
					continue;
				}
				current += c;
			}
			items.push_back(std::move(current));
			return items;
		}

		std::string EncodeScriptFieldList(const std::vector<std::string>& items) {
			std::string out;
			for (const std::string& item : items) {
				out += '\n';
				for (const char c : item) {
					if (c == '\\') out += "\\\\";
					else if (c == '\n') out += "\\n";
					else out += c;
				}
			}
			return out;
		}

		// "<id>:<Component>" always, a bare "<id>" only when bareIds; "0" and "prefab:<guid>" (an asset) stay.
		template <typename Translate>
		bool RemapScriptEntityRef(Translate translate, std::string& value, bool bareIds) {
			if (value.empty() || value == "0" || value.rfind("prefab:", 0) == 0) return false;
			const std::size_t colon = value.find(':');
			if (colon == std::string::npos && !bareIds) return false;
			const std::string_view idPart = std::string_view(value).substr(0, colon);
			uint64_t id = 0;
			const auto [end, ec] = std::from_chars(idPart.data(), idPart.data() + idPart.size(), id);
			if (ec != std::errc{} || end != idPart.data() + idPart.size() || id == 0) return false;
			const uint64_t mapped = translate(id);
			if (mapped == id) return false;
			value = std::to_string(mapped) + (colon == std::string::npos ? std::string() : value.substr(colon));
			return true;
		}

		template <typename Translate>
		void RemapScriptEntityRefField(Translate translate, const ScriptEntityRefField& field, std::string& value) {
			if (!field.List) {
				RemapScriptEntityRef(translate, value, field.BareIds);
				return;
			}
			std::vector<std::string> items = DecodeScriptFieldList(value);
			bool changed = false;
			for (std::string& item : items) {
				if (field.ObjectFieldRefs.empty()) {
					changed |= RemapScriptEntityRef(translate, item, field.BareIds);
					continue;
				}
				std::vector<std::string> inner = DecodeScriptFieldList(item);
				bool innerChanged = false;
				for (std::size_t i = 0; i < inner.size() && i < field.ObjectFieldRefs.size(); ++i) {
					if (field.ObjectFieldRefs[i] != 0) {
						innerChanged |= RemapScriptEntityRef(translate, inner[i], field.ObjectFieldRefs[i] == 1);
					}
				}
				if (innerChanged) {
					item = EncodeScriptFieldList(inner);
					changed = true;
				}
			}
			if (changed) value = EncodeScriptFieldList(items);
		}

		// Null when the stored value can hold no entity ref. Lists need "type": "list"; a bare id needs an
		// entity type ("entity", or "itemType": "entity" for a list) since a plain number looks the same.
		std::optional<ScriptEntityRefField> DescribeScriptEntityRefField(const Value& fieldValue,
			const std::string& key, const std::string& stored) {
			if (stored.empty() || stored == "0" || stored.rfind("prefab:", 0) == 0) return std::nullopt;
			ScriptEntityRefField field;
			field.Key = key;
			const std::string type = GetStringMember(fieldValue, "type");
			if (type == "list") {
				field.List = true;
				const std::string itemType = GetStringMember(fieldValue, "itemType");
				if (itemType == "object") {
					const Value* itemFields = fieldValue.FindMember("itemFields");
					if (!itemFields || !itemFields->IsArray()) return std::nullopt;
					bool anyRef = false;
					for (const Value& itemField : itemFields->GetArray()) {
						const std::string itemFieldType = itemField.IsObject() ? GetStringMember(itemField, "type") : std::string();
						const uint8_t kind = itemFieldType == "entity" ? 1 : itemFieldType.rfind("component:", 0) == 0 ? 2 : 0;
						anyRef |= kind != 0;
						field.ObjectFieldRefs.push_back(kind);
					}
					return anyRef ? std::optional(std::move(field)) : std::nullopt;
				}
				// Without an itemType only "<id>:<Component>" elements are recognizable.
				if (!itemType.empty() && itemType != "entity" && itemType.rfind("component:", 0) != 0) return std::nullopt;
				field.BareIds = itemType == "entity";
				return field;
			}
			const std::size_t colon = stored.find(':');
			if (colon == std::string::npos) {
				if (type != "entity") return std::nullopt;
				field.BareIds = true;
				return field;
			}
			const std::string_view idPart = std::string_view(stored).substr(0, colon);
			if (idPart.empty() || idPart.find_first_not_of("0123456789") != std::string_view::npos) return std::nullopt;
			return field;
		}
	}

	namespace Detail {
		void RemapWrittenScriptEntityReferences(Value& fieldsByClass) {
			for (auto& [className, rows] : fieldsByClass.GetObject()) {
				if (!rows.IsArray()) continue;
				for (auto& row : rows.GetArray()) {
					std::string stored = GetStringMember(row, "value");
					if (auto field = DescribeScriptEntityRefField(row, {}, stored)) {
						RemapScriptEntityRefField(MapWrittenEntityReference, *field, stored);
						row.AddMember("value", Value(std::move(stored)));
					}
				}
			}
		}
	}

	EntityHandle SceneSerializer::DeserializeEntity(Scene& scene, const Json::Value& entityValue) {
		if (!entityValue.IsObject()) {
			return entt::null;
		}

		const std::string originText = GetStringMember(entityValue, "Origin", "Scene");
		EntityOrigin origin = EntityOriginFromString(originText);
		if (origin == EntityOrigin::Runtime) {
			// Returning null here fails the whole scene load; keep the entity as scene content instead.
			FNK_CORE_WARN_TAG("SceneSerializer", "Entity has unsupported Origin '{}'; loading it as a scene entity", originText);
			origin = EntityOrigin::Scene;
		}

		try {
			if (origin == EntityOrigin::Prefab) {
				return DeserializePrefabInstance(scene, entityValue);
			}
			return DeserializeFullEntity(scene, entityValue, EntityOrigin::Scene);
		}
		catch (const std::exception& e) {
			FNK_CORE_ERROR_TAG("SceneSerializer",
				"DeserializeEntity threw, partial entity rolled back by inner guard: {}", e.what());
			return entt::null;
		}
		catch (...) {
			FNK_CORE_ERROR_TAG("SceneSerializer",
				"DeserializeEntity threw unknown exception, partial entity rolled back by inner guard");
			return entt::null;
		}
	}

	namespace {
		// Data is kept so nothing is lost; the warning tells the user why those entities look inert.
		void WarnInactiveModuleComponent(const ComponentInfo& info) {
			static std::atomic<bool> s_Warned[std::size(k_AllEngineModules)];
			if (s_Warned[static_cast<size_t>(*info.engineModule)].exchange(true)) return;
			const std::string_view id = EngineModules::GetId(*info.engineModule);
			FNK_CORE_WARN_TAG("SceneSerializer", "The scene uses {} components (e.g. {}), but the project does not enable "
				"the {} module. They are kept but not rendered or simulated; enable the module in Project Settings > "
				"Build > Engine Modules.", id, info.serializedName, id);
		}

#if FUNKE_WITH_EDITOR
		// Scenes from before a conflict existed (e.g. a 3D component on a 2D entity) still load; say which part is inert.
		void WarnConflictingComponents(Scene& scene, EntityHandle entity) {
			const auto [first, second] = SceneManager::GetComponentRegistryOrBuiltIn().FindConflictingPair(scene.GetEntity(entity));
			if (!first) return;
			NameComponent* name = nullptr;
			scene.TryGetComponent<NameComponent>(entity, name);
			const std::string entityName = name ? name->Name : std::to_string(static_cast<uint32_t>(entity));
			// Opening a scene, entering and leaving play mode all reload it; report each mix once per session.
			static std::mutex s_ReportedMutex;
			static std::unordered_set<std::string> s_Reported;
			{
				std::scoped_lock lock(s_ReportedMutex);
				if (!s_Reported.insert(scene.GetName() + '/' + entityName + '/' + first->serializedName + '/' + second->serializedName).second) return;
			}
			FNK_CORE_WARN_TAG("SceneSerializer", "Entity '{}' in scene '{}' combines '{}' and '{}', which can't work together; remove one of them.",
				entityName, scene.GetName(), first->displayName, second->displayName);
		}
#endif

		// Components the engine no longer has load as nothing; say so once instead of leaving the entity silently inert.
		void WarnRemovedComponent(std::string_view memberName) {
			struct Removed { std::string_view Name; std::string_view Replacement; };
			static constexpr Removed k_Removed[] = {
				{ "SpriteAnimator2D", "an Animator with a looping .anim clip of SpriteRenderer.Texture keys" },
			};
			static std::atomic<bool> s_Warned[std::size(k_Removed)];
			for (size_t i = 0; i < std::size(k_Removed); ++i) {
				if (k_Removed[i].Name != memberName || s_Warned[i].exchange(true)) continue;
				FNK_CORE_WARN_TAG("SceneSerializer", "'{}' was removed from Funke and is ignored; use {} instead.",
					k_Removed[i].Name, k_Removed[i].Replacement);
			}
		}

		// Iterates the entity's members (O(1) lookup each) rather than every registered type.
		void ReadRegistryComponents(Scene& scene, EntityHandle entity, const Json::Value& entityValue, bool first, bool strict) {
			Entity entityWrapper = scene.GetEntity(entity);
			const ComponentRegistry& componentRegistry = SceneManager::GetComponentRegistryOrBuiltIn();
			for (const auto& [memberName, memberValue] : entityValue.GetObject()) {
				const ComponentInfo* info = componentRegistry.FindBySerializedName(memberName);
				if (!info) {
					if (!first && memberValue.IsObject()) WarnRemovedComponent(memberName);
					continue;
				}
				if (info->serializeFirst != first) continue;
				if (!info->deserialize || !info->has || !info->add) continue;
				if (!info->IsModuleActive()) WarnInactiveModuleComponent(*info);
				try {
					if (!info->has(entityWrapper)) {
						info->add(entityWrapper);
					}
					info->deserialize(entityWrapper, memberValue);
				} catch (const std::exception& e) {
					// The entity handle lets the editor's log clicker jump to the offending entity.
					FNK_CORE_ERROR_TAG("SceneSerializer",
						"Component '{}' deserialize threw on entity {}: {}",
						info->serializedName, static_cast<uint32_t>(entity), e.what());
					if (strict) throw;
				} catch (...) {
					FNK_CORE_ERROR_TAG("SceneSerializer",
						"Component '{}' deserialize threw an unknown exception on entity {}",
						info->serializedName, static_cast<uint32_t>(entity));
					if (strict) throw;
				}
			}
		}
	}

	EntityHandle SceneSerializer::DeserializeFullEntity(
		Scene& scene,
		const Json::Value& entityValue,
		EntityOrigin origin,
		uint64_t prefabGuid, bool strict) {
		if (!entityValue.IsObject()) {
			return entt::null;
		}

		const std::string name = GetStringMember(entityValue, "name", "");
		const bool wasDirty = scene.IsDirty();
		const bool wasUiDirty = scene.IsUIDirty();
		// No default transform: the snapshot's own transform (if any) is added by ReadRegistryComponents,
		// so UI entities don't sprout one on reload.
		const EntityHandle entity = scene.CreateEmptyEntity().GetHandle();
		if (!name.empty()) {
			scene.AddComponent<NameComponent>(entity, name);
		}
		EntityRollbackGuard rollback(scene, entity, wasDirty, wasUiDirty);
		for (const auto& [key, value] : entityValue.GetObject()) {
			const auto module = EngineModules::GetSerializedPhysicsModule(key);
			if (!module) continue;
			if (!EngineModules::IsCompiled(*module)) {
				scene.GetRegistry().ctx().insert_or_assign<Detail::UnavailableModuleData>({ key });
				FNK_CORE_WARN_TAG("SceneSerializer", "{} requires {}; this scene cannot be saved by this reduced build.", key, EngineModules::GetId(*module));
			}
			else if (!EngineModules::IsActive(*module)) {
				// Once per module and process: prefab spawns would repeat it, and the fix is project-wide.
				static std::atomic<bool> s_Warned[std::size(k_AllEngineModules)]{};
				if (!s_Warned[static_cast<size_t>(*module)].exchange(true)) {
					FNK_CORE_WARN_TAG("SceneSerializer", "{} on '{}' needs engine module {}, which project.json does not enable; "
						"physics components do nothing until it is enabled (Package Manager > Engine Modules, or 'funke package add {}').",
						key, name, EngineModules::GetId(*module), EngineModules::GetId(*module));
				}
			}
		}


		uint64_t savedSceneGuid = GetUInt64Member(entityValue, "SceneGUID", 0);
		if (savedSceneGuid == 0) {
			savedSceneGuid = GetUInt64Member(entityValue, "uuid", 0);
		}
		const uint64_t savedRuntimeId = origin == EntityOrigin::Prefab
			? 0
			: GetUInt64Member(entityValue, "RuntimeID", 0);
		scene.SetEntityMetaData(
			entity,
			origin,
			AssetGUID(prefabGuid),
			AssetGUID(savedSceneGuid),
			savedRuntimeId);

		if (origin == EntityOrigin::Prefab && scene.HasComponent<PrefabInstanceComponent>(entity)) {
			scene.GetComponent<PrefabInstanceComponent>(entity).SourceEntityId = savedSceneGuid;
		}

		ReadRegistryComponents(scene, entity, entityValue, true, strict);
		// The rect is read with the UI components below; present it now so 2D construct hooks see a UI entity.
		if (GetObjectMember(entityValue, "RectTransform2D")) {
			scene.AddComponent<RectTransform2DComponent>(entity);
		}

		if (GetBoolMember(entityValue, "static", false)) {
			scene.AddComponent<StaticTag>(entity);
		}
		if (GetBoolMember(entityValue, "disabled", false)) {
			scene.AddComponent<DisabledTag>(entity);
		}
		if (GetBoolMember(entityValue, "deadly", false)) {
			scene.AddComponent<DeadlyTag>(entity);
		}

		if (const Value* textValue = GetObjectMember(entityValue, "TextRenderer")) {
			auto& text = scene.AddComponent<TextRendererComponent>(entity);
			text.Text = GetStringMember(*textValue, "text", text.Text);
			const std::string fontAssetStr = GetStringMember(*textValue, "fontAsset", std::string{});
			if (!fontAssetStr.empty()) {
				try {
					text.FontAssetId = UUID(std::stoull(fontAssetStr));
				} catch (...) {
					text.FontAssetId = UUID(0);
				}
			}
			text.FontSize = GetFloatMember(*textValue, "fontSize", text.FontSize);
			text.Color.r = GetFloatMember(*textValue, "r", text.Color.r);
			text.Color.g = GetFloatMember(*textValue, "g", text.Color.g);
			text.Color.b = GetFloatMember(*textValue, "b", text.Color.b);
			text.Color.a = GetFloatMember(*textValue, "a", text.Color.a);
			text.LetterSpacing = GetFloatMember(*textValue, "letterSpacing", text.LetterSpacing);
			text.LineSpacing = GetFloatMember(*textValue, "lineSpacing", text.LineSpacing);
			text.HAlign = static_cast<TextAlignment>(GetIntMember(*textValue, "alignment", static_cast<int>(text.HAlign)));
			text.Direction = static_cast<TextDirection>(std::clamp(GetIntMember(*textValue, "direction", 0), 0, 2));
			text.VAlign = static_cast<TextVerticalAlignment>(GetIntMember(*textValue, "valign", static_cast<int>(text.VAlign)));
			text.WrapMode = static_cast<TextWrapMode>(GetIntMember(*textValue, "wrapMode", static_cast<int>(text.WrapMode)));
			text.AutoSize = GetBoolMember(*textValue, "autoSize", false);
			text.RichText = GetBoolMember(*textValue, "richText", false);
			text.Bold = GetBoolMember(*textValue, "bold", false);
			text.Italic = GetBoolMember(*textValue, "italic", false);
			// WrapWidth field removed; old scenes that wrote it just
			// pass through unread.
			text.Margin.x = GetFloatMember(*textValue, "marginL", text.Margin.x);
			text.Margin.y = GetFloatMember(*textValue, "marginT", text.Margin.y);
			text.Margin.z = GetFloatMember(*textValue, "marginR", text.Margin.z);
			text.Margin.w = GetFloatMember(*textValue, "marginB", text.Margin.w);
			text.SortingOrder = static_cast<int16_t>(GetIntMember(*textValue, "sortOrder", text.SortingOrder));
			text.SortingLayer = static_cast<uint8_t>(GetIntMember(*textValue, "sortLayer", text.SortingLayer));
			ReadTextEffects(*textValue, text);
			text.ResolvedFont = FontHandle{};
		}

#if FUNKE_WITH_PHYSICS2D
		if (const Value* rigidbodyValue = GetObjectMember(entityValue, "Rigidbody2D")) {
			auto& rigidbody = scene.AddComponent<Rigidbody2DComponent>(entity);
			rigidbody.SetBodyType(static_cast<BodyType>(GetIntMember(*rigidbodyValue, "bodyType", static_cast<int>(BodyType::Dynamic))));
			rigidbody.SetGravityScale(GetFloatMember(*rigidbodyValue, "gravityScale", 1.0f));
			// Only pin the mass when it was explicitly overridden. Legacy files lack the
			// key (-> false), so they keep Box2D's density*area auto mass as before.
			if (GetBoolMember(*rigidbodyValue, "massOverridden", false)) {
				rigidbody.SetMass(GetFloatMember(*rigidbodyValue, "mass", 1.0f));
			}
			// Constraints. Missing keys default to false so older scenes
			// load with no surprises (`SetFreeze*` no-ops the body when the
			// flag is already false, which it is on a freshly-created body).
			rigidbody.SetFreezePositionX(GetBoolMember(*rigidbodyValue, "freezePositionX", false));
			rigidbody.SetFreezePositionY(GetBoolMember(*rigidbodyValue, "freezePositionY", false));
			rigidbody.SetFreezeRotation(GetBoolMember(*rigidbodyValue, "freezeRotation", false));
			rigidbody.SetLinearDrag(GetFloatMember(*rigidbodyValue, "linearDamping", 0.1f));
			rigidbody.SetAngularDrag(GetFloatMember(*rigidbodyValue, "angularDamping", 0.0f));
			rigidbody.SetBullet(GetBoolMember(*rigidbodyValue, "bullet", false));
			rigidbody.SetInterpolate(GetBoolMember(*rigidbodyValue, "interpolate", true));
			// Missing in older scenes: their child colliders stay separate bodies.
			rigidbody.SetCompoundChildren(GetBoolMember(*rigidbodyValue, "compoundChildren", false));
		}

		if (const Value* colliderValue = GetObjectMember(entityValue, "BoxCollider2D")) {
			auto& boxCollider = scene.AddComponent<BoxCollider2DComponent>(entity);
			const Vec2 savedCenter{
				GetFloatMember(*colliderValue, "centerX", 0.0f),
				GetFloatMember(*colliderValue, "centerY", 0.0f)
			};
			boxCollider.SetCenter(savedCenter, scene);

			// UI entities (RectTransform) can carry a collider without a Transform2D; GetComponent would throw and fail the load.
			static const Transform2DComponent k_DefaultTransform{};
			const Transform2DComponent* transformPtr = scene.GetRegistry().try_get<Transform2DComponent>(entity);
			const Transform2DComponent& transform = transformPtr ? *transformPtr : k_DefaultTransform;
			boxCollider.SetScale(ReadBoxColliderLocalSize(*colliderValue, transform), scene);
			boxCollider.SetSensor(GetBoolMember(*colliderValue, "sensor", false), scene);
			boxCollider.SetFriction(GetFloatMember(*colliderValue, "friction", boxCollider.GetFriction()));
			boxCollider.SetBounciness(GetFloatMember(*colliderValue, "bounciness", boxCollider.GetBounciness()));
			boxCollider.SetDensity(GetFloatMember(*colliderValue, "density", 1.0f));
			boxCollider.SetGroupIndex(GetIntMember(*colliderValue, "groupIndex", 0));
			boxCollider.SetCollisionMask(GetUInt64Member(*colliderValue, "collisionMask", boxCollider.GetCollisionMask()));
			boxCollider.SetLayer(GetUInt64Member(*colliderValue, "layer", boxCollider.GetLayer()));
			boxCollider.SetRegisterContacts(GetBoolMember(*colliderValue, "registerContacts", boxCollider.CanRegisterContacts()));
		}

		if (const Value* colliderValue = GetObjectMember(entityValue, "CircleCollider2D")) {
			auto& circleCollider = scene.AddComponent<CircleCollider2DComponent>(entity);
			const Vec2 savedCenter{
				GetFloatMember(*colliderValue, "centerX", 0.0f),
				GetFloatMember(*colliderValue, "centerY", 0.0f)
			};
			circleCollider.SetCenter(savedCenter, scene);
			circleCollider.SetRadius(GetFloatMember(*colliderValue, "radius", 0.5f), scene);
			circleCollider.SetSensor(GetBoolMember(*colliderValue, "sensor", false), scene);
			circleCollider.SetFriction(GetFloatMember(*colliderValue, "friction", circleCollider.GetFriction()));
			circleCollider.SetBounciness(GetFloatMember(*colliderValue, "bounciness", circleCollider.GetBounciness()));
			circleCollider.SetDensity(GetFloatMember(*colliderValue, "density", 1.0f));
			circleCollider.SetGroupIndex(GetIntMember(*colliderValue, "groupIndex", 0));
			circleCollider.SetCollisionMask(GetUInt64Member(*colliderValue, "collisionMask", circleCollider.GetCollisionMask()));
			circleCollider.SetLayer(GetUInt64Member(*colliderValue, "layer", circleCollider.GetLayer()));
			circleCollider.SetRegisterContacts(GetBoolMember(*colliderValue, "registerContacts", circleCollider.CanRegisterContacts()));
		}

		if (const Value* colliderValue = GetObjectMember(entityValue, "PolygonCollider2D")) {
			auto& polygonCollider = scene.AddComponent<PolygonCollider2DComponent>(entity);

			polygonCollider.SetEdge(GetBoolMember(*colliderValue, "edge", false), scene);
			ReadPolygonColliderPaths(*colliderValue, polygonCollider, scene);

			polygonCollider.SetSize(Vec2{
				GetFloatMember(*colliderValue, "sizeX", 1.0f),
				GetFloatMember(*colliderValue, "sizeY", 1.0f)
			}, scene);
			polygonCollider.SetCenter(Vec2{
				GetFloatMember(*colliderValue, "centerX", 0.0f),
				GetFloatMember(*colliderValue, "centerY", 0.0f)
			}, scene);
			polygonCollider.SetSensor(GetBoolMember(*colliderValue, "sensor", false), scene);
			polygonCollider.SetFriction(GetFloatMember(*colliderValue, "friction", polygonCollider.GetFriction()));
			polygonCollider.SetBounciness(GetFloatMember(*colliderValue, "bounciness", polygonCollider.GetBounciness()));
			polygonCollider.SetDensity(GetFloatMember(*colliderValue, "density", 1.0f));
			polygonCollider.SetGroupIndex(GetIntMember(*colliderValue, "groupIndex", 0));
			polygonCollider.SetCollisionMask(GetUInt64Member(*colliderValue, "collisionMask", polygonCollider.GetCollisionMask()));
			polygonCollider.SetLayer(GetUInt64Member(*colliderValue, "layer", polygonCollider.GetLayer()));
			polygonCollider.SetRegisterContacts(GetBoolMember(*colliderValue, "registerContacts", polygonCollider.CanRegisterContacts()));
		}
#endif



		if (const Value* rectValue = GetObjectMember(entityValue, "RectTransform2D")) {
			auto& rectTransform = scene.GetComponent<RectTransform2DComponent>(entity);
			rectTransform.AnchorMin.x        = GetFloatMember(*rectValue, "anchorMinX", 0.5f);
			rectTransform.AnchorMin.y        = GetFloatMember(*rectValue, "anchorMinY", 0.5f);
			rectTransform.AnchorMax.x        = GetFloatMember(*rectValue, "anchorMaxX", 0.5f);
			rectTransform.AnchorMax.y        = GetFloatMember(*rectValue, "anchorMaxY", 0.5f);
			rectTransform.Pivot.x            = GetFloatMember(*rectValue, "pivotX", 0.5f);
			rectTransform.Pivot.y            = GetFloatMember(*rectValue, "pivotY", 0.5f);
			rectTransform.AnchoredPosition.x = GetFloatMember(*rectValue, "posX", 0.0f);
			rectTransform.AnchoredPosition.y = GetFloatMember(*rectValue, "posY", 0.0f);
			// Back-compat: pre-anchor saves used "width"/"height" instead of sizeX/sizeY.
			rectTransform.SizeDelta.x        = GetFloatMember(*rectValue, "sizeX",
				GetFloatMember(*rectValue, "width", 100.0f));
			rectTransform.SizeDelta.y        = GetFloatMember(*rectValue, "sizeY",
				GetFloatMember(*rectValue, "height", 100.0f));
			rectTransform.LocalRotation      = GetFloatMember(*rectValue, "rotation", 0.0f);
			rectTransform.LocalScale.x       = GetFloatMember(*rectValue, "scaleX", 1.0f);
			rectTransform.LocalScale.y       = GetFloatMember(*rectValue, "scaleY", 1.0f);
			rectTransform.IgnoreSafeArea     = GetBoolMember(*rectValue, "ignoreSafeArea", false);
			{
				const bool fillParent = GetBoolMember(*rectValue, "fillParent", false);
				rectTransform.FillWidth  = fillParent || GetBoolMember(*rectValue, "fillWidth", false);
				rectTransform.FillHeight = fillParent || GetBoolMember(*rectValue, "fillHeight", false);
			}
			// Seed the world cache from the local values so a one-frame
			// pre-layout read returns sensible defaults — UILayoutSystem
			// overwrites these on the first tick (matches Transform2D).
			rectTransform.Rotation           = rectTransform.LocalRotation;
			rectTransform.Scale              = rectTransform.LocalScale;
		}

		if (const Value* imageValue = GetObjectMember(entityValue, "Image")) {
			auto& image = scene.AddComponent<ImageComponent>(entity);
			image.Color.r = GetFloatMember(*imageValue, "r", 1.0f);
			image.Color.g = GetFloatMember(*imageValue, "g", 1.0f);
			image.Color.b = GetFloatMember(*imageValue, "b", 1.0f);
			image.Color.a = GetFloatMember(*imageValue, "a", 1.0f);
			image.SortingOrder = static_cast<int16_t>(GetIntMember(*imageValue, "sortOrder", 0));
			image.SortingLayer = static_cast<uint8_t>(GetIntMember(*imageValue, "sortLayer", 0));
			image.FilterMode = static_cast<Filter>(GetIntMember(*imageValue, "filterMode",
				static_cast<int>(image.FilterMode)));

			image.TextureHandle = LoadTextureFromValue(
				*imageValue,
				"textureAsset",
				"texture",
				image.FilterMode,
				Wrap::Clamp,
				Wrap::Clamp,
				&image.TextureAssetId);
			if (image.FilterMode != Filter::Default) {
				if (auto* tex = TextureManager::GetTexture(image.TextureHandle); tex) {
					tex->SetFilter(image.FilterMode);
				}
			}
			image.SpriteName = GetStringMember(*imageValue, "spriteName", std::string{});
			ReadImageSlicingAndMaterial(*imageValue, image);
		}

		ScriptComponent* scriptComponent = nullptr;
		auto getOrCreateScriptComponent = [&]() -> ScriptComponent& {
			if (!scriptComponent) {
				if (scene.HasComponent<ScriptComponent>(entity)) {
					scriptComponent = &scene.GetComponent<ScriptComponent>(entity);
				}
				else {
					scriptComponent = &scene.AddComponent<ScriptComponent>(entity);
				}
			}
			return *scriptComponent;
		};

		if (const Value* scriptsValue = GetArrayMember(entityValue, "Scripts")) {
			auto& scripts = getOrCreateScriptComponent();
			for (const Value& scriptValue : scriptsValue->GetArray()) {
				if (scriptValue.IsString()) {
					scripts.AddScript(scriptValue.AsStringOr(), ScriptType::Unknown);
					continue;
				}

				if (!scriptValue.IsObject()) {
					continue;
				}

				std::string className = GetStringMember(scriptValue, "className");
				if (className.empty()) {
					className = GetStringMember(scriptValue, "class");
				}
				if (className.empty()) {
					continue;
				}

				scripts.AddScript(
					className,
					ScriptTypeFromString(GetStringMember(scriptValue, "type")));
			}
		}

		if (const Value* componentsValue = GetArrayMember(entityValue, "ManagedComponents")) {
			auto& components = getOrCreateScriptComponent();
			for (const Value& componentValue : componentsValue->GetArray()) {
				if (componentValue.IsString()) {
					components.AddManagedComponent(componentValue.AsStringOr());
					continue;
				}

				if (!componentValue.IsObject()) {
					continue;
				}

				std::string className = GetStringMember(componentValue, "className");
				if (className.empty()) {
					className = GetStringMember(componentValue, "class");
				}
				if (!className.empty()) {
					components.AddManagedComponent(className);
				}
			}
		}

		if (const Value* fieldsByClass = GetObjectMember(entityValue, "ScriptFields")) {
			if (scriptComponent || scene.HasComponent<ScriptComponent>(entity)) {
				auto& fieldsComponent = getOrCreateScriptComponent();
				int populated = 0;
				int skippedNoScript = 0;
				// Clone/paste/prefab instance: script entity-ref fields are stored as id strings and resolved in C# at
				// bind time (remap gone), so collect the entity-typed fields for a deferred remap translation.
				std::vector<ScriptEntityRefField> entityRefFields;
				for (const auto& [className, fieldsValue] : fieldsByClass->GetObject()) {
					if ((!fieldsComponent.HasScript(className) && !fieldsComponent.HasManagedComponent(className))
						|| !fieldsValue.IsArray()) {
						++skippedNoScript;
						continue;
					}

					for (const Value& fieldValue : fieldsValue.GetArray()) {
						if (!fieldValue.IsObject()) {
							continue;
						}

						const std::string fieldName = GetStringMember(fieldValue, "name");
						if (fieldName.empty()) {
							continue;
						}

						const Value* valueValue = fieldValue.FindMember("value");
						if (!valueValue) {
							continue;
						}

						const std::string key = className + "." + fieldName;
						const std::string stored = ValueToFieldString(*valueValue);
						fieldsComponent.PendingFieldValues[key] = stored;
						Value metadata = fieldValue;
						RemoveObjectMember(metadata, "value");
						fieldsComponent.PendingFieldMetadata[key] = Json::Stringify(metadata);
						++populated;

						if (scene.IsEntityRefRemapActive()) {
							if (auto refField = DescribeScriptEntityRefField(fieldValue, key, stored)) {
								entityRefFields.push_back(std::move(*refField));
							}
						}
					}
				}
				// Only the skip case is worth a line; logging every scripted entity stalls large scene loads.
				if (skippedNoScript > 0) {
					FNK_CORE_INFO_TAG("SceneSerializer",
						"Entity '{}' ScriptFields: {} populated, {} class(es) skipped (script not registered yet)",
						name, populated, skippedNoScript);
				}

				if (scene.IsEntityRefRemapActive() && !entityRefFields.empty()) {
					Scene* scenePtr = &scene;
					ScriptComponent* scPtr = &fieldsComponent;
					scene.DeferEntityRefFixup([scenePtr, scPtr, fields = std::move(entityRefFields)]() {
						for (const ScriptEntityRefField& field : fields) {
							const auto it = scPtr->PendingFieldValues.find(field.Key);
							if (it != scPtr->PendingFieldValues.end()) {
								RemapScriptEntityRefField([scenePtr](uint64_t id) { return scenePtr->TranslateEntityRef(id); }, field, it->second);
							}
						}
					});
				}
			}
		}

		if (scriptComponent || scene.HasComponent<ScriptComponent>(entity)) {
			const ComponentRegistry* componentRegistry = nullptr;
			if (Application* app = Application::GetInstance(); app && app->GetSceneManager()) {
				componentRegistry = &SceneManager::GetComponentRegistry();
			}

			auto& dynamicValuesComponent = getOrCreateScriptComponent();
			for (const ScriptInstance& instance : dynamicValuesComponent.Scripts) {
				const std::string& className = instance.GetClassName();
				if (className.empty()) continue;

				const Value* componentValue = entityValue.FindMember(className);
				if (!componentValue || !componentValue->IsObject()) continue;

				const ComponentInfo* info = componentRegistry
					? componentRegistry->FindBySerializedName(className)
					: nullptr;
				if (info && info->isDynamic && info->deserialize) {
					continue;
				}

				dynamicValuesComponent.PendingDynamicComponentValues[className] =
					Json::Stringify(*componentValue, false);
			}
		}

		ReadRegistryComponents(scene, entity, entityValue, false, strict);

		// Materialize native/dynamic (IComponent) rows listed only in the entity's
		// managed script/component list. The registry-driven loop above adds any
		// dynamic component that carries a top-level data block; a prefab saved
		// before its type was registered (or with no live row at save time) has
		// only the "Scripts"/"ManagedComponents" name entry and no data block.
		// ScriptEngine::RestoreDynamicComponentsForScene fixes that, but it only runs
		// at scene-start/assembly-reload — never on a runtime Instantiate — so without
		// this the component is silently absent on spawned prefabs and Scene.Query<T>()
		// / GetComponent<T> miss it. Adds a default-initialized row when missing.
		if (Application* app = Application::GetInstance();
			app && app->GetSceneManager() && scene.HasComponent<ScriptComponent>(entity)) {
			Entity entityWrapper = scene.GetEntity(entity);
			const ComponentRegistry& registry = SceneManager::GetComponentRegistry();
			const ScriptComponent& sc = scene.GetComponent<ScriptComponent>(entity);
			auto materializeDynamic = [&](const std::string& className) {
				if (className.empty()) return;
				const ComponentInfo* info = registry.FindBySerializedName(className);
				if (!info || !info->isDynamic || !info->add || !info->has) return;
				if (!info->has(entityWrapper)) {
					info->add(entityWrapper);
				}
			};
			for (const ScriptInstance& instance : sc.Scripts) materializeDynamic(instance.GetClassName());
			for (const std::string& className : sc.ManagedComponents) materializeDynamic(className);
		}

#if FUNKE_WITH_EDITOR
		WarnConflictingComponents(scene, entity);
#endif
		rollback.Commit();
		return entity;
	}

	bool SceneSerializer::DeserializeComponent(Scene& scene, EntityHandle entity, std::string_view componentName, const Json::Value& componentValue) {
		if (entity == entt::null || !scene.IsValid(entity) || componentName.empty() || !componentValue.IsObject()) {
			return false;
		}

		const std::string component(componentName);

		// Paste/Reset run outside a load batch, so drain the ref fixups queued here before returning:
		// they hold raw pointers into component storage that a later delete would invalidate.
		struct FixupDrain {
			Scene& TargetScene;
			std::size_t Start;
			~FixupDrain() {
				try { TargetScene.RunPendingEntityRefFixupsFrom(Start); }
				catch (...) { TargetScene.DiscardPendingEntityRefFixupsFrom(Start); }
			}
		} fixupDrain{ scene, scene.GetPendingEntityRefFixupCount() };

		if (component == "TextRenderer") {
			auto& text = scene.HasComponent<TextRendererComponent>(entity)
				? scene.GetComponent<TextRendererComponent>(entity)
				: scene.AddComponent<TextRendererComponent>(entity);
			const TextRendererComponent defaults;
			text.Text = GetStringMember(componentValue, "text", defaults.Text);
			text.FontAssetId = defaults.FontAssetId;
			const std::string fontAssetStr = GetStringMember(componentValue, "fontAsset", std::string{});
			if (!fontAssetStr.empty()) {
				try {
					text.FontAssetId = UUID(std::stoull(fontAssetStr));
				} catch (...) {
					text.FontAssetId = UUID(0);
				}
			}
			text.FontSize = GetFloatMember(componentValue, "fontSize", defaults.FontSize);
			text.Color.r = GetFloatMember(componentValue, "r", defaults.Color.r);
			text.Color.g = GetFloatMember(componentValue, "g", defaults.Color.g);
			text.Color.b = GetFloatMember(componentValue, "b", defaults.Color.b);
			text.Color.a = GetFloatMember(componentValue, "a", defaults.Color.a);
			text.LetterSpacing = GetFloatMember(componentValue, "letterSpacing", defaults.LetterSpacing);
			text.LineSpacing = GetFloatMember(componentValue, "lineSpacing", defaults.LineSpacing);
			text.HAlign = static_cast<TextAlignment>(GetIntMember(componentValue, "alignment", static_cast<int>(defaults.HAlign)));
			text.Direction = static_cast<TextDirection>(std::clamp(GetIntMember(componentValue, "direction", 0), 0, 2));
			text.VAlign = static_cast<TextVerticalAlignment>(GetIntMember(componentValue, "valign", static_cast<int>(defaults.VAlign)));
			text.WrapMode = static_cast<TextWrapMode>(GetIntMember(componentValue, "wrapMode", static_cast<int>(defaults.WrapMode)));
			text.AutoSize = GetBoolMember(componentValue, "autoSize", false);
			text.RichText = GetBoolMember(componentValue, "richText", false);
			text.Bold = GetBoolMember(componentValue, "bold", false);
			text.Italic = GetBoolMember(componentValue, "italic", false);
			// WrapWidth field removed; old scenes that wrote it just
			// pass through unread.
			text.Margin.x = GetFloatMember(componentValue, "marginL", defaults.Margin.x);
			text.Margin.y = GetFloatMember(componentValue, "marginT", defaults.Margin.y);
			text.Margin.z = GetFloatMember(componentValue, "marginR", defaults.Margin.z);
			text.Margin.w = GetFloatMember(componentValue, "marginB", defaults.Margin.w);
			text.SortingOrder = static_cast<int16_t>(GetIntMember(componentValue, "sortOrder", defaults.SortingOrder));
			text.SortingLayer = static_cast<uint8_t>(GetIntMember(componentValue, "sortLayer", defaults.SortingLayer));
			ReadTextEffects(componentValue, text);
			text.ResolvedFont = FontHandle{};
			return true;
		}

#if FUNKE_WITH_PHYSICS2D
		if (component == "Rigidbody2D") {
			auto& rigidbody = scene.HasComponent<Rigidbody2DComponent>(entity)
				? scene.GetComponent<Rigidbody2DComponent>(entity)
				: scene.AddComponent<Rigidbody2DComponent>(entity);
			rigidbody.SetBodyType(static_cast<BodyType>(GetIntMember(componentValue, "bodyType", static_cast<int>(BodyType::Dynamic))));
			rigidbody.SetGravityScale(GetFloatMember(componentValue, "gravityScale", 1.0f));
			if (GetBoolMember(componentValue, "massOverridden", false)) {
				rigidbody.SetMass(GetFloatMember(componentValue, "mass", 1.0f));
			}
			else {
				rigidbody.ResetMass();
			}
			rigidbody.SetFreezePositionX(GetBoolMember(componentValue, "freezePositionX", false));
			rigidbody.SetFreezePositionY(GetBoolMember(componentValue, "freezePositionY", false));
			rigidbody.SetFreezeRotation(GetBoolMember(componentValue, "freezeRotation", false));
			rigidbody.SetLinearDrag(GetFloatMember(componentValue, "linearDamping", 0.1f));
			rigidbody.SetAngularDrag(GetFloatMember(componentValue, "angularDamping", 0.0f));
			rigidbody.SetBullet(GetBoolMember(componentValue, "bullet", false));
			rigidbody.SetInterpolate(GetBoolMember(componentValue, "interpolate", true));
			rigidbody.SetCompoundChildren(GetBoolMember(componentValue, "compoundChildren", false));
			return true;
		}

		if (component == "BoxCollider2D") {
			const BoxCollider2DComponent defaults;
			auto& boxCollider = scene.HasComponent<BoxCollider2DComponent>(entity)
				? scene.GetComponent<BoxCollider2DComponent>(entity)
				: scene.AddComponent<BoxCollider2DComponent>(entity);
			const Vec2 savedCenter{
				GetFloatMember(componentValue, "centerX", 0.0f),
				GetFloatMember(componentValue, "centerY", 0.0f)
			};
			boxCollider.SetCenter(savedCenter, scene);

			// UI entities (RectTransform) can carry a collider without a Transform2D; GetComponent would throw and fail the load.
			static const Transform2DComponent k_DefaultTransform{};
			const Transform2DComponent* transformPtr = scene.GetRegistry().try_get<Transform2DComponent>(entity);
			const Transform2DComponent& transform = transformPtr ? *transformPtr : k_DefaultTransform;
			boxCollider.SetScale(ReadBoxColliderLocalSize(componentValue, transform), scene);
			boxCollider.SetSensor(GetBoolMember(componentValue, "sensor", false), scene);
			boxCollider.SetFriction(GetFloatMember(componentValue, "friction", defaults.GetFriction()));
			boxCollider.SetBounciness(GetFloatMember(componentValue, "bounciness", defaults.GetBounciness()));
			boxCollider.SetDensity(GetFloatMember(componentValue, "density", 1.0f));
			boxCollider.SetGroupIndex(GetIntMember(componentValue, "groupIndex", 0));
			boxCollider.SetCollisionMask(GetUInt64Member(componentValue, "collisionMask", defaults.GetCollisionMask()));
			boxCollider.SetLayer(GetUInt64Member(componentValue, "layer", defaults.GetLayer()));
			boxCollider.SetRegisterContacts(GetBoolMember(componentValue, "registerContacts", defaults.CanRegisterContacts()));
			return true;
		}

		if (component == "CircleCollider2D") {
			const CircleCollider2DComponent defaults;
			auto& circleCollider = scene.HasComponent<CircleCollider2DComponent>(entity)
				? scene.GetComponent<CircleCollider2DComponent>(entity)
				: scene.AddComponent<CircleCollider2DComponent>(entity);
			circleCollider.SetCenter(Vec2{
				GetFloatMember(componentValue, "centerX", 0.0f),
				GetFloatMember(componentValue, "centerY", 0.0f)
			}, scene);
			circleCollider.SetRadius(GetFloatMember(componentValue, "radius", 0.5f), scene);
			circleCollider.SetSensor(GetBoolMember(componentValue, "sensor", false), scene);
			circleCollider.SetFriction(GetFloatMember(componentValue, "friction", defaults.GetFriction()));
			circleCollider.SetBounciness(GetFloatMember(componentValue, "bounciness", defaults.GetBounciness()));
			circleCollider.SetDensity(GetFloatMember(componentValue, "density", 1.0f));
			circleCollider.SetGroupIndex(GetIntMember(componentValue, "groupIndex", 0));
			circleCollider.SetCollisionMask(GetUInt64Member(componentValue, "collisionMask", defaults.GetCollisionMask()));
			circleCollider.SetLayer(GetUInt64Member(componentValue, "layer", defaults.GetLayer()));
			circleCollider.SetRegisterContacts(GetBoolMember(componentValue, "registerContacts", defaults.CanRegisterContacts()));
			return true;
		}

		if (component == "PolygonCollider2D") {
			const PolygonCollider2DComponent defaults;
			auto& polygonCollider = scene.HasComponent<PolygonCollider2DComponent>(entity)
				? scene.GetComponent<PolygonCollider2DComponent>(entity)
				: scene.AddComponent<PolygonCollider2DComponent>(entity);

			polygonCollider.SetEdge(GetBoolMember(componentValue, "edge", false), scene);
			ReadPolygonColliderPaths(componentValue, polygonCollider, scene);

			polygonCollider.SetSize(Vec2{
				GetFloatMember(componentValue, "sizeX", 1.0f),
				GetFloatMember(componentValue, "sizeY", 1.0f)
			}, scene);
			polygonCollider.SetCenter(Vec2{
				GetFloatMember(componentValue, "centerX", 0.0f),
				GetFloatMember(componentValue, "centerY", 0.0f)
			}, scene);
			polygonCollider.SetSensor(GetBoolMember(componentValue, "sensor", false), scene);
			polygonCollider.SetFriction(GetFloatMember(componentValue, "friction", defaults.GetFriction()));
			polygonCollider.SetBounciness(GetFloatMember(componentValue, "bounciness", defaults.GetBounciness()));
			polygonCollider.SetDensity(GetFloatMember(componentValue, "density", 1.0f));
			polygonCollider.SetGroupIndex(GetIntMember(componentValue, "groupIndex", 0));
			polygonCollider.SetCollisionMask(GetUInt64Member(componentValue, "collisionMask", defaults.GetCollisionMask()));
			polygonCollider.SetLayer(GetUInt64Member(componentValue, "layer", defaults.GetLayer()));
			polygonCollider.SetRegisterContacts(GetBoolMember(componentValue, "registerContacts", defaults.CanRegisterContacts()));
			return true;
		}
#endif



		if (component == "RectTransform2D") {
			auto& rectTransform = scene.HasComponent<RectTransform2DComponent>(entity)
				? scene.GetComponent<RectTransform2DComponent>(entity)
				: scene.AddComponent<RectTransform2DComponent>(entity);
			rectTransform.AnchorMin.x        = GetFloatMember(componentValue, "anchorMinX", 0.5f);
			rectTransform.AnchorMin.y        = GetFloatMember(componentValue, "anchorMinY", 0.5f);
			rectTransform.AnchorMax.x        = GetFloatMember(componentValue, "anchorMaxX", 0.5f);
			rectTransform.AnchorMax.y        = GetFloatMember(componentValue, "anchorMaxY", 0.5f);
			rectTransform.Pivot.x            = GetFloatMember(componentValue, "pivotX", 0.5f);
			rectTransform.Pivot.y            = GetFloatMember(componentValue, "pivotY", 0.5f);
			rectTransform.AnchoredPosition.x = GetFloatMember(componentValue, "posX", 0.0f);
			rectTransform.AnchoredPosition.y = GetFloatMember(componentValue, "posY", 0.0f);
			rectTransform.SizeDelta.x        = GetFloatMember(componentValue, "sizeX",
				GetFloatMember(componentValue, "width", 100.0f));
			rectTransform.SizeDelta.y        = GetFloatMember(componentValue, "sizeY",
				GetFloatMember(componentValue, "height", 100.0f));
			rectTransform.LocalRotation      = GetFloatMember(componentValue, "rotation", 0.0f);
			rectTransform.LocalScale.x       = GetFloatMember(componentValue, "scaleX", 1.0f);
			rectTransform.LocalScale.y       = GetFloatMember(componentValue, "scaleY", 1.0f);
			rectTransform.IgnoreSafeArea     = GetBoolMember(componentValue, "ignoreSafeArea", false);
			{
				const bool fillParent = GetBoolMember(componentValue, "fillParent", false);
				rectTransform.FillWidth  = fillParent || GetBoolMember(componentValue, "fillWidth", false);
				rectTransform.FillHeight = fillParent || GetBoolMember(componentValue, "fillHeight", false);
			}
			// Seed the world cache from the local values so a one-frame
			// pre-layout read returns sensible defaults — UILayoutSystem
			// overwrites these on the first tick (matches Transform2D).
			rectTransform.Rotation           = rectTransform.LocalRotation;
			rectTransform.Scale              = rectTransform.LocalScale;
			return true;
		}

		if (component == "Image") {
			const ImageComponent defaults;
			auto& image = scene.HasComponent<ImageComponent>(entity)
				? scene.GetComponent<ImageComponent>(entity)
				: scene.AddComponent<ImageComponent>(entity);
			image.Color.r = GetFloatMember(componentValue, "r", 1.0f);
			image.Color.g = GetFloatMember(componentValue, "g", 1.0f);
			image.Color.b = GetFloatMember(componentValue, "b", 1.0f);
			image.Color.a = GetFloatMember(componentValue, "a", 1.0f);
			image.SortingOrder = static_cast<int16_t>(GetIntMember(componentValue, "sortOrder", defaults.SortingOrder));
			image.SortingLayer = static_cast<uint8_t>(GetIntMember(componentValue, "sortLayer", defaults.SortingLayer));
			image.FilterMode = static_cast<Filter>(GetIntMember(componentValue, "filterMode",
				static_cast<int>(defaults.FilterMode)));

			image.TextureHandle = LoadTextureFromValue(
				componentValue,
				"textureAsset",
				"texture",
				image.FilterMode,
				Wrap::Clamp,
				Wrap::Clamp,
				&image.TextureAssetId);
			if (image.FilterMode != Filter::Default) {
				if (auto* tex = TextureManager::GetTexture(image.TextureHandle); tex) {
					tex->SetFilter(image.FilterMode);
				}
			}
			image.SpriteName = GetStringMember(componentValue, "spriteName", std::string{});
			ReadImageSlicingAndMaterial(componentValue, image);
			return true;
		}

		// Not hand-serialized: resolve through the registry by serializedName.
		{
			Entity entityWrapper = scene.GetEntity(entity);
			bool handled = false;
			SceneManager::GetComponentRegistryOrBuiltIn().ForEachComponentInfo(
				[&](const std::type_index&, const ComponentInfo& info) {
					if (handled) return;
					if (!info.deserialize || !info.has || !info.add) return;
					if (info.serializedName != componentName) return;
					try {
						if (!info.has(entityWrapper)) {
							info.add(entityWrapper);
						}
						info.deserialize(entityWrapper, componentValue);
						handled = true;
					} catch (const std::exception& e) {
						FNK_CORE_ERROR_TAG("SceneSerializer",
							"Package component '{}' deserialize (single) threw: {}",
							info.serializedName, e.what());
					} catch (...) {
						FNK_CORE_ERROR_TAG("SceneSerializer",
							"Package component '{}' deserialize (single) threw an unknown exception",
							info.serializedName);
					}
				});
			if (handled) return true;
		}

		return false;
	}

	bool SceneSerializer::ResetComponent(Scene& scene, EntityHandle entity, std::string_view componentName) {
		Value defaults = Value::MakeObject();
		return DeserializeComponent(scene, entity, componentName, defaults);
	}
} // namespace Funke
