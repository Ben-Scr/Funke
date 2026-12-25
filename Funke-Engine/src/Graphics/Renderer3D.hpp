#pragma once
#include "Core/Export.hpp"
#include "Core/GraphicsSettings.hpp"
#include "Collections/Color.hpp"
#include "Components/Graphics/Camera3DComponent.hpp"
#include "Graphics/PosColorVertex.hpp"
#include "Graphics/Gizmo.hpp"
#include "Graphics/RenderStatistics.hpp"
#include "Graphics/RenderViewOptions.hpp"
#include "Scene/EntityHandle.hpp"

#include <glm/glm.hpp>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <unordered_set>
#include <vector>

namespace Funke {
	class Framebuffer;
	class MultisampledScenePass;
	class ParticleSystem3DComponent;
	class Scene;
	class Shader;
	struct Particle3D;
	struct PostProcessing2DComponent;
	namespace WebGPUBackend { struct CurrentTargetInfo; }

	// Background and sky-ambient settings of the camera a view renders through.
	struct FUNKE_API Camera3DEnvironment {
		CameraBackground Background = CameraBackground::Skybox;
		Color ClearColor = Camera3DComponent{}.ClearColor;
		Color SkyTop = Camera3DComponent{}.SkyTopColor;
		Color SkyHorizon = Camera3DComponent{}.SkyHorizonColor;
		Color SkyGround = Camera3DComponent{}.SkyGroundColor;
		float SunSize = Camera3DComponent{}.SunSize;
		float SkyAmbient = Camera3DComponent{}.SkyAmbient;
		uint64_t SkyboxMaterial = 0;
		bool FogEnabled = false;
		Color FogColor = Camera3DComponent{}.FogColor;
		float FogStart = Camera3DComponent{}.FogStart;
		float FogEnd = Camera3DComponent{}.FogEnd;
		// Image-based lighting (Renderer3DEnvironment.cpp); see Camera3DComponent.
		bool EnvironmentLighting = false;
		uint64_t EnvironmentMap = 0;
		float EnvironmentIntensity = 1.0f;
		float EnvironmentRotation = 0.0f;
		float EnvironmentRefreshInterval = 0.0f;
		// Volumetric fog (Renderer3DVolumetricFog.cpp); see Camera3DComponent.
		bool VolumetricFog = false;
		Color VolumetricFogColor{ 1.0f, 1.0f, 1.0f, 1.0f };
		float VolumetricDensity = Camera3DComponent{}.VolumetricDensity;
		float VolumetricHeight = Camera3DComponent{}.VolumetricHeight;
		float VolumetricHeightFalloff = Camera3DComponent{}.VolumetricHeightFalloff;
		float VolumetricAnisotropy = Camera3DComponent{}.VolumetricAnisotropy;
		float VolumetricLightIntensity = Camera3DComponent{}.VolumetricLightIntensity;
		float VolumetricAmbient = Camera3DComponent{}.VolumetricAmbient;
		float VolumetricDistance = Camera3DComponent{}.VolumetricDistance;

		static Camera3DEnvironment FromCamera(const Camera3DComponent& camera);
	};

	struct MeshOutline3D {
		const Scene* Owner = nullptr;
		std::unordered_set<EntityHandle> Entities;
		Color Tint;
		bool Wireframe = false;
	};

	struct Camera3DView {
		glm::mat4 View{ 1.0f };
		glm::mat4 Projection{ 1.0f };
		glm::vec3 Position{ 0.0f };
        glm::dvec3 PositionRemainder{ 0.0 };
        Camera3DEnvironment Environment;
		// Set a stable key when alternating independently controlled views on one renderer.
		uint64_t LodViewId = 0;
		const MeshOutline3D* Outline = nullptr;

        glm::vec3 RenderOrigin() const { return glm::vec3(glm::floor((glm::dvec3(Position) + PositionRemainder) / 16.0) * 16.0); }
        glm::vec3 RelativePosition(const glm::vec3& origin) const { return glm::vec3(glm::dvec3(Position) + PositionRemainder - glm::dvec3(origin)); }
        glm::mat4 RelativeView(const glm::vec3& origin) const {
            glm::mat4 relative{ glm::mat3(View) };
            relative[3] = glm::vec4(-glm::mat3(View) * RelativePosition(origin), 1.0f);
            return relative;
        }
	};

	// Point/spot shadow budget use of the last view RenderMeshes drew (Lighting3D::k_LocalShadowTileBudget).
	struct LocalShadowStats {
		// Shadow-casting point/spot lights among the selected lights, those that got a map, and those over the budget.
		uint32_t Requested = 0;
		uint32_t Shadowed = 0;
		uint32_t Dropped = 0;
		uint32_t TilesUsed = 0;
		uint32_t TileSize = 0;
	};

