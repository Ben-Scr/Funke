#include "pch.hpp"
#include "Graphics/Renderer3D.hpp"
#include "Graphics/Renderer3DInternal.hpp"
#include "Components/Graphics/LightProbeVolumeComponent.hpp"
#include "Core/Application.hpp"
#include "Core/Time.hpp"
#include "Project/FunkeProject.hpp"
#include "Project/ProjectManager.hpp"
#include "Scene/Scene.hpp"
#include "Serialization/File.hpp"
#include "Serialization/Path.hpp"

#include <chrono>
#include <cstring>
#include <filesystem>
#include <format>
#include <map>
#include <string>

// Baked light probes: "<Scene>.lightprobes" next to the scene file holds what its Light Probe Volumes captured, so players
// start with settled light instead of drawing the scene into every probe again after each load. The console commands
// lightprobes.live and lightprobes.bake write it. The Editor never reads it: a scene that is being edited stays live.
namespace Funke {
	using namespace Renderer3DDetail;

	namespace {
		constexpr char k_Magic[4] = { 'F', 'L', 'P', 'B' };
		// Raise it when cs_probe changes the layout or the meaning of a probe's words.
		constexpr uint32_t k_Version = 1;
		constexpr uint32_t k_ProbeBytes = k_LightProbeWords * 4;

		struct BakedVolume {
			glm::dvec3 Center{ 0.0 };
			glm::dmat3 Axes{ 1.0 };
			glm::vec3 HalfSize{ 0.0f };
			float CaptureDistance = 0.0f;
			glm::ivec3 Counts{ 0 };
			uint32_t ProbeCount = 0;
			uint64_t LayerMask = 0;
		};
		static_assert(std::is_trivially_copyable_v<BakedVolume> && sizeof(BakedVolume) == 136);

		bool s_Live = false;

		std::string BakedFile(const Scene& scene) {
			const FunkeProject* project = ProjectManager::GetCurrentProject();
			if (!project) return {};
			const std::string path = project->GetSceneFilePath(scene.GetName());
			return path.empty() ? path : Path::ToUtf8(Path::FromUtf8(path).replace_extension(".lightprobes"));
		}
	}

	bool Renderer3D::GpuState::RestoreLightVolume(wgpu::Device device, const LightVolumeEntry& entry, float captureDistance) {
		if (s_Live || Application::IsEditor()) return false;
		const std::string path = BakedFile(*entry.Owner);
		if (path.empty() || !File::Exists(path)) return false;
		const std::vector<uint8_t> file = File::ReadAllBytes(path);
		size_t at = 0;
		auto read = [&](void* out, size_t bytes) {
			if (file.size() - at < bytes) return false;
			std::memcpy(out, file.data() + at, bytes);
			at += bytes;
			return true;
		};
		char magic[4]{};
		uint32_t version = 0, count = 0;
		if (!read(magic, sizeof(magic)) || std::memcmp(magic, k_Magic, sizeof(magic)) != 0 || !read(&version, sizeof(version))
			|| version != k_Version || !read(&count, sizeof(count))) return false;
		for (uint32_t i = 0; i < count; ++i) {
			BakedVolume baked;
			if (!read(&baked, sizeof(baked))) break;
			const size_t bytes = size_t(baked.ProbeCount) * k_ProbeBytes;
			if (file.size() - at < bytes) break;
			// A volume that was moved or changed since is captured live.
			const bool same = baked.ProbeCount == entry.ProbeCount && baked.Counts == entry.Counts && baked.LayerMask == entry.LayerMask
				&& baked.CaptureDistance == captureDistance && glm::length(baked.HalfSize - entry.HalfSize) < 1e-3f
				&& glm::length(baked.Center - entry.Center) < 1e-3
				&& glm::length(baked.Axes[0] - entry.Axes[0]) + glm::length(baked.Axes[1] - entry.Axes[1]) < 1e-4;
			if (same) {
				device.GetQueue().WriteBuffer(LightVolumeBuffer, sizeof(LightVolumeHeader) + uint64_t(entry.FirstProbe) * k_ProbeBytes,
					file.data() + at, bytes);
				return true;
			}
			at += bytes;
		}
		FNK_CORE_WARN_TAG("Renderer3D", "Light probes of scene '{}' do not fit its volumes any more and are captured again. Bake them again.",
			entry.Owner->GetName());
		return false;
	}

