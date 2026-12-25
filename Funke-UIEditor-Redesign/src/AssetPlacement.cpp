#include "Editor/EntityNames.hpp"
#include "AssetPlacement.hpp"
#include "Gizmo.hpp"
#include "Panels.hpp"

#include "Assets/AssetRegistry.hpp"
#include "Audio/AudioManager.hpp"
#include "Components/Audio/AudioSourceComponent.hpp"
#include "Components/General/AnimatorComponent.hpp"
#include "Components/General/NameComponent.hpp"
#include "Components/General/Transform2DComponent.hpp"
#include "Components/General/Transform3DComponent.hpp"
#include "Components/Graphics/MeshRendererComponent.hpp"
#include "Components/Graphics/SkinnedMeshRendererComponent.hpp"
#include "Components/Graphics/SpriteRendererComponent.hpp"
#include "Components/Graphics/TextRendererComponent.hpp"
#include "Scene/EditorVisibility.hpp"
#include "Core/EngineModules.hpp"
#include "Graphics/CustomShaderLibrary.hpp"
#include "Graphics/Material.hpp"
#include "Graphics/MeshAsset.hpp"
#include "Graphics/Texture2D.hpp"
#include "Graphics/TextureManager.hpp"
#include "Scene/Entity.hpp"
#include "Scene/EntityPicker3D.hpp"
#include "Scene/Scene.hpp"
#include "Scene/ComponentRegistry.hpp"
#include "Scene/SceneManager.hpp"
#include "Scripting/ScriptAttachment.hpp"
#include "Scripting/ScriptComponent.hpp"
#include "Scripting/ScriptDiscovery.hpp"
#include "Scripting/ScriptEngine.hpp"
#include "Serialization/Path.hpp"
#include "Serialization/SceneSerializer.hpp"
#include "Systems/Transform3DHierarchySystem.hpp"
#include "Systems/TransformHierarchySystem.hpp"

#include <algorithm>
#include <fstream>
#include <regex>
#include <sstream>

namespace Funke::UIEditor {
	// Include newly created classes while the assembly is still being built.
	void CollectCSharpFile(const std::filesystem::path& path, std::vector<EditorScriptDiscovery::ScriptEntry>& entries) {
		if (!EngineModules::IsActive(EngineModule::CSharp)) return;
		std::ifstream file(path, std::ios::binary);
		std::stringstream text;
		text << file.rdbuf();
		const std::string source = text.str();
		static const std::regex k_Namespace(R"(\bnamespace\s+([\w.]+)\s*[;{])");
		static const std::regex k_Class(R"((?:^|[\r\n])([ \t]*)public\s+(?:(?:sealed|partial|readonly)\s+)*(?:class|struct)\s+(\w+)\s*:\s*(?:\w+\.)*(EntityScript|Component|IComponent|SceneSystem|GlobalSystem)\b)");
		std::string prefix;
		std::smatch match;
		if (std::regex_search(source, match, k_Namespace)) prefix = match[1].str() + ".";
		for (auto it = std::sregex_iterator(source.begin(), source.end(), k_Class); it != std::sregex_iterator(); ++it) {
			// Only consider declarations at file or namespace indentation.
			if (it->length(1) > (prefix.empty() ? 0 : 4)) continue;
			const std::string name = prefix + (*it)[2].str();
			const auto known = std::find_if(entries.begin(), entries.end(), [&](const auto& entry) {
				return entry.Type == ScriptType::Managed && EditorScriptDiscovery::TypeDisplayName(entry.ClassName) == name;
			});
			if (known != entries.end()) {
				// The loaded assembly lists a type without its file.
				if (known->Path.empty() && !known->IsPackage()) known->Path = path;
				continue;
			}
			const auto& base = (*it)[3];
			EditorScriptDiscovery::AppendScriptEntry(entries, name, path, ".cs", ScriptType::Managed, base == "Component",
				base == "IComponent", base == "IComponent" ? EditorScriptDiscovery::ExtractNativeComponentAttributeName(path) : "",
				base == "SceneSystem", base == "GlobalSystem");
		}
	}

	const ComponentInfo* FindDynamicComponent(const EditorScriptDiscovery::ScriptEntry& entry) {
		const auto* info = SceneManager::GetComponentRegistry().FindBySerializedName(entry.ClassName);
		return info && info->isDynamic ? info : nullptr;
	}

