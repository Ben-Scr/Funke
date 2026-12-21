#pragma once

#include "Scripting/ScriptBindings.hpp"
#include "Scripting/ManagedStringBuffer.hpp"
#include "Scripting/ScriptBindingGuard.hpp"
#include "Scripting/ScriptEntityReference.hpp"
#include "Scene/Scene.hpp"
#include "Core/Log.hpp"
#include <string_view>

namespace Funke {
	Scene* GetScene();

	namespace ScriptBindingDetail {
		const ComponentInfo* FindComponentByName(std::string_view name);
		const ComponentInfo* FindComponentByName(const char* name);
		bool HasManagedComponent(Scene& scene, EntityHandle handle, const std::string& className);
		bool IsTransform2DComponentInfo(const ComponentInfo* info);

		inline int CopyCStringToBuffer(const char* value, char* outBuffer, int capacity)
		{
			return ScriptInterop::CopyStringToBuffer(value ? std::string_view(value) : std::string_view(), outBuffer, capacity);
		}

		void PopulateEntityBindings(NativeBindings& b);
		void PopulateQueriesBindings(NativeBindings& b);
		void PopulateSceneManagementBindings(NativeBindings& b);
		void PopulateMediaBindings(NativeBindings& b);
		void PopulatePresentationBindings(NativeBindings& b);
		void PopulateWidgetsBindings(NativeBindings& b);
		void PopulateLayoutBindings(NativeBindings& b);
		void PopulateFileBindings(NativeBindings& b);
	}
} // namespace Funke

// MUST swallow exceptions here: bindings are called via [UnmanagedCallersOnly] and unwinding
// through CoreCLR frames is UB. Allocations (std::string, JSON parse, etc.) can throw std::bad_alloc.
#define FNK_BINDING_TRY try
#define FNK_BINDING_CATCH(default_return)                                                  \
	catch (const std::exception& _fnk_ex) {                                                \
		FNK_CORE_ERROR_TAG("ScriptBinding", "exception in {}: {}", __func__, _fnk_ex.what()); \
		return default_return;                                                             \
	}                                                                                      \
	catch (...) {                                                                          \
		FNK_CORE_ERROR_TAG("ScriptBinding", "unknown exception in {}", __func__);          \
		return default_return;                                                             \
	}
// Void-return variant (no return statement in catch).
#define FNK_BINDING_CATCH_VOID                                                             \
	catch (const std::exception& _fnk_ex) {                                                \
		FNK_CORE_ERROR_TAG("ScriptBinding", "exception in {}: {}", __func__, _fnk_ex.what()); \
	}                                                                                      \
	catch (...) {                                                                          \
		FNK_CORE_ERROR_TAG("ScriptBinding", "unknown exception in {}", __func__);          \
	}

// IsValid re-check required: entity may be destroyed between ResolveEntityReference and the registry access.
#define GET_COMPONENT(Type, entityID, failReturn) \
	Scene* scene = nullptr; \
	EntityHandle handle = entt::null; \
	if (!ResolveEntityReference(entityID, scene, handle)) return failReturn; \
	if (!scene->IsValid(handle)) return failReturn; \
	if (!scene->HasComponent<Type>(handle)) return failReturn; \
	auto& comp = scene->GetComponent<Type>(handle)
