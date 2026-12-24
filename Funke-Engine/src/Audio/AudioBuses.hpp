#pragma once
#include "Core/Export.hpp"

#include <cstdint>

namespace Funke {

	struct AudioBusSettings {
		float Volume = 1.0f;
		// 12 dB per octave above this frequency; 0 = off.
		float LowPassHz = 0.0f;
	};

	// Mixing buses between the sounds and the output: a sound plays into a bus, a bus into its parent. Each applies its
	// volume and low-pass to everything it carries, child buses included.
	// Main-thread only. The audio callback reads parameters from atomics and glides to them over about 10 ms; it never
	// allocates or waits. Bus 0 is the output itself; ids are not reused within a process.
	class FUNKE_API AudioBuses {
	public:
		static constexpr uint32_t Output = 0;
		static constexpr uint32_t MaxBuses = 64;
		static constexpr float MaxVolume = 4.0f;

		// 0 when audio is off, the parent is unknown, or MaxBuses exist.
		static uint32_t Create(uint32_t parent = Output, const AudioBusSettings& settings = {});
		// False for an unknown bus or parent, or when the parent is the bus itself or below it.
		static bool Configure(uint32_t bus, uint32_t parent, const AudioBusSettings& settings);
		// Its child buses and playing sounds move to its parent.
		static bool Destroy(uint32_t bus);
		static void DestroyAll();

		static bool IsValid(uint32_t bus);
		static uint32_t GetParent(uint32_t bus);
		static AudioBusSettings GetSettings(uint32_t bus);
		static uint32_t GetCount();

		// Connects a sound's output node (ma_node*) to the bus; an unknown bus is the output.
		static void Route(void* node, uint32_t bus);
	};

}