	bool HasScriptEntry(const Entity& entity, const EditorScriptDiscovery::ScriptEntry& entry) {
		if (entry.Type == ScriptType::Bolt && entry.IsNativeComponent) {
			const auto* info = FindDynamicComponent(entry);
			return info && info->has && info->has(entity);
		}
		if (!entity.HasComponent<ScriptComponent>()) return false;
		const auto& scripts = entity.GetComponent<ScriptComponent>();
		return entry.IsManagedComponent ? scripts.HasManagedComponent(entry.ClassName) : scripts.HasScript(entry.ClassName, entry.Type);
	}

	bool AttachScriptEntry(Entity entity, Scene& scene, const EditorScriptDiscovery::ScriptEntry& entry) {
		return entry.IsManagedComponent ? EditorScriptAttachment::AttachManagedComponentToEntity(entity, scene, entry)
			: EditorScriptAttachment::AttachScriptToEntity(entity, scene, entry);
	}

	bool AttachDroppedScripts(ShellHost& host, EntityHandle target) {
		auto& context = host.Context();
		auto* scene = context.GetEditedScene();
		if (!scene || !scene->IsValid(target)) return false;
		std::vector<EditorScriptDiscovery::ScriptEntry> entries;
		for (const auto& file : context.GetDraggedAssets()) {
			if (AssetRegistry::GetKind(AssetRegistry::GetOrCreateAssetUUID(file)) != AssetKind::Script) return false;
			CollectDroppedScripts(Path::FromUtf8(file), ScriptTarget::Entity, entries);
		}
		if (entries.empty()) return false;
		const Entity entity = scene->GetEntity(target);
		std::erase_if(entries, [&](const auto& entry) { return HasScriptEntry(entity, entry); });
		if (entries.empty()) { host.ShowStatus("Already attached", StatusTone::Warning); return true; }
		const std::string label = entries.size() == 1 ? EditorScriptDiscovery::ClassDisplayName(entries.front().ClassName)
			: std::to_string(entries.size()) + " scripts";
		bool added = false;
		context.RecordStructure("Add " + label, { target }, [&] {
			for (const auto& entry : entries) added |= AttachScriptEntry(entity, *scene, entry);
			return std::vector<EntityHandle>{ target };
		});
		context.Select(target);
		host.ShowStatus(added ? "Added " + label : "Could not add " + label, added ? StatusTone::Info : StatusTone::Warning);
		host.Invalidate();
		return true;
	}

	void CollectDroppedScripts(const std::filesystem::path& path, ScriptTarget target, std::vector<EditorScriptDiscovery::ScriptEntry>& entries) {
		std::vector<EditorScriptDiscovery::ScriptEntry> found;
		EditorScriptDiscovery::CollectScriptFile(path, found);
		if (found.empty() && EditorScriptDiscovery::IsCSharpScriptExtension(Path::ToUtf8(path.extension())))
			CollectCSharpFile(path, found);
		for (auto& entry : found) {
			if (entry.IsGlobalSystem || entry.IsPackage()) continue;
			// A file scan finds plain class names. Attached scripts and registered structs use the loaded type's identity.
			if (entry.Type == ScriptType::Managed && ScriptEngine::IsInitialized()) {
				if (std::string identity = ScriptEngine::ResolveManagedTypeName(entry.ClassName); !identity.empty()) entry.ClassName = std::move(identity);
			}
			// C# mirrors of engine components have no storage of their own; they are added from the component list.
			if (entry.IsNativeComponent && !FindDynamicComponent(entry)) continue;
			if (entry.IsSceneSystem != (target == ScriptTarget::Scene)) continue;
			if (!EditorScriptDiscovery::ContainsScriptEntry(entries, entry.ClassName, entry.Type)) entries.push_back(std::move(entry));
		}
	}

	namespace {
		struct Placement {
			uint64_t Id;
			AssetKind Kind;
			std::string Name;
			bool TwoD;
			std::vector<EditorScriptDiscovery::ScriptEntry> Scripts;
			std::string Slice;
			float Aspect = 0;
		};