	enum class SurfacePickStatus : uint8_t { None, Pending, Ready, Failed };

	struct SurfacePickHit {
		EntityHandle Entity = entt::null;
		// Nearest surface of one draw of the entity under the pixel, where the vertex stage put it.
		glm::vec3 WorldPosition{ 0.0f };
		// Depth-buffer value (0 near, 1 far) at the pixel.
		float Depth = 1.0f;
	};

	struct SurfacePickResult {
		// Drawn through their shader's fn vertex for the pick, whether they cover the pixel or not. Entities missing
		// here (no fn vertex, standard shader in this view, over the draw limit) still need bounds picking.
		std::vector<EntityHandle> Candidates;
		// Candidates covering the pixel; fragments that discard or return zero alpha don't count. One per draw.
		std::vector<SurfacePickHit> Hits;
		// More meshes qualified than one pick draws; the rest were left out of Candidates.
		bool Truncated = false;
	};

	class SurfacePick3D;

	// Forward renderer for MeshRendererComponent: procedural sky, up to GraphicsSettings::MaxLights directional/point/spot
	// lights, GGX shading with .material assets, one shadowed directional light plus opt-in point/spot shadows within a
	// per-view tile budget. Draws are instanced per (mesh, texture).
	// ParticleSystem3D billboards follow the meshes in their own unlit, depth-tested pass.
	// Draws into whatever target RenderApi has bound; the swap chain gets a renderer-owned depth buffer.
	class FUNKE_API Renderer3D {
	public:
		using SceneProvider = std::function<void(const std::function<void(Scene&)>&)>;

		Renderer3D();
		~Renderer3D();
		Renderer3D(const Renderer3D&) = delete;
		Renderer3D& operator=(const Renderer3D&) = delete;

		bool Initialize();
		void Shutdown();
		// The world origin moved by delta (WorldOrigin): what was captured or kept from the last frame stays usable.
		void ShiftOrigin(const glm::dvec3& delta);
		bool IsInitialized() const { return m_IsInitialized; }
		// Call after frame submission, when no render pass still reads cached mesh pointers.
		size_t PurgeUnusedMeshes(std::chrono::milliseconds maxIdle = std::chrono::seconds(2));

		// Rebuilds the material samplers when the texture quality or anisotropy changed.
		void SetGraphicsSettings(const GraphicsSettings& settings);
		const GraphicsSettings& GetGraphicsSettings() const { return m_Settings; }

		// Runtime path: clears the swap chain to the main Camera3D's background and draws every loaded scene through it.
		// Returns false (and touches nothing) when no loaded scene has a Camera3D.
		bool BeginFrame();
		void ResetViewFrame(bool explicitViews);
		bool HasRenderedThisFrame() const { return m_RenderedThisFrame; }
		void SetSceneProvider(SceneProvider provider) { m_SceneProvider = std::move(provider); }
		// The editor renders its own views from OnPreRender.
		void SetSkipBeginFrameRender(bool skip) { m_SkipBeginFrameRender = skip; }

		// Fills the bound target with the view's procedural sky when its background is Skybox; the sun disc follows
		// the main DirectionalLight of lightScene. Call after the clear and before RenderScenes.
		void RenderSky(const Camera3DView& view, Scene* lightScene);
		// The scenes one view draws share their lights, sun and shadow casters; without this a scene is lit by its own
		// only. The first DirectionalLight is the main one, looked for in cameraScene first, then in load order. Call
		// before the view's RenderSky and EndView after RenderScenes: the scenes must stay loaded in between.
		void BeginView(const SceneProvider& scenes, Scene* cameraScene);
		void EndView();
		void RenderWorldUI(Scene& scene, const Camera3DView& view);
		// Draws every scene given to BeginView as one: the opaque meshes of all of them, then their transparent meshes
		// sorted together, then their particles. Under RenderApi's PolygonMode::Wireframe: black mesh edges only (editor
		// Triangle/Mixed).
		void RenderScenes(const Camera3DView& view);
		// One scene alone, for previews and thumbnails. Scenes of one view drawn one by one would cover each other's
		// transparent meshes and particles.
		void RenderScene(Scene& scene, const Camera3DView& view);

		// Uploads the meshes, textures and material groups of root's MeshRenderers and SkinnedMeshRenderers (descendants
		// and disabled entities included) and compiles their shaders and color/shadow pipelines for the targets the
		// scene is next drawn into. A null root warms every renderer of the scene. Returns the number
		// of renderers queued. When a request finishes, its cost (pipelines, shader programs, milliseconds) and any shader
		// that did not compile and draws as the fallback are logged; the work is also the "Renderer3D.Prewarm" loading phase.
		size_t Prewarm(Scene& scene, EntityHandle root);

