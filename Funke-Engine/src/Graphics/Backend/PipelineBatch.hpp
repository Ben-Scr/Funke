#pragma once
#include <webgpu/webgpu_cpp.h>
#include <deque>
#include <functional>
#include <string>
#include <unordered_set>
#include <vector>

namespace Funke {

	// Creates several render pipelines at once on Dawn's worker threads. A cold shader cache costs hundreds of
	// milliseconds per lit shader, so a frame that needs several should not compile them one after the other.
	class PipelineBatch {
	public:
		// error is empty on success and pipeline null on failure.
		using Store = std::function<void(wgpu::RenderPipeline pipeline, const std::string& error)>;

		PipelineBatch() = default;
		~PipelineBatch() { Finish(); }
		PipelineBatch(const PipelineBatch&) = delete;
		PipelineBatch& operator=(const PipelineBatch&) = delete;

		// False in the browser, which cannot wait for a pipeline inside a frame.
		static bool IsSupported();

		// Starts one pipeline; store runs inside Finish on the calling thread. A second pipeline with the stages of one
		// already started is skipped (false): created later it takes the compiled shaders from the cache instead of
		// compiling twice.
		bool Add(const wgpu::Device& device, const wgpu::RenderPipelineDescriptor& descriptor, Store store);
		// The same for a pipeline that is only stored in out, which must outlive Finish. Created at once where IsSupported
		// is false.
		void Add(const wgpu::Device& device, const wgpu::RenderPipelineDescriptor& descriptor, wgpu::RenderPipeline& out);
		void Add(const wgpu::Device& device, const wgpu::ComputePipelineDescriptor& descriptor, wgpu::ComputePipeline& out);
		// Waits for every started pipeline.
		void Finish();
		// Stores the pipelines that are finished by now, without waiting for the others.
		void Poll();
		size_t PendingCount() const { return m_Entries.size(); }

	private:
		struct Entry {
			Store Done;
			wgpu::RenderPipeline Pipeline;
			wgpu::ComputePipeline Compute;
			wgpu::ComputePipeline* ComputeOut = nullptr;
			std::string Error;
			wgpu::Future Future;
			void Finish();
		};
		std::deque<Entry> m_Entries;  // callbacks hold pointers to entries
		std::unordered_set<std::string> m_Stages;
	};
}