		bool Prepare(Placement& item, const std::filesystem::path& path) {
			switch (item.Kind) {
				case AssetKind::Prefab: return true;
				case AssetKind::Mesh: item.TwoD = false; break;
				case AssetKind::Texture:
				case AssetKind::Font: item.TwoD = true; break;
				case AssetKind::Material: {
					const Material* material = MaterialLibrary::Get(item.Id);
					if (!material) return false;
					const auto* shader = material->Shader ? CustomShaderLibrary::GetDescription(material->Shader) : nullptr;
					if (shader && shader->Target != ShaderTarget::Sprite2D && shader->Target != ShaderTarget::Mesh3D) return false;
					item.TwoD = shader ? shader->Target == ShaderTarget::Sprite2D : !EngineModules::IsActive(EngineModule::ThreeD);
					break;
				}
				case AssetKind::Script: {
					CollectDroppedScripts(path, ScriptTarget::Entity, item.Scripts);
					if (item.Scripts.empty()) return false;
					break;
				}
				case AssetKind::Audio:
				case AssetKind::AnimationClip:
				case AssetKind::AnimatorController: break;
				default: return false;
			}
			return EngineModules::IsActive(item.TwoD ? EngineModule::TwoD : EngineModule::ThreeD);
		}

		void AddTransform(Entity entity, bool twoD) {
			if (twoD) entity.AddComponent<Transform2DComponent>();
			else entity.AddComponent<Transform3DComponent>();
		}

		EntityHandle Create(Scene& scene, const Placement& item) {
			if (item.Kind == AssetKind::Prefab) {
				const EntityHandle root = SceneSerializer::InstantiatePrefab(scene, item.Id);
				if (scene.IsValid(root)) scene.GetEntity(root).GetOrAddComponent<NameComponent>(item.Name);
				return root;
			}
			Entity entity = scene.CreateEmptyEntity();
			entity.AddComponent<NameComponent>(item.Name);
			AddTransform(entity, item.TwoD);
			switch (item.Kind) {
				case AssetKind::Mesh:
					if (const auto* mesh = MeshLibrary::Get(item.Id); mesh && mesh->Skin)
						entity.AddComponent<SkinnedMeshRendererComponent>().Model = item.Id;
					else entity.AddComponent<MeshRendererComponent>().CustomMesh = item.Id;
					break;
				case AssetKind::Material:
					if (item.TwoD) entity.AddComponent<SpriteRendererComponent>().Material = item.Id;
					else entity.AddComponent<MeshRendererComponent>().Material = item.Id;
					break;
				case AssetKind::Texture: {
					auto& sprite = entity.AddComponent<SpriteRendererComponent>();
					sprite.TextureAssetId = UUID(item.Id);
					sprite.SpriteName = item.Slice;
					sprite.TextureHandle = TextureManager::LoadTextureByUUID(item.Id);
					const auto* texture = TextureManager::GetTexture(sprite.TextureHandle);
					if (texture && texture->IsValid() && texture->GetHeight() > 0)
						entity.GetComponent<Transform2DComponent>().SetScale({ item.Aspect > 0 ? item.Aspect : float(texture->GetWidth()) / float(texture->GetHeight()), 1.f });
					break;
				}
				case AssetKind::Font: {
					auto& text = entity.AddComponent<TextRendererComponent>();
					text.FontAssetId = UUID(item.Id);
					text.Text = item.Name;
					break;
				}
				case AssetKind::Audio:
					entity.AddComponent<AudioSourceComponent>().SetAudioHandle(AudioManager::LoadAudioByUUID(item.Id), UUID(item.Id));
					break;
				case AssetKind::AnimationClip: entity.AddComponent<AnimatorComponent>().Clip = item.Id; break;
				case AssetKind::AnimatorController: entity.AddComponent<AnimatorComponent>().Controller = item.Id; break;
				case AssetKind::Script: {
					for (const auto& entry : item.Scripts) AttachScriptEntry(entity, scene, entry);
					break;
				}
				default: break;
			}
			return entity.GetHandle();
		}

		// Resolve depth once, before the first placed mesh can occlude the rest of the selection.
		glm::vec3 DropPoint(EditorContext& context, const Gizmo::Ray& ray, bool twoD) {
			if (context.IsEditorView2D()) return { ray.Origin.x, ray.Origin.y, 0.f };
			if (!twoD) {
				Scene& scene = *context.GetEditedScene();
				Transform3DHierarchySystem::Propagate(scene);
				std::vector<std::pair<float, EntityHandle>> hits;
				EntityPicker3D::PickAllHits(scene, ray.Origin, ray.Direction, hits);
				const auto& registry = scene.GetRegistry();
				for (const auto& [distance, entity] : hits) {
					if (context.IsEditorOnly(entity) || registry.any_of<EditorHiddenTag>(entity)) continue;
					if (registry.any_of<MeshRendererComponent, SkinnedMeshRendererComponent>(entity))
						return ray.Origin + distance * ray.Direction;
				}
			}
			glm::vec3 hit;
			const glm::vec3 normal = twoD ? glm::vec3(0, 0, 1) : glm::vec3(0, 1, 0);
			if (Gizmo::PlaneHit(ray, glm::vec3(0), normal, hit) && glm::dot(hit - ray.Origin, ray.Direction) > 0) return hit;
			return ray.Origin + ray.Direction * 10.f;
		}
	}