		// Baked light probes (Renderer3DLightProbeBake.cpp). Live: ignores the baked files from now on and captures all volumes
		// again. Bake writes the settled result next to the scene file and returns what it did or why it could not.
		void CaptureLightProbesLive();
		std::string BakeLightProbes();
		// Render and compute pipelines created by any Renderer3D so far.
		static size_t GetPipelineCreationCount();

		// Editor View picking of meshes whose material shader has fn vertex, which bounds picking can only approximate.
		// Arms a pick at ndc for the next time `scene` is drawn (a filled, lit view): it draws those meshes once more,
		// for the target pixel under ndc only, through their own vertex and fragment stages, and copies depth and alpha
		// back. Nothing ever waits for the GPU; poll after the frame's views are drawn until Ready or Failed.
		// A new request replaces one still in flight.
		void RequestSurfacePick(const Scene& scene, const glm::vec2& ndc);
		SurfacePickStatus PollSurfacePick(SurfacePickResult& outResult);
		void CancelSurfacePick();

		// Editor View toggle (also gates anti-aliasing); the Game View and the runtime keep it on.
		void SetPostProcessingEnabled(bool enabled) { m_PostProcessingEnabled = enabled; }
		bool IsPostProcessingEnabled() const { return m_PostProcessingEnabled; }
		void SetViewOptions(const RenderViewOptions& options) { m_ViewOptions = options; }
		const RenderViewOptions& GetViewOptions() const { return m_ViewOptions; }
		// With an effect enabled in `settings` (the camera's Post Processing) or anti-aliasing on, redirects drawing
		// into an intermediate target cleared to clearColor and returns true; EndPostProcess then runs anti-aliasing
		// and the effects into the original target. False = draw straight to the target and skip EndPostProcess.
		// MSAA4x draws into a 4x target that EndPostProcess resolves (straight into the original target without effects).
		// environment: the camera's, for effects that need the offscreen target (volumetric fog).
		bool BeginPostProcess(const PostProcessing2DComponent* settings, const Color& clearColor, const Camera3DEnvironment* environment = nullptr);
		void EndPostProcess();

		// Queued world-space lines, drawn and cleared by FlushLines (editor grid, selection bounds).
		void DrawLine(const glm::vec3& a, const glm::vec3& b, const Color& color);
		void DrawWireBox(const glm::mat4& transform, const glm::vec3& halfExtents, const Color& color);
		void DrawWireCircle(const glm::vec3& center, const glm::vec3& axisA, const glm::vec3& axisB, float radius, const Color& color, int segments = 48);
		void DrawGrid(const glm::vec3& center, int halfLineCount, float spacing, const Color& color);
		// Lines queued while on stay visible behind meshes: full color where visible, faded where hidden (collider gizmos).
		void SetLinesSeeThrough(bool seeThrough) { m_LinesSeeThrough = seeThrough; }
		void FlushLines(const Camera3DView& view, bool depthTested);
		// Append script gizmos for this view; FlushLines submits them with the other debug lines.
		void QueueGizmos(const Camera3DView& view, GizmoLayerMask layerMask);

		uint32_t GetDrawCallsCount() const { return m_DrawCalls; }
		uint32_t GetRenderedMeshCount() const { return m_RenderedMeshes; }
		uint32_t GetLightCount() const { return m_LightCount; }
		uint32_t GetRenderedParticleCount() const { return m_RenderedParticles; }
		// The live particles of a GPU-simulated system, as of its last drawn frame. Waits for the GPU: tests and diagnostics only.
		bool ReadGpuParticles(const ParticleSystem3DComponent& system, std::vector<Particle3D>& out);
		const LocalShadowStats& GetLocalShadowStats() const { return m_LocalShadowStats; }
		// Running totals since startup, not reset per frame (see CaptureRenderGeometryTotals).
		const RenderGeometryStats& GetGeometryTotals() const { return m_GeometryTotals; }

		static Camera3DView MakeView(const glm::mat4& cameraWorld, const Camera3DComponent& camera, float aspect);
        static Camera3DView MakePreciseView(const glm::dmat4& cameraWorld, const Camera3DComponent& camera, float aspect);
		// Aspect of the viewport passes are clipped to (letterbox-aware), falling back to the bound target.
		static float GetCurrentTargetAspect();
		static uint32_t GetShadowMapResolution(ShadowQualityLevel quality);
		// view mirrored at the plane through planePoint facing planeNormal, for a Planar Reflection: drawn left-right
		// flipped so triangles keep their winding, with an oblique near plane clipOffset below the plane so nothing under
		// it draws. False (outMirror untouched) when the camera is not above the plane.
		static bool MakePlanarReflectionView(const Camera3DView& view, const glm::dvec3& planePoint, const glm::vec3& planeNormal,
			float clipOffset, Camera3DView& outMirror);

