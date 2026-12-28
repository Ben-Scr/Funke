#pragma once

#if defined(FNK_PLATFORM_WEB)
#include <webgpu/webgpu_cpp.h>
#include <cstring>
#include <memory>
#include <string>

namespace Funke {
	// Validation finishes on a later browser turn. The owner can disappear before the callback.
	struct WebValidation {
		bool Complete = false;
		std::string Error;

		static std::shared_ptr<WebValidation> End(const wgpu::Device& device) {
			auto result = std::make_shared<WebValidation>();
			device.PopErrorScope(wgpu::CallbackMode::AllowSpontaneous,
				[result](wgpu::PopErrorScopeStatus status, wgpu::ErrorType type, wgpu::StringView message) {
					if (status != wgpu::PopErrorScopeStatus::Success || type != wgpu::ErrorType::NoError) {
						if (message.data)
							result->Error.assign(message.data, message.length == WGPU_STRLEN ? std::strlen(message.data) : message.length);
						if (result->Error.empty()) result->Error = "WebGPU validation failed";
					}
					result->Complete = true;
				});
			return result;
		}
	};
}
#endif
