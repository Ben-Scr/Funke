#include "pch.hpp"
#include "Graphics/Backend/PipelineBatch.hpp"
#include "Graphics/Backend/WebGPUBackend.hpp"
#include "Profiling/Profiler.hpp"

namespace Funke {
	namespace {
		std::string ToString(wgpu::StringView view) {
			if (!view.data) return {};
			return view.length == WGPU_STRLEN ? std::string(view.data) : std::string(view.data, view.length);
		}

		void AppendStage(std::string& key, const wgpu::ShaderModule& module, wgpu::StringView entryPoint) {
			key += std::to_string(reinterpret_cast<uintptr_t>(module.Get())) + ':' + ToString(entryPoint) + ';';
		}
	}

	bool PipelineBatch::IsSupported() {
#if defined(FNK_PLATFORM_WEB)
		return false;
#else
		return static_cast<bool>(WebGPUBackend::GetInstance());
#endif
	}

	void PipelineBatch::Add(const wgpu::Device& device, const wgpu::RenderPipelineDescriptor& descriptor, Store store) {
		std::string stages;
		if (descriptor.fragment) AppendStage(stages, descriptor.fragment->module, descriptor.fragment->entryPoint);
		else AppendStage(stages, descriptor.vertex.module, descriptor.vertex.entryPoint);
		if (!m_Stages.insert(std::move(stages)).second) return;
		Entry& entry = m_Entries.emplace_back();
		entry.Done = std::move(store);
		entry.Future = device.CreateRenderPipelineAsync(&descriptor, wgpu::CallbackMode::WaitAnyOnly,
			[&entry](wgpu::CreatePipelineAsyncStatus status, wgpu::RenderPipeline pipeline, wgpu::StringView message) {
				if (status == wgpu::CreatePipelineAsyncStatus::Success) entry.Pipeline = std::move(pipeline);
				else if (entry.Error = ToString(message); entry.Error.empty()) entry.Error = "unknown error";
			});
	}

	void PipelineBatch::Add(const wgpu::Device& device, const wgpu::RenderPipelineDescriptor& descriptor, wgpu::RenderPipeline& out) {
		if (!IsSupported()) {
			out = device.CreateRenderPipeline(&descriptor);
			return;
		}
		Add(device, descriptor, [&out, label = ToString(descriptor.label)](wgpu::RenderPipeline pipeline, const std::string& error) {
			if (!pipeline) FNK_CORE_ERROR_TAG("WebGPUApi", "Pipeline '{}' could not be created: {}", label, error);
			out = std::move(pipeline);
		});
	}

	void PipelineBatch::Add(const wgpu::Device& device, const wgpu::ComputePipelineDescriptor& descriptor, wgpu::ComputePipeline& out) {
		if (!IsSupported()) {
			out = device.CreateComputePipeline(&descriptor);
			return;
		}
		Entry& entry = m_Entries.emplace_back();
		entry.ComputeOut = &out;
		entry.Done = [label = ToString(descriptor.label)](wgpu::RenderPipeline, const std::string& error) {
			if (!error.empty()) FNK_CORE_ERROR_TAG("WebGPUApi", "Pipeline '{}' could not be created: {}", label, error);
		};
		entry.Future = device.CreateComputePipelineAsync(&descriptor, wgpu::CallbackMode::WaitAnyOnly,
			[&entry](wgpu::CreatePipelineAsyncStatus status, wgpu::ComputePipeline pipeline, wgpu::StringView message) {
				if (status == wgpu::CreatePipelineAsyncStatus::Success) entry.Compute = std::move(pipeline);
				else if (entry.Error = ToString(message); entry.Error.empty()) entry.Error = "unknown error";
			});
	}

	void PipelineBatch::Finish() {
		if (m_Entries.empty()) return;
		FUNKE_PROFILE_SCOPE("PipelineBatch.Finish");
		const wgpu::Instance instance = WebGPUBackend::GetInstance();
		for (Entry& entry : m_Entries) {
			wgpu::FutureWaitInfo wait{ entry.Future };
			instance.WaitAny(1, &wait, UINT64_MAX);
			if (entry.ComputeOut) *entry.ComputeOut = std::move(entry.Compute);
			entry.Done(std::move(entry.Pipeline), entry.Error);
		}
		m_Entries.clear();
		m_Stages.clear();
	}
}
