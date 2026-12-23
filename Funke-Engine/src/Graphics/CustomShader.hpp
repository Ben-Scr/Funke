#pragma once
#include "Core/Export.hpp"

#include <glm/glm.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace Funke {

	// What a user .wgsl shader renders; selects the engine template its functions are inserted into.
	enum class ShaderTarget : uint8_t {
		Mesh3D = 0,
		Sprite2D = 1,
		UI = 2,
		PostProcess = 3,
		// Camera3D background: fn surface gets the view direction and returns the sky color.
		Skybox = 4,
		// GPU compute: `@compute @workgroup_size(...)` entry points dispatched from scripts (ComputeShader.hpp).
		Compute = 5
	};

	enum class ShaderBlend : uint8_t {
		Opaque = 0,
		Alpha = 1,
		Additive = 2
	};

	enum class ShaderCull : uint8_t {
		Back = 0,
		Front = 1,
		None = 2
	};

	enum class ShaderPropertyType : uint8_t {
		Float = 0,
		Vec2 = 1,
		Vec3 = 2,
		Vec4 = 3,
		// vec4 edited with a color picker; sRGB as authored, like every other color in the engine.
		Color = 4,
		Texture = 5,
		// Runtime RenderTexture with storage access (Mesh3D and Compute only); not saved with the material.
		StorageTexture = 6,
		// Runtime ComputeBuffer read as array<T> (Mesh3D and Compute only); not saved with the material.
		StorageBuffer = 7
	};

	// Formats a RenderTexture can have: the float formats every WebGPU device can write from a compute shader.
	enum class StorageTextureFormat : uint8_t {
		R32Float = 0,
		Rgba16Float = 1,
		Rgba32Float = 2
	};

	enum class StorageAccess : uint8_t {
		Read = 0,
		Write = 1,
		ReadWrite = 2
	};

	// What a texture property samples while the material assigns no texture.
	enum class ShaderDefaultTexture : uint8_t {
		White = 0,
		Black = 1,
		Gray = 2,
		// (0.5, 0.5, 1): a flat tangent-space normal.
		Normal = 3
	};

	struct FUNKE_API ShaderProperty {
		std::string Name;
		ShaderPropertyType Type = ShaderPropertyType::Float;
		glm::vec4 Default{ 0.0f };
		ShaderDefaultTexture DefaultTexture = ShaderDefaultTexture::White;
		bool HasRange = false;
		float Min = 0.0f;
		float Max = 0.0f;
		// Byte offset in the property uniform block (non-texture properties).
		uint32_t Offset = 0;
		// Index among the texture properties (texture properties only).
		uint32_t TextureSlot = 0;
		// Storage properties: index among them, texture format, access and the WGSL element type of a buffer
		// (ElementSize 0 = a user struct the engine cannot size).
		uint32_t StorageSlot = 0;
		StorageTextureFormat StorageFormat = StorageTextureFormat::Rgba16Float;
		StorageAccess Access = StorageAccess::Read;
		std::string ElementType;
		uint32_t ElementSize = 0;
		// `@property instance <type> <name>`: each renderer can have its own value, read as `instance.<name>`.
		bool PerInstance = false;
		// First component inside the instance vec4, and the name as MaterialInstanceValuesComponent stores it.
		uint32_t InstanceOffset = 0;
		uint64_t NameHash = 0;
		int Line = 0;

		int GetComponentCount() const;
	};

	struct FUNKE_API ShaderDiagnostic {
		int Line = 0;
		std::string Message;
		bool IsError = true;
	};

	// One `@compute @workgroup_size(x, y, z) fn <Name>` entry point of a Compute shader.
	struct FUNKE_API ComputeKernel {
		std::string Name;
		uint32_t WorkgroupSize[3] = { 1, 1, 1 };
		int Line = 0;
	};

	struct FUNKE_API ShaderDescription {
		std::string Name;
		ShaderTarget Target = ShaderTarget::Mesh3D;
		ShaderBlend Blend = ShaderBlend::Opaque;
		ShaderCull Cull = ShaderCull::Back;
		bool DepthWrite = true;
		std::vector<ShaderProperty> Properties;
		// Size of the property uniform block; at least 16 even without properties.
		uint32_t UniformSize = 16;
		uint32_t TextureCount = 0;
		bool HasVertexFunction = false;
		// Mesh3D: fn surface can `discard`, so the shadow and ambient occlusion passes run it too. Not set for
		// `@reflection` and `@sceneInputs` surfaces, whose extra bind groups those passes do not have.
		bool CutsOut = false;
		bool HasOwnShadowPass() const { return HasVertexFunction || CutsOut; }
		// The sun's shadow map is read at places the camera may not see, so every caster has to be in it.
		bool ReadsSunShadow = false;
		// `// @displacement`: the farthest fn vertex moves a vertex, in local units; widens editor picking.
		float Displacement = 0.0f;
		// `// @sceneInputs` (blended Mesh3D only): the surface reads a copy of the opaque scene behind it
		// (sampleSceneColor / sampleSceneDepth / sceneWorldPosition). Such surfaces draw last and never write depth.
		bool ReadsScene = false;
		// `// @reflection` (Mesh3D only): the surface reads the camera's planar reflection through group 3
		// (sampleReflection / hasReflection). Such surfaces are left out of the mirrored pass itself.
		bool ReadsReflection = false;
		// Floats used by the per-instance properties; 0 = the shader has none and draws with the usual streams.
		uint32_t InstanceFloats = 0;
		uint32_t StorageTextureCount = 0;
		uint32_t StorageBufferCount = 0;
		// Hash of the storage declarations; part of the bind group layout key.
		uint32_t StorageSignature = 0;
		// Compute only.
		std::vector<ComputeKernel> Kernels;

		const ShaderProperty* FindProperty(std::string_view name) const;
		// nullptr for an unknown name; an empty name is the first kernel.
		const ComputeKernel* FindKernel(std::string_view name) const;
		uint32_t GetStorageCount() const { return StorageTextureCount + StorageBufferCount; }
		// Caches material bind group and pipeline layouts: the texture count, unless storage properties change the layout.
		uint32_t GetLayoutKey() const { return GetStorageCount() == 0 ? TextureCount : (StorageSignature | 0x80000000u); }
	};

	struct FUNKE_API ShaderParseResult {
		ShaderDescription Description;
		std::vector<ShaderDiagnostic> Diagnostics;

		bool HasErrors() const;
	};

	// Reads the `// @name`, `// @target`, `// @blend`, `// @cull`, `// @depthWrite`, `// @displacement`, `// @sceneInputs`, `// @reflection` and `// @property` directives and
	// checks the user functions. Pure text work: WGSL errors are only found when the composed module is compiled.
	FUNKE_API ShaderParseResult ParseCustomShader(std::string_view source);

	FUNKE_API std::vector<ShaderDiagnostic> ValidateCustomShaderTextureBudget(const ShaderDescription& description,
		uint32_t maxTexturesPerStage, uint32_t maxSamplersPerStage);

	struct FUNKE_API ComposedShader {
		std::string Wgsl;
		// Line 1 of the user source is line UserLineOffset + 1 of Wgsl.
		int UserLineOffset = 0;
		int UserLineCount = 0;

		// User source line for a line of Wgsl; 0 when it lies in the generated template.
		int ToUserLine(int composedLine) const;
	};

	// Template prelude + the user source verbatim + entry points. Group 0 belongs to the target's renderer,
	// group 1 holds globals (binding 0), the property block (binding 1) and texture/sampler pairs (2 + 2 * slot).
	FUNKE_API ComposedShader ComposeCustomShader(const ShaderDescription& description, std::string_view userSource);

	// Magenta stand-in used while a shader has never compiled.
	FUNKE_API std::string_view GetFallbackShaderSource(ShaderTarget target);

	struct ShaderTemplate {
		const char* MenuName;
		const char* FileName;   // without extension
		const char* Source;
	};

	// Ready-made Skybox shaders the editor offers under Create: gradient, 6-sided (texture or color per cube face) and panoramic.
	FUNKE_API const std::vector<ShaderTemplate>& GetSkyboxShaderTemplates();

	FUNKE_API const char* ShaderTargetToString(ShaderTarget target);
	FUNKE_API const char* ShaderPropertyTypeToString(ShaderPropertyType type);

	inline constexpr uint32_t k_CustomShaderGroup = 1;
	inline constexpr uint32_t k_CustomShaderFirstTextureBinding = 2;
	inline constexpr uint32_t k_MaxShaderTextureProperties = 6;
	inline constexpr uint32_t k_CustomShaderFirstStorageBinding = 32;
	inline constexpr uint32_t k_MaxShaderStorageProperties = 8;
	// One vec4 of vertex input per draw instance.
	inline constexpr uint32_t k_MaxShaderInstanceFloats = 4;
	inline constexpr uint32_t k_MeshInstanceValuesLocation = 15;
	inline constexpr uint32_t k_SpriteInstanceValuesLocation = 9;

	// Matches `struct Globals` of the template.
	struct ShaderGlobals {
		glm::mat4 View{ 1.0f };
		glm::mat4 Projection{ 1.0f };
		glm::mat4 ViewProjection{ 1.0f };
		glm::mat4 InverseViewProjection{ 1.0f };
		glm::vec4 CameraPosition{ 0.0f };
		float Time = 0.0f;
		float DeltaTime = 0.0f;
		float Frame = 0.0f;
		float Padding = 0.0f;
		glm::vec4 ScreenSize{ 1.0f, 1.0f, 1.0f, 1.0f };
	};
	static_assert(sizeof(ShaderGlobals) == 304);

}
