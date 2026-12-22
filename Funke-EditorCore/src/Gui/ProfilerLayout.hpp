#pragma once
#include <vector>

namespace Funke::ProfilerLayout {
	// Display labels can differ from persisted profiler module keys.
	struct ModuleDisplay {
		const char* RegisteredName;
		const char* DisplayLabel;
		const char* Unit; // "ms", "MB", or "" for counts
	};

	// Category layout. Order here is the panel's display order.
	struct Category {
		const char* Header;
		std::vector<ModuleDisplay> Modules;
	};

	inline const std::vector<Category>& GetCategoryLayout() {
		static const std::vector<Category> kLayout = {
			{
				"CPU Usage",
				{
					{ "Rendering", "Rendering",  "ms" },
					{ "Scripts",   "Scripts",    "ms" },
					{ "Physics",   "Physics",    "ms" },
					{ "VSync",     "VSync",      "ms" },
					{ "Others",    "Others",     "ms" },
				}
			},
			{
				"Rendering",
				{
					{ "Batches",          "Batches Count",          "" },
					{ "Triangles",        "Triangles Count",        "" },
					{ "Vertices",         "Vertices Count",         "" },
					{ "Rendered Sprites", "Rendered Sprites Count", "" },
				}
			},
			{
				"GPU",
				{
					{ "GPU", "Sprite Pass GPU Time", "ms" },
				}
			},
			{
				"Renderer 3D (CPU)",
				{
					{ "Renderer3D.RenderScene", "Render Scene", "ms" },
					{ "Renderer3D.Cull", "Culling", "ms" },
					{ "Renderer3D.SkinningPose", "Skinning Pose", "ms" },
					{ "Renderer3D.SkinningFallback", "Skinning CPU Fallback", "ms" },
					{ "Renderer3D.SkinningDispatch", "Skinning Dispatch", "ms" },
					{ "Renderer3D.Shadows", "Shadows", "ms" },
					{ "Renderer3D.Sky", "Sky", "ms" },
					{ "Renderer3D.Particles", "Particles", "ms" },
				}
			},
			{
				"Memory",
				{
					{ "Total Memory",   "Working Set",       "MB" },
					{ "Texture Memory", "Texture Memory",    "MB" },
					{ "Entity Count",   "Entity Count",      "" },
				}
			},
			{
				"Audio",
				{
					{ "Playing Sources", "Playing Audio Sources", "" },
				}
			},
			{
				"Animation",
				{
					{ "Animator",             "Animator",               "ms" },
					{ "Animator Poses",       "Animator Poses",         "" },
					{ "SkinnedMeshAnimation", "Skinned Mesh Animation", "ms" },
					{ "Skinned Poses",        "Skinned Poses",          "" },
				}
			},
			{
				"Frame Breakdown",
				{
					{ "Layer.OnUpdate",      "Layers Update",       "ms" },
					{ "UpdateScenes",        "Scene Updates",       "ms" },
					{ "OnPreRenderScenes",   "Scene PreRender",     "ms" },
					{ "Layer.OnPreRender",   "Layers PreRender",    "ms" },
					{ "Renderer2D.Begin",    "Renderer2D Begin",    "ms" },
					{ "GuiRenderer.Begin",   "GuiRenderer Begin",   "ms" },
					{ "GizmoRenderer.Begin", "GizmoRenderer Begin", "ms" },
					{ "Renderer2D.End",      "Renderer2D End",      "ms" },
					{ "GuiRenderer.End",     "GuiRenderer End",     "ms" },
					{ "GizmoRenderer.End",   "GizmoRenderer End",   "ms" },
					{ "Renderer2D.Collect",  "  R2D: Collect",      "ms" },
					{ "Renderer2D.Sort",     "  R2D: Sort",         "ms" },
					{ "Renderer2D.Upload",   "  R2D: Upload",       "ms" },
					{ "Renderer2D.UploadSetup", "    Setup / flush", "ms" },
					{ "Renderer2D.Encode",   "    Encode",          "ms" },
					{ "Renderer2D.WriteBuffer", "    Queue writes", "ms" },
					{ "Renderer2D.UploadBytes", "    Bytes written", "B" },
					{ "Renderer2D.Submit",   "  R2D: Submit",       "ms" },
					{ "Layer.OnPostRender",  "Layers PostRender",   "ms" },
					{ "SwapBuffers",         "Swap Buffers",        "ms" },
					{ "GPU.SurfaceAcquire",  "Surface Acquire",     "ms" },
					{ "GPU.FrameSubmit",     "Frame Submit (CPU)",  "ms" },
					{ "GPU.SurfacePresent",  "Surface Present",     "ms" },
					{ "Screenshot.Capture",  "Screenshot Capture",  "ms" },
				}
			},
			{
				"Gate Diagnostics",
				{
					{ "Editor.HierarchyRebuild", "Editor Hierarchy Rebuild", "ms" },
					{ "TransformHierarchy",      "Transform Hierarchy",      "ms" },
					{ "UILayout",                "UI Layout",                "ms" },
					{ "UIEvent.Update",          "UI Event Update",          "ms" },
					{ "ParticleUpdate",          "Particle Update",          "ms" },
					{ "UIFocus",                 "UI Focus",                 "ms" },
					{ "ManagedSceneSystem",       "Managed SceneSystem",       "ms" },
					{ "UIEvent.RefResolve",      "  UIEvent: RefResolve",    "ms" },
					{ "UIEvent.HitTest",         "  UIEvent: HitTest",       "ms" },
					{ "UIEvent.Visuals",         "  UIEvent: Visuals",       "ms" },
					{ "UIEvent.Widgets",         "  UIEvent: Widgets",       "ms" },
				}
			}
		};
		return kLayout;
	}
}
