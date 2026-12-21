#pragma once
#include "Core/Export.hpp"

#include <cstdint>
#include <string_view>

namespace Funke {

	// Video files from disk (MP4/M4A/MP3 and what the platform decoder supports) played into a runtime texture that
	// any Image or SpriteRenderer can show; the sound goes through the audio engine and is the playback clock.
	// Decoding runs on a worker thread per player. Main-thread only. 0 is never a valid player.
	class FUNKE_API VideoPlayers {
	public:
		struct Info {
			int Width = 0;
			int Height = 0;
			float Length = 0.0f;
			bool HasVideo = false;
			bool HasAudio = false;
		};

		// UTF-8 path. Returns 0 when the file can't be opened or the platform has no decoder.
		// audioOnly skips the picture (listening to a video's sound track); the file then needs an audio track.
		static uint32_t Open(std::string_view path, bool audioOnly = false);
		static void Close(uint32_t player);
		static void CloseAll();
		// Freeze media clocks during an editor pause without losing individual play/pause state.
		static void SetSuspended(bool suspended);
		static bool IsValid(uint32_t player);
		static bool GetInfo(uint32_t player, Info& info);

		static bool Play(uint32_t player);
		// Keeps the position; Play continues from there.
		static void Pause(uint32_t player);
		static void Stop(uint32_t player);
		static bool IsPlaying(uint32_t player);
		// True once a non-looping player has shown its last frame.
		static bool IsAtEnd(uint32_t player);
		// True once a frame is in the texture (after Open and after every seek).
		static bool HasFrame(uint32_t player);

		static float GetTime(uint32_t player);
		static void Seek(uint32_t player, float seconds);

		static void SetVolume(uint32_t player, float volume);
		static float GetVolume(uint32_t player);
		static constexpr float MinPlaybackSpeed = 0.25f;
		static constexpr float MaxPlaybackSpeed = 4.0f;
		static void SetPlaybackSpeed(uint32_t player, float speed);
		static float GetPlaybackSpeed(uint32_t player);
		static void SetLooping(uint32_t player, bool looping);
		static bool IsLooping(uint32_t player);

		// Runtime texture UUID (Image/SpriteRenderer texture); 0 for audio-only files.
		static uint64_t GetTexture(uint32_t player);

		// Advances clocks, uploads due frames and detects the end; called once per frame by the application loop.
		// In the background (nothing rendered) uploadFrames is false: due frames are dropped, sound and end
		// detection keep running so a player can move on to the next track.
		static void Update(float deltaTime, bool uploadFrames = true);
	};

}