	private:
		struct GpuState;
		struct PostProcessState;
		// The queued pass of the multisampled view drawing into this target, or null.
		void DrawSky(const Camera3DView& view, Scene* lightScene);
		void DrawQueuedSky();
		MultisampledScenePass* QueuedScenePass(const WebGPUBackend::CurrentTargetInfo& target) const;

		struct LightProbeCapture;
		// The mirrored pass of a Planar Reflection: it draws with the main view's lights, shadow cascades and render
		// origin, without `@reflection`/`@sceneInputs` surfaces and entities outside LayerMask.
		struct MirrorPass {
			const Camera3DView* Main = nullptr;
			uint64_t LayerMask = ~uint64_t(0);
			// Reflection probe faces: linear radiance without exposure and tone mapping.
			bool LinearOutput = false;
			// Light probe volume captures: `view` is a box around everything the probes see, drawn once per probe face.
			LightProbeCapture* Probes = nullptr;
		};
		void DrawScenes(std::span<Scene* const> scenes, const Camera3DView& view);
		void RenderMeshes(std::span<Scene* const> scenes, const Camera3DView& view, const MirrorPass* mirror = nullptr);
		// A custom shader samples sun shadows, maybe outside the view.
		bool SunShadowReadAnywhere() const;
		// The view's scenes when scene is one of them, else scene alone.
		std::span<Scene* const> GetLightScenes(Scene& scene);
		void RenderPlanarReflections(std::span<Scene* const> scenes, const Camera3DView& view);
		void RenderPlanarReflection(Scene& scene, const Camera3DView& view);
		// Traces the view's fog over the drawn depth; EndPostProcess lays it over the image (Renderer3DVolumetricFog.cpp).
		struct VolumetricFogInput;
		void TraceVolumetricFog(const Camera3DView& view, const VolumetricFogInput& input);
		// Returns the image with fog, or source when there is none.
		const Framebuffer* CompositeVolumetricFog(const Framebuffer& source);
		// Captures probes that are due and fills this view's probe list (Renderer3DReflectionProbes.cpp).
		void UpdateReflectionProbes(std::span<Scene* const> scenes, const Camera3DView& view);
		// Captures light probes that are due and lists this view's volumes (Renderer3DLightProbeVolumes.cpp).
		void UpdateLightProbeVolumes(std::span<Scene* const> scenes, const Camera3DView& view);
		void CaptureReflectionProbeFace(Scene& scene, const Camera3DView& view, const glm::dvec3& position, uint64_t layerMask, int face);
		void RenderParticles(std::span<Scene* const> scenes, const Camera3DView& view);
		struct SurfacePickFrame;
		void RecordSurfacePick(const SurfacePickFrame& source);
		void RunPrewarms(Scene& scene);

		// Scene is only compared, never dereferenced: a request for an unloaded scene simply expires.
		struct PrewarmRequest {
			const Scene* Owner = nullptr;
			EntityHandle Root = entt::null;
			int ExpiresAfterFrame = 0;
			size_t Renderers = 0;
			size_t Runs = 0;
			size_t Pipelines = 0;
			size_t Programs = 0;
			double Milliseconds = 0.0;
			std::vector<uint64_t> FailedShaders;
		};
		std::vector<PrewarmRequest> m_Prewarms;

		std::vector<Scene*> m_ViewScenes;
		Scene* m_SoloScene = nullptr;

		std::unique_ptr<GpuState> m_Gpu;
		std::unique_ptr<PostProcessState> m_PostProcess;
		std::unique_ptr<SurfacePick3D> m_SurfacePick;
		std::unique_ptr<Shader> m_MeshShader;
		std::unique_ptr<Shader> m_SkyShader;
		std::unique_ptr<Shader> m_ShadowShader;
		std::unique_ptr<Shader> m_LineShader;
		// Optional: without it particles are skipped but meshes still draw.
		std::unique_ptr<Shader> m_ParticleShader;
		SceneProvider m_SceneProvider;
		std::vector<PosColorVertex> m_Lines;
		std::vector<PosColorVertex> m_SeeThroughLines;
		std::vector<PosColorVertex> m_LineUpload;
		GraphicsSettings m_Settings;
		RenderViewOptions m_ViewOptions;

		uint32_t m_DrawCalls = 0;
		uint32_t m_RenderedMeshes = 0;
		uint32_t m_LightCount = 0;
		uint32_t m_RenderedParticles = 0;
		RenderGeometryStats m_GeometryTotals;
		LocalShadowStats m_LocalShadowStats;
		// Dropped count last reported in the log; the warning repeats only when it changes.
		uint32_t m_ReportedLocalShadowDrops = 0;
		bool m_IsInitialized = false;
		bool m_SkipBeginFrameRender = false;
		bool m_LinesSeeThrough = false;
		bool m_RenderedThisFrame = false;
		bool m_OwnDepthNeedsClear = true;
		bool m_PostProcessingEnabled = true;
	};

}
