#pragma once
#include "Core/Export.hpp"
#include <miniaudio.h>

#include <cstdint>
#include <memory>
#include <string>

namespace Funke {

    struct AudioPcm;

    class FUNKE_API Audio {
    public:
        Audio() = default;
        ~Audio();

        Audio(const Audio&) = delete;
        Audio& operator=(const Audio&) = delete;
        Audio(Audio&& other) noexcept;
        Audio& operator=(Audio&& other) noexcept;

        // Returns once the clip can play. The tail of a long clip decodes in the background: its samples are
        // silence until then, while format, frame count and duration are final.
        bool LoadFromFile(const std::string& filepath);
        bool IsFullyDecoded() const;

        const void* GetData() const;
        ma_format GetFormat() const { return m_Format; }
        bool IsLoaded() const { return m_IsLoaded; }
        const std::string& GetFilepath() const { return m_Filepath; }


        uint32_t GetSampleRate() const;
        uint32_t GetChannels() const;
        uint64_t GetFrameCount() const;
        float GetDurationSeconds() const;

    private:
        std::shared_ptr<AudioPcm> m_Pcm;
        ma_format m_Format = ma_format_unknown;
        ma_uint32 m_Channels = 0;
        ma_uint32 m_SampleRate = 0;
        ma_uint64 m_FrameCount = 0;
        bool m_IsLoaded = false;
        std::string m_Filepath;

        void Cleanup();

        friend class AudioManager;
    };
}