	bool PlaceAssets(ShellHost& host, EntityHandle parent, const Gizmo::Ray* ray) {
		EditorContext& context = host.Context();
		Scene* scene = context.GetEditedScene();
		if (!scene) return false;
		if (parent == entt::null) parent = context.PrefabRoot();
		const auto& files = context.GetDraggedAssets();
		// Scripts, audio sources and animators inherit the parent's space when available.
		bool twoD = context.IsEditorView2D();
		if (parent != entt::null) {
			const auto& registry = scene->GetRegistry();
			if (registry.all_of<Transform2DComponent>(parent)) twoD = true;
			else if (registry.all_of<Transform3DComponent>(parent)) twoD = false;
		}
		std::vector<Placement> items;
		for (const auto& file : files) {
			const auto path = Path::FromUtf8(file);
			if (context.IsEditingPrefab() && path.lexically_normal() == Path::FromUtf8(context.EditPath()).lexically_normal()) {
				host.ShowStatus("A prefab cannot contain itself.", StatusTone::Warning);
				return false;
			}
			const uint64_t id = AssetRegistry::GetOrCreateAssetUUID(file);
			if (!id) continue;
			Placement item{ id, AssetRegistry::GetKind(id), Path::ToUtf8(path.stem()), twoD, {} };
			if (item.Kind == AssetKind::Texture && !context.DraggedSlice().empty()) {
				for (const auto& sprite : AssetRegistry::ReadTextureMeta(file).Sprites) {
					if (sprite.Name != context.DraggedSlice() || sprite.W <= 0 || sprite.H <= 0) continue;
					item.Name = item.Slice = sprite.Name;
					item.Aspect = float(sprite.W) / float(sprite.H);
					break;
				}
				if (item.Slice.empty()) continue;
			}
			if (Prepare(item, path)) items.push_back(std::move(item));
		}
		if (items.empty()) {
			host.ShowStatus("Select an asset that can be attached to an entity", StatusTone::Warning);
			return false;
		}

		const bool needsDepth = ray && std::any_of(items.begin(), items.end(), [](const Placement& item) {
			return !item.TwoD || item.Kind == AssetKind::Prefab;
		});
		const auto point3D = needsDepth ? DropPoint(context, *ray, false) : glm::vec3(0);
		const auto point2D = ray ? glm::vec2(DropPoint(context, *ray, true)) : glm::vec2(0);
		const std::string label = items.size() == 1 ? items.front().Name : std::to_string(items.size()) + " assets";
		std::vector<EntityHandle> created;
		// Each new subtree snapshot already stores its parent and sibling index.
		context.RecordStructure("Place " + label, {}, [&] {
			auto& registry = scene->GetRegistry();
			for (const auto& item : items) {
				const EntityHandle root = Create(*scene, item);
				if (!scene->IsValid(root)) continue;
				if (parent != entt::null) scene->GetEntity(root).SetParent(scene->GetEntity(parent));
				if (ray) {
					if (!registry.any_of<Transform2DComponent, Transform3DComponent>(root))
						AddTransform(scene->GetEntity(root), context.IsEditorView2D());
					if (auto* transform = registry.try_get<Transform3DComponent>(root)) transform->Position = point3D;
					if (auto* transform = registry.try_get<Transform2DComponent>(root)) {
						transform->SetPosition(point2D);
						transform->Position = point2D;
					}
					scene->MarkTransformDirty(root);
				}
				EditorNames::EnsureEditorUniqueEntityNames(*scene, { root });
				created.push_back(root);
			}
			TransformHierarchySystem::Propagate(*scene);
			Transform3DHierarchySystem::Propagate(*scene);
			return created;
		});
		if (created.empty()) { host.ShowStatus("Could not instantiate " + label, StatusTone::Error); return false; }
		context.SetSelection(created);
		host.Invalidate();
		if (created.size() == files.size()) host.ShowStatus("Placed " + label);
		else host.ShowStatus("Placed " + std::to_string(created.size()) + " of " + std::to_string(files.size()) + " assets", StatusTone::Warning);
		return true;
	}
}
