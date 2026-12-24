#include "pch.hpp"
#include "Graphics/Shader.hpp"
#include "Graphics/SceneSurface2D.hpp"
#include "Graphics/Shaders/Sprites.hpp"
#include "Graphics/Shaders/PostProcessing.hpp"
#if FUNKE_WITH_3D
#include "Graphics/Shaders/LightProbeVolume.hpp"
#include "Graphics/Shaders/Mesh.hpp"
#include "Graphics/Shaders/Environment.hpp"
#endif

#include "Core/Log.hpp"
#include "Graphics/Backend/WebGPUBackend.hpp"
#include "Serialization/File.hpp"
#include "Serialization/Path.hpp"

#include <webgpu/webgpu_cpp.h>

#include <cstring>
#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>


namespace Funke {

	namespace {
		using namespace BuiltInShaders;

		struct BuiltIn {
			std::string_view Name;
			const char*      WGSL;
		};

		const BuiltIn k_BuiltIns[] = {
			{ "sprite",              k_SpriteWGSL              },
			{ "text",                k_TextWGSL                },
			{ "gizmo",               k_GizmoWGSL               },
#if FUNKE_WITH_3D
			{ "mesh",                MeshWGSL().c_str()        },
			{ "grid3d",              k_Grid3DWGSL              },
			{ "sky",                 k_SkyWGSL                 },
			{ "shadow3d",            k_Shadow3DWGSL            },
			{ "particle3d",          k_Particle3DWGSL          },
#endif
			{ "postblit",            k_PostBlitWGSL            },
			{ "postbloomthreshold",  k_PostBloomThresholdWGSL  },
			{ "postbloomblur",       k_PostBloomBlurWGSL       },
			{ "postbloomresample",   k_PostBloomResampleWGSL   },
			{ "postcomposite",       k_PostCompositeWGSL       },
			{ "postpixelated",       k_PostPixelatedWGSL       },
			{ "postfxaa",            k_PostFxaaWGSL            },
		};

		struct GpuShader {
			wgpu::ShaderModule Module;
			std::string        Name;
		};
		std::unordered_map<unsigned, GpuShader> g_Shaders;
		unsigned g_NextShaderId = 1;  // 0 reserved as "invalid"

		unsigned AllocateShaderSlot(GpuShader&& s) {
			unsigned id = g_NextShaderId++;
			if (id == 0) id = g_NextShaderId++;
			g_Shaders.emplace(id, std::move(s));
			return id;
		}

		void FreeShaderSlot(unsigned id) {
			if (id == 0) return;
			g_Shaders.erase(id);
		}

		// Stem extraction â€” strips path + extension, drops "Shader"
		// suffix, lowercases. Callers (WebGPUSpriteResources /
		// GizmoRenderer / TextRenderer) hit this to look up by name.
		std::string ExtractName(const std::string& path) {
			std::filesystem::path p(path);
			std::string stem = p.stem().string();
			static const std::string suffix = "Shader";
			if (stem.size() > suffix.size()
				&& stem.compare(stem.size() - suffix.size(), suffix.size(), suffix) == 0)
			{
				stem.erase(stem.size() - suffix.size());
			}
			for (char& c : stem) {
				if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
			}
			return stem;
		}

		const char* FindBuiltinWGSL(std::string_view name) {
			for (const BuiltIn& b : k_BuiltIns) {
				if (b.Name == name) return b.WGSL;
			}
			return nullptr;
		}

		std::string ResolveOnDiskWGSL(const std::string& name) {
			const std::string rel = std::string("FunkeAssets/Shaders/webgpu/") + name + ".wgsl";
			const std::string exeRel = Path::Combine(Path::ExecutableDir(), rel);
			if (File::Exists(exeRel)) return exeRel;
			if (File::Exists(rel)) return rel;
			return {};
		}

		wgpu::ShaderModule CompileWGSL(const std::string& name, std::string_view source) {
			wgpu::Device device = WebGPUBackend::GetDevice();
			if (!device) {
				FNK_CORE_ERROR_TAG("Shader",
					"CompileWGSL '{}' called before WebGPU device exists", name);
				return nullptr;
			}

			const std::string wgsl = WebGPUBackend::AdaptMeshWGSL(std::string(source));
			wgpu::ShaderSourceWGSL src{};
			src.code = wgsl.c_str();

			wgpu::ShaderModuleDescriptor desc{};
			desc.nextInChain = &src;
			desc.label = name.c_str();

			wgpu::ShaderModule module = device.CreateShaderModule(&desc);
			if (!module) {
				FNK_CORE_ERROR_TAG("Shader",
					"wgpu::Device::CreateShaderModule returned null for '{}'", name);
				return module;
			}
			// A WGSL error still yields a non-null error module; using it would invalidate every pipeline and
			// silently drop frames, and it would replace a working shader on hot reload.
			std::string compileErrors;
			if (!WebGPUBackend::ShaderModuleCompiled(module, &compileErrors)) {
				FNK_CORE_ERROR_TAG("Shader", "WGSL compile failed for '{}':\n{}", name, compileErrors);
				return nullptr;
			}
			return module;
		}
	}

