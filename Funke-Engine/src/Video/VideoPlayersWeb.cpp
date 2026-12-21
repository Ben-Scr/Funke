#include "pch.hpp"
#include "Video/VideoPlayers.hpp"
#include <cmath>
#include "Video/VideoDecoder.hpp"

#if defined(FNK_PLATFORM_WEB)

#include "Audio/AudioManager.hpp"
#include "Graphics/Backend/WebGPUBackend.hpp"
#include "Graphics/Texture2D.hpp"
#include "Graphics/TextureManager.hpp"
#include "Serialization/File.hpp"

#include <emscripten/emscripten.h>
#include <webgpu/webgpu_cpp.h>

#include <algorithm>
#include <cctype>
#include <memory>
#include <unordered_map>

EM_JS_DEPS(funke_video, "$UTF8ToString");

// The browser has no MediaCodec or Media Foundation, but its <video> element decodes everything the browser plays
// (H.264/AAC MP4, WebM, MP3, ...). Each player is a detached element on a blob of the file's bytes; its sound goes
// straight to the browser's audio output, and each new picture is copied into the player's runtime texture on the GPU.

EM_JS(int, FunkeWeb_VideoOpen, (const uint8_t* bytes, int size, const char* mime), {
	const videos = Module.funkeVideos || (Module.funkeVideos = { next: 1, map: new Map() });
	const url = URL.createObjectURL(new Blob([HEAPU8.slice(bytes, bytes + size)], { type: UTF8ToString(mime) }));
	const el = document.createElement('video');
	const v = { el, url, frame: 0, shown: -1, lastTime: -1, ended: false, error: "", wantPlay: false, blocked: false };
	el.preload = 'auto';
	el.playsInline = true;
	el.addEventListener('loadeddata', () => { ++v.frame; });
	el.addEventListener('seeked', () => { ++v.frame; });
	el.addEventListener('ended', () => { v.ended = true; });
	el.addEventListener('error', () => { v.error = (el.error && el.error.message) || 'the browser cannot decode this file'; });
	el.src = url;
	el.load();
	const id = videos.next++;
	videos.map.set(id, v);
	return id;
});

EM_JS(void, FunkeWeb_VideoClose, (int id), {
	const v = Module.funkeVideos && Module.funkeVideos.map.get(id);
	if (!v) return;
	v.closed = true;
	v.el.pause();
	v.el.removeAttribute('src');
	v.el.load();
	URL.revokeObjectURL(v.url);
	Module.funkeVideos.map.delete(id);
});

EM_JS(void, FunkeWeb_VideoSetPlaying, (int id, int playing), {
	const v = Module.funkeVideos && Module.funkeVideos.map.get(id);
	if (!v) return;
	v.wantPlay = !!playing;
	if (!playing) { v.el.pause(); return; }
	v.ended = false;
	const started = v.el.play();
	if (!started || !started.catch) return;
	started.catch((error) => {
		if (error && error.name === 'NotAllowedError' && v.wantPlay && !v.closed) {
			// Autoplay with sound needs a user gesture: play muted now, unmute on the next tap or key press.
			v.blocked = true;
			v.el.muted = true;
			v.el.play().catch(() => {});
			const unlock = () => {
				removeEventListener('pointerdown', unlock, true);
				removeEventListener('keydown', unlock, true);
				v.blocked = false;
				v.el.muted = v.muted;
			};
			addEventListener('pointerdown', unlock, true);
			addEventListener('keydown', unlock, true);
		}
	});
});

EM_JS(void, FunkeWeb_VideoSeek, (int id, double seconds), {
	const v = Module.funkeVideos && Module.funkeVideos.map.get(id);
	if (!v) return;
	v.ended = false;
	v.el.currentTime = seconds;
});

EM_JS(void, FunkeWeb_VideoSetSpeed, (int id, float speed), {
	const v = Module.funkeVideos && Module.funkeVideos.map.get(id);
	if (v) v.el.playbackRate = speed;
});

EM_JS(void, FunkeWeb_VideoSetSound, (int id, float volume, int muted, int looping), {
	const v = Module.funkeVideos && Module.funkeVideos.map.get(id);
	if (!v) return;
	v.muted = !!muted;
	v.el.volume = Math.min(1, Math.max(0, volume));
	if (!v.blocked) v.el.muted = v.muted;
	v.el.loop = !!looping;
});

