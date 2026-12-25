#include <Funke/Scripting.hpp>
#include <cmath>

using namespace Funke;

/// Layered sines instead of noise: cheap, never repeats audibly to the eye, and never flashes.
class TorchFlicker : public NativeScript {
public:
	void Start() override { m_Base = GetComponent<PointLightComponent>().Intensity; m_Phase = static_cast<float>(static_cast<uint32_t>(GetEntityHandle()) % 97) * 1.7f; }
	void Update() override {
		const float t = Time::GetElapsedTime() + m_Phase;
		GetComponent<PointLightComponent>().Intensity = m_Base * (1.0f + 0.11f * std::sin(t * 7.3f) + 0.08f * std::sin(t * 12.7f + 1.3f) + 0.06f * std::sin(t * 3.1f));
	}
private:
	float m_Base = 6.0f, m_Phase = 0.0f;
};
REGISTER_SCRIPT(TorchFlicker)