	// â”€â”€ WebGPUBackend::LookupShader (declared in WebGPUBackend.hpp) â”€â”€â”€â”€â”€â”€â”€â”€â”€
	namespace WebGPUBackend {
		ShaderLookup LookupShader(unsigned shaderHandleId) {
			if (shaderHandleId == 0) return ShaderLookup{};
			auto it = g_Shaders.find(shaderHandleId);
			if (it == g_Shaders.end()) return ShaderLookup{};
			ShaderLookup out;
			out.Module = it->second.Module;
			out.Valid  = static_cast<bool>(out.Module);
			return out;
		}
	}

	// â”€â”€ Shader â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€

	Shader::Shader(const std::string& vsPath, const std::string& /*fsPath*/) {
		// fsPath ignored â€” WebGPU uses a single WGSL module; stem extracted from vsPath.
		const std::string name = ExtractName(vsPath);

		std::string wgslHolder;          // owns the on-disk source if loaded
		std::string_view wgslSource;     // points into the holder OR a built-in

		if (const char* builtin = FindBuiltinWGSL(name)) {
			wgslSource = builtin;
			// fs_surface of the 2D world shaders calls the shared surface helpers.
			if (name == "sprite" || name == "text") {
				wgslHolder = std::string(SceneSurface2D::k_SurfaceWGSL) + builtin;
				wgslSource = wgslHolder;
			}
		} else {
			const std::string path = ResolveOnDiskWGSL(name);
			if (path.empty()) {
				FNK_CORE_WARN_TAG("Shader",
					"No WGSL source for '{}' (no built-in, no FunkeAssets/Shaders/webgpu/{}.wgsl) â€” Shader will be invalid",
					name, name);
				return;
			}
			std::vector<uint8_t> bytes = File::ReadAllBytes(path);
			if (bytes.empty()) {
				FNK_CORE_WARN_TAG("Shader", "WGSL file empty: {}", path);
				return;
			}
			wgslHolder.assign(reinterpret_cast<const char*>(bytes.data()), bytes.size());
			wgslSource = wgslHolder;
		}

		wgpu::ShaderModule module = CompileWGSL(name, wgslSource);
		if (!module) return;

		GpuShader slot;
		slot.Module = std::move(module);
		slot.Name   = name;

		m_Program = AllocateShaderSlot(std::move(slot));
		m_IsValid = (m_Program != 0);
	}

	Shader::Shader(GLuint /*program*/) {}

	Shader::~Shader() {
		if (m_Program != 0) {
			FreeShaderSlot(m_Program);
			m_Program = 0;
			m_IsValid = false;
		}
	}

	Shader::Shader(Shader&& other) noexcept
		: m_Program(other.m_Program)
		, m_IsValid(other.m_IsValid)
	{
		other.m_Program = 0;
		other.m_IsValid = false;
	}

	Shader& Shader::operator=(Shader&& other) noexcept {
		if (this != &other) {
			if (m_Program != 0) FreeShaderSlot(m_Program);
			m_Program = other.m_Program;
			m_IsValid = other.m_IsValid;
			other.m_Program = 0;
			other.m_IsValid = false;
		}
		return *this;
	}

	Shader Shader::FromBinary(const std::string& binaryPath) {
		return Shader{ binaryPath, binaryPath };
	}

	bool Shader::ExportBinary(const std::string& /*outputPath*/) const {
		// No native binary representation worth exporting â€” WGSL text is
		// already the source-of-truth.
		return false;
	}

	Shader Shader::LoadWithBinaryCache(const std::string& /*binaryPath*/,
		const std::string& vsPath, const std::string& fsPath)
	{
		return Shader{ vsPath, fsPath };
	}

	void Shader::Submit() const {
		// WebGPU binds shader modules via wgpu::RenderPipeline at
		// pipeline-creation time, not per-draw. Submit stays a no-op.
	}

	GLuint Shader::LoadAndCompile(GLenum /*type*/, const std::string& /*path*/) {
		// Legacy single-stage helper from the OpenGL era â€” unused.
		return 0;
	}

}  // namespace Funke