// state: current time, duration, ended (0/1), ready (0/1); returns 0 or 1 when the element failed.
EM_JS(int, FunkeWeb_VideoPoll, (int id, double* state), {
	const v = Module.funkeVideos && Module.funkeVideos.map.get(id);
	if (!v) return 1;
	const out = state >> 3;
	HEAPF64[out] = v.el.currentTime || 0;
	HEAPF64[out + 1] = isFinite(v.el.duration) ? v.el.duration : 0;
	HEAPF64[out + 2] = v.ended ? 1 : 0;
	HEAPF64[out + 3] = v.el.readyState >= 2 ? 1 : 0;
	return v.error ? 1 : 0;
});

// Copies the element's current picture into the texture when it changed; 1 when it did.
EM_JS(int, FunkeWeb_VideoUpload, (int id, void* device, void* texture, int width, int height), {
	const v = Module.funkeVideos && Module.funkeVideos.map.get(id);
	if (!v || v.el.readyState < 2) return 0;
	const time = v.el.currentTime;
	if (time === v.lastTime && v.frame === v.shown) return 0;
	const w = Math.min(width, v.el.videoWidth), h = Math.min(height, v.el.videoHeight);
	if (!w || !h) return 0;
	try {
		WebGPU.getJsObject(device).queue.copyExternalImageToTexture({ source: v.el }, { texture: WebGPU.getJsObject(texture) }, [w, h]);
	}
	catch (error) {
		if (!v.warned) { v.warned = true; console.warn('Funke: video frame copy failed', error); }
		return 0;
	}
	v.lastTime = time;
	v.shown = v.frame;
	return 1;
});

namespace Funke {

	namespace {
		uint32_t ReadU32(const uint8_t* p) { return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3]; }
		uint64_t ReadU64(const uint8_t* p) { return (uint64_t(ReadU32(p)) << 32) | ReadU32(p + 4); }

		// Calls visit(type, body, bodySize) for each box in [data, data + size).
		template <typename Visit>
		void ForEachBox(const uint8_t* data, size_t size, Visit&& visit) {
			size_t at = 0;
			while (at + 8 <= size) {
				uint64_t boxSize = ReadU32(data + at);
				size_t header = 8;
				if (boxSize == 1) {
					if (at + 16 > size) return;
					boxSize = ReadU64(data + at + 8);
					header = 16;
				}
				else if (boxSize == 0) {
					boxSize = size - at;
				}
				if (boxSize < header || boxSize > size - at) return;
				const uint32_t type = ReadU32(data + at + 4);
				visit(type, data + at + header, static_cast<size_t>(boxSize - header));
				at += static_cast<size_t>(boxSize);
			}
		}

		constexpr uint32_t Tag(const char (&s)[5]) { return (uint32_t(uint8_t(s[0])) << 24) | (uint32_t(uint8_t(s[1])) << 16) | (uint32_t(uint8_t(s[2])) << 8) | uint8_t(s[3]); }

		// Size, length and tracks from an MP4/MOV/M4A header, which the player needs before the element has loaded.
		bool ReadMp4Info(const std::vector<uint8_t>& bytes, VideoStreamInfo& info) {
			bool found = false;
			ForEachBox(bytes.data(), bytes.size(), [&](uint32_t type, const uint8_t* moov, size_t moovSize) {
				if (type != Tag("moov")) return;
				found = true;
				ForEachBox(moov, moovSize, [&](uint32_t child, const uint8_t* body, size_t bodySize) {
					if (child == Tag("mvhd") && bodySize >= 32) {
						const bool v1 = body[0] == 1;
						const uint32_t scale = ReadU32(body + (v1 ? 20 : 12));
						const uint64_t duration = v1 ? ReadU64(body + 24) : ReadU32(body + 16);
						if (scale) info.Duration = double(duration) / scale;
					}
					if (child != Tag("trak")) return;
					int width = 0, height = 0;
					uint32_t handler = 0;
					ForEachBox(body, bodySize, [&](uint32_t part, const uint8_t* data, size_t dataSize) {
						if (part == Tag("tkhd")) {
							const size_t at = data[0] == 1 ? 84 : 76;
							if (dataSize >= at + 8) {
								width = int(ReadU32(data + at) >> 16);
								height = int(ReadU32(data + at + 4) >> 16);
							}
						}
						else if (part == Tag("mdia")) {
							ForEachBox(data, dataSize, [&](uint32_t media, const uint8_t* hdlr, size_t hdlrSize) {
								if (media == Tag("hdlr") && hdlrSize >= 12) handler = ReadU32(hdlr + 8);
							});
						}
					});
					if (handler == Tag("vide") && width > 0 && height > 0 && !info.HasVideo) {
						info.HasVideo = true;
						info.Width = width;
						info.Height = height;
					}
					else if (handler == Tag("soun")) {
						info.HasAudio = true;
					}
				});
			});
			return found;
		}