	void Renderer3D::CaptureLightProbesLive() {
		s_Live = true;
		// Every volume starts over like in a scene that was just loaded.
		if (m_Gpu) m_Gpu->LightVolumes = {};
	}

	std::string Renderer3D::BakeLightProbes() {
#if defined(FNK_PLATFORM_WEB)
		return "Light probes can only be baked in a desktop player.";
#else
		wgpu::Device device = WebGPUBackend::GetDevice();
		if (!m_Gpu || !device) return "No 3D renderer.";
		if (!s_Live) return "Run lightprobes.live first and wait until the light has settled.";
		GpuState& gpu = *m_Gpu;
		std::map<const Scene*, std::vector<const GpuState::LightVolumeEntry*>> scenes;
		for (const auto& entry : gpu.LightVolumes) {
			if (!entry.Used || Time::GetFrameCount() - entry.LastFrame > 1) continue;
			if (entry.RoundsLeft > 0) return "The probes are still being captured.";
			scenes[entry.Owner].push_back(&entry);
		}
		if (scenes.empty()) return "No Light Probe Volume is in use.";

		WebGPUBackend::FlushCommands();
		wgpu::BufferDescriptor desc{};
		desc.size = k_LightVolumeBufferSize;
		desc.usage = wgpu::BufferUsage::MapRead | wgpu::BufferUsage::CopyDst;
		desc.label = "renderer3d-light-volumes-read";
		wgpu::Buffer staging = device.CreateBuffer(&desc);
		if (!staging) return "No memory to read the probes.";
		wgpu::CommandEncoder encoder = device.CreateCommandEncoder();
		encoder.CopyBufferToBuffer(gpu.LightVolumeBuffer, 0, staging, 0, desc.size);
		const wgpu::CommandBuffer commands = encoder.Finish();
		device.GetQueue().Submit(1, &commands);
		bool mapped = false;
		wgpu::FutureWaitInfo wait{ staging.MapAsync(wgpu::MapMode::Read, 0, desc.size, wgpu::CallbackMode::WaitAnyOnly,
			[&mapped](wgpu::MapAsyncStatus status, wgpu::StringView) { mapped = status == wgpu::MapAsyncStatus::Success; }) };
		WebGPUBackend::GetInstance().WaitAny(1, &wait, UINT64_MAX);
		const auto* data = mapped ? static_cast<const uint8_t*>(staging.GetConstMappedRange(0, desc.size)) : nullptr;
		if (!data) return "Could not read the probes back.";

		std::string result;
		for (const auto& [scene, entries] : scenes) {
			std::vector<uint8_t> file;
			auto write = [&](const void* bytes, size_t size) {
				file.insert(file.end(), static_cast<const uint8_t*>(bytes), static_cast<const uint8_t*>(bytes) + size);
			};
			const uint32_t count = static_cast<uint32_t>(entries.size());
			uint32_t probes = 0;
			write(k_Magic, sizeof(k_Magic));
			write(&k_Version, sizeof(k_Version));
			write(&count, sizeof(count));
			for (const auto* entry : entries) {
				BakedVolume baked;
				std::memset(static_cast<void*>(&baked), 0, sizeof(baked));
				baked.Center = entry->Center;
				baked.Axes = entry->Axes;
				baked.HalfSize = entry->HalfSize;
				baked.CaptureDistance = entry->CaptureDistance;
				baked.Counts = entry->Counts;
				baked.ProbeCount = entry->ProbeCount;
				baked.LayerMask = entry->LayerMask;
				write(&baked, sizeof(baked));
				write(data + sizeof(LightVolumeHeader) + size_t(entry->FirstProbe) * k_ProbeBytes, size_t(entry->ProbeCount) * k_ProbeBytes);
				probes += entry->ProbeCount;
			}
			const std::string path = BakedFile(*scene);
			const bool saved = !path.empty() && File::WriteAllBytes(path, file);
			result += std::format("{}{}: {}", result.empty() ? "" : "\n", scene->GetName(),
				saved ? std::format("{} probes in {}", probes, path) : std::string("could not write the file"));
		}
		staging.Unmap();
		return result;
#endif
	}
}