		std::string MimeFor(const std::string& path) {
			std::string ext = path.substr(path.find_last_of('.') + 1);
			std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return char(std::tolower(c)); });
			if (ext == "webm") return "video/webm";
			if (ext == "mov") return "video/quicktime";
			if (ext == "m4a") return "audio/mp4";
			if (ext == "mp3") return "audio/mpeg";
			if (ext == "ogg" || ext == "oga") return "audio/ogg";
			if (ext == "wav") return "audio/wav";
			return "video/mp4";
		}

		struct Player {
			int Element = 0;
			VideoStreamInfo StreamInfo;
			uint64_t TextureUuid = 0;
			bool Playing = false;
			bool AtEnd = false;
			bool Looping = false;
			bool HasFrame = false;
			bool Failed = false;
			float Volume = 1.0f;
			float PlaybackSpeed = 1.0f;
			double Clock = 0.0;
		};

		std::unordered_map<uint32_t, std::unique_ptr<Player>> s_Players;
		uint32_t s_NextPlayerId = 1;
		bool s_Suspended = false;

		Player* Find(uint32_t id) {
			const auto it = s_Players.find(id);
			return it != s_Players.end() ? it->second.get() : nullptr;
		}

		void ApplySound(const Player& p) {
			FunkeWeb_VideoSetSound(p.Element, p.Volume * AudioManager::GetMasterVolume(), AudioManager::IsMuted() ? 1 : 0, p.Looping ? 1 : 0);
		}

		void Destroy(Player& p) {
			if (p.Element) FunkeWeb_VideoClose(p.Element);
			p.Element = 0;
			if (p.TextureUuid) TextureManager::DestroyRuntimeTexture(p.TextureUuid);
			p.TextureUuid = 0;
		}
	}

	uint32_t VideoPlayers::Open(std::string_view path, bool audioOnly) {
		if (path.empty()) return 0;
		const std::string file(path);
		std::vector<uint8_t> bytes = File::ReadAllBytes(file);
		if (bytes.empty()) {
			FNK_CORE_WARN_TAG("Video", "Could not open video '{}': the file is missing or empty.", path);
			return 0;
		}
		auto player = std::make_unique<Player>();
		VideoStreamInfo& info = player->StreamInfo;
		const bool mp4 = ReadMp4Info(bytes, info);
		if (audioOnly) {
			// Other audio formats have no header the engine reads; the element reports their length once loaded.
			info.HasVideo = false;
			info.HasAudio = info.HasAudio || !mp4;
		}
		else if (!info.HasVideo) {
			FNK_CORE_WARN_TAG("Video", "Could not open video '{}': on the web, videos need to be MP4 or MOV files with a video track.", path);
			return 0;
		}
		if (!info.HasVideo && !info.HasAudio) {
			FNK_CORE_WARN_TAG("Video", "'{}' has no playable video or audio track.", path);
			return 0;
		}
		if (info.HasVideo) {
			std::vector<uint8_t> black(static_cast<size_t>(info.Width) * info.Height * 4, 0);
			for (size_t i = 3; i < black.size(); i += 4) black[i] = 255;
			player->TextureUuid = TextureManager::CreateRuntimeTexture(info.Width, info.Height, black.data(), Filter::Bilinear);
			if (!player->TextureUuid) return 0;
		}
		player->Element = FunkeWeb_VideoOpen(bytes.data(), static_cast<int>(bytes.size()), MimeFor(file).c_str());
		ApplySound(*player);
		const uint32_t id = s_NextPlayerId++;
		s_Players.emplace(id, std::move(player));
		return id;
	}

	void VideoPlayers::Close(uint32_t player) {
		const auto it = s_Players.find(player);
		if (it == s_Players.end()) return;
		Destroy(*it->second);
		s_Players.erase(it);
	}

	void VideoPlayers::CloseAll() {
		for (auto& [id, player] : s_Players) Destroy(*player);
		s_Players.clear();
		s_Suspended = false;
	}

	void VideoPlayers::SetSuspended(bool suspended) {
		if (s_Suspended == suspended) return;
		s_Suspended = suspended;
		for (auto& [id, player] : s_Players) {
			if (player->Playing) FunkeWeb_VideoSetPlaying(player->Element, suspended ? 0 : 1);
		}
	}

	bool VideoPlayers::IsValid(uint32_t player) { return Find(player) != nullptr; }

	bool VideoPlayers::GetInfo(uint32_t player, Info& info) {
		const Player* p = Find(player);
		if (!p) return false;
		info.Width = p->StreamInfo.Width;
		info.Height = p->StreamInfo.Height;
		info.Length = static_cast<float>(p->StreamInfo.Duration);
		info.HasVideo = p->StreamInfo.HasVideo;
		info.HasAudio = p->StreamInfo.HasAudio;
		return true;
	}

	bool VideoPlayers::Play(uint32_t player) {
		Player* p = Find(player);
		if (!p || p->Failed) return false;
		if (p->AtEnd) {
			FunkeWeb_VideoSeek(p->Element, 0.0);
			p->Clock = 0.0;
		}
		p->Playing = true;
		p->AtEnd = false;
		ApplySound(*p);
		if (!s_Suspended) FunkeWeb_VideoSetPlaying(p->Element, 1);
		return true;
	}

	void VideoPlayers::Pause(uint32_t player) {
		if (Player* p = Find(player)) {
			p->Playing = false;
			FunkeWeb_VideoSetPlaying(p->Element, 0);
		}
	}

	void VideoPlayers::Stop(uint32_t player) {
		if (Player* p = Find(player)) {
			Pause(player);
			Seek(player, 0.0f);
		}
	}

	bool VideoPlayers::IsPlaying(uint32_t player) {
		const Player* p = Find(player);
		return p && p->Playing;
	}

	bool VideoPlayers::IsAtEnd(uint32_t player) {
		const Player* p = Find(player);
		return p && p->AtEnd;
	}

	bool VideoPlayers::HasFrame(uint32_t player) {
		const Player* p = Find(player);
		return p && p->HasFrame;
	}

	float VideoPlayers::GetTime(uint32_t player) {
		const Player* p = Find(player);
		return p ? static_cast<float>(p->Clock) : 0.0f;
	}

	void VideoPlayers::Seek(uint32_t player, float seconds) {
		Player* p = Find(player);
		if (!p) return;
		double target = std::max(0.0, double(seconds));
		if (p->StreamInfo.Duration > 0.0) target = std::min(target, p->StreamInfo.Duration);
		FunkeWeb_VideoSeek(p->Element, target);
		p->Clock = target;
		p->AtEnd = false;
		p->HasFrame = false;
	}

	void VideoPlayers::SetVolume(uint32_t player, float volume) {
		if (Player* p = Find(player)) {
			p->Volume = std::max(0.0f, volume);
			ApplySound(*p);
		}
	}

	float VideoPlayers::GetVolume(uint32_t player) {
		const Player* p = Find(player);
		return p ? p->Volume : 0.0f;
	}

	void VideoPlayers::SetPlaybackSpeed(uint32_t player, float speed) {
		if (Player* p = Find(player)) {
			p->PlaybackSpeed = std::isfinite(speed) ? std::clamp(speed, MinPlaybackSpeed, MaxPlaybackSpeed) : 1.0f;
			FunkeWeb_VideoSetSpeed(p->Element, p->PlaybackSpeed);
		}
	}

	float VideoPlayers::GetPlaybackSpeed(uint32_t player) {
		const Player* p = Find(player);
		return p ? p->PlaybackSpeed : 0.0f;
	}

	void VideoPlayers::SetLooping(uint32_t player, bool looping) {
		if (Player* p = Find(player)) {
			p->Looping = looping;
			ApplySound(*p);
		}
	}

	bool VideoPlayers::IsLooping(uint32_t player) {
		const Player* p = Find(player);
		return p && p->Looping;
	}

	uint64_t VideoPlayers::GetTexture(uint32_t player) {
		const Player* p = Find(player);
		return p ? p->TextureUuid : 0;
	}

	void VideoPlayers::Update(float, bool uploadFrames) {
		if (s_Suspended) return;
		const wgpu::Device device = WebGPUBackend::GetDevice();
		for (auto& [id, player] : s_Players) {
			Player& p = *player;
			double state[4]{};
			if (FunkeWeb_VideoPoll(p.Element, state) && !p.Failed) {
				p.Failed = true;
				p.Playing = false;
				FNK_CORE_WARN_TAG("Video", "The browser could not play a video; see the browser console.");
			}
			p.Clock = state[0];
			if (state[1] > 0.0) p.StreamInfo.Duration = state[1];
			// Master volume and mute follow the engine's audio settings.
			ApplySound(p);
			if (p.Playing && state[2] != 0.0 && !p.Looping) {
				p.Playing = false;
				p.AtEnd = true;
			}
			if (!uploadFrames || !p.TextureUuid || !device || state[3] == 0.0) continue;
			Texture2D* texture = TextureManager::GetTexture(TextureManager::LoadTextureByUUID(p.TextureUuid));
			if (!texture) continue;
			const wgpu::Texture target = WebGPUBackend::LookupTexture2DTexture(texture->GetHandle());
			if (target && FunkeWeb_VideoUpload(p.Element, device.Get(), target.Get(), p.StreamInfo.Width, p.StreamInfo.Height)) {
				p.HasFrame = true;
			}
		}
	}

}

#endif
