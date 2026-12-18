#include "GameShared/GameClasses/System/PC/CgsAudioOutputPC.h"
#include "GameShared/GameClasses/System/PC/CgsRwacCommandTracePC.h"

#include <SDL3/SDL.h>
#include <Windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <vector>

namespace CgsSystem
{
    namespace
    {
        SDL_AudioStream* gpStream = nullptr;
        SDL_AudioDeviceID gDevice = 0;
        int gRate = 0;
        int gChannels = 0;
        AudioOutputPC::FillFn gpFill = nullptr;
        AudioOutputPC::EngineFillFn gpEngineFill = nullptr;
        void* gpUser = nullptr;
        void* gpEngineUser = nullptr;
        std::mutex gMutex;
        std::condition_variable gIdle;
        unsigned gPrimaryActive = 0;
        unsigned gEngineActive = 0;
        std::vector<s16> gPrimary;
        std::vector<f32> gEngine;
        std::vector<s16> gOutput;
        std::atomic<long long> gToneFrames{0};
        std::atomic<unsigned> gTonePhase{0};

        void ToneFill(s16* output, int frames, void*)
        {
            for (int frame = 0; frame < frames; ++frame)
            {
                const long long remaining = gToneFrames.load(std::memory_order_relaxed);
                const f32 sample = remaining > 0
                    ? std::sin(static_cast<f32>(gTonePhase.fetch_add(1, std::memory_order_relaxed))
                               * 2.0f * 3.14159265358979323846f * 440.0f / 48000.0f) * 0.2f
                    : 0.0f;
                output[frame * 2] = output[frame * 2 + 1] = static_cast<s16>(sample * 32767.0f);
            }
            gToneFrames.fetch_sub(frames, std::memory_order_relaxed);
        }

        void SDLCALL AudioCallback(void*, SDL_AudioStream*, int additional, int)
        {
            if (CgsSystem::RwacCommandTracePC::Enabled())
            {
                static unsigned reports = 0;
                if (reports++ < 4)
                    std::fprintf(stderr, "[audio-sdl] callback bytes=%d frames=%d\n", additional,
                        additional / static_cast<int>(sizeof(s16) * 2));
            }
            const int frames = additional / static_cast<int>(sizeof(s16) * 2);
            if (frames <= 0) return;
            gPrimary.resize(static_cast<std::size_t>(frames) * 2);
            gEngine.resize(static_cast<std::size_t>(frames) * 2);
            gOutput.resize(static_cast<std::size_t>(frames) * 2);
            AudioOutputPC::FillFn fill;
            AudioOutputPC::EngineFillFn engineFill;
            void* user;
            void* engineUser;
            {
                std::lock_guard lock(gMutex);
                ++gPrimaryActive;
                ++gEngineActive;
                fill = gpFill;
                user = gpUser;
                engineFill = gpEngineFill;
                engineUser = gpEngineUser;
            }
            if (fill) fill(gPrimary.data(), frames, user);
            else std::memset(gPrimary.data(), 0, gPrimary.size() * sizeof(s16));
            std::memset(gEngine.data(), 0, gEngine.size() * sizeof(f32));
            if (engineFill)
                for (int offset = 0; offset < frames; offset += 256)
                    engineFill(gEngine.data() + static_cast<size_t>(offset) * 2,
                        std::min(256, frames - offset), engineUser);
            for (int index = 0; index < frames * 2; ++index)
            {
                const f32 mixed = static_cast<f32>(gPrimary[index]) / 32768.0f + gEngine[index];
                const f32 saturated = std::isfinite(mixed) ? std::clamp(mixed, -1.0f, 1.0f) : 0.0f;
                gOutput[index] = static_cast<s16>(saturated * 32767.0f);
            }
            SDL_PutAudioStreamData(gpStream, gOutput.data(), additional);
            {
                std::lock_guard lock(gMutex);
                --gPrimaryActive;
                --gEngineActive;
                if (!gPrimaryActive && !gEngineActive) gIdle.notify_all();
            }
        }
    }

    bool AudioOutputPC::Open(int sampleRate, int channels, FillFn fill, void* user)
    {
        if (gpStream && gRate == sampleRate && gChannels == channels)
        {
            std::lock_guard lock(gMutex);
            gpFill = fill;
            gpUser = user;
            return true;
        }
        Close();
        if (channels != 2 || sampleRate <= 0) return false;
        SDL_AudioSpec spec = {};
        spec.format = SDL_AUDIO_S16LE;
        spec.channels = channels;
        spec.freq = sampleRate;
        gpStream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, AudioCallback, nullptr);
        if (!gpStream)
        {
            std::fprintf(stderr, "[audio-sdl] SDL_OpenAudioDeviceStream failed: %s\n", SDL_GetError());
            return false;
        }
        gDevice = SDL_GetAudioStreamDevice(gpStream);
        gRate = sampleRate;
        gChannels = channels;
        gpFill = fill;
        gpUser = user;
        const bool resumed = SDL_ResumeAudioDevice(gDevice);
        if (resumed) CgsSystem::RwacCommandTracePC::MarkDeviceOpened();
        return resumed;
    }

    void AudioOutputPC::Close()
    {
        if (gpStream)
        {
            SDL_PauseAudioDevice(gDevice);
            SDL_DestroyAudioStream(gpStream);
        }
        gpStream = nullptr;
        gDevice = 0;
        gRate = 0;
        gChannels = 0;
        gpFill = nullptr;
        gpEngineFill = nullptr;
        gpUser = nullptr;
        gpEngineUser = nullptr;
        CgsSystem::RwacCommandTracePC::MarkDeviceClosed();
    }

    void AudioOutputPC::ReleasePrimaryFill()
    {
        std::unique_lock lock(gMutex);
        gpFill = nullptr;
        gpUser = nullptr;
        gIdle.wait(lock, [] { return gPrimaryActive == 0; });
    }

    bool AudioOutputPC::IsOpen()
    {
        return gpStream != nullptr;
    }

    int AudioOutputPC::GetOpenSampleRate()
    {
        return gRate;
    }

    void AudioOutputPC::SetFill(FillFn fill, void* user)
    {
        std::lock_guard lock(gMutex);
        gpFill = fill;
        gpUser = user;
    }

    void AudioOutputPC::SetEngineFill(EngineFillFn fill, void* user)
    {
        std::lock_guard lock(gMutex);
        gpEngineFill = fill;
        gpEngineUser = user;
    }

    void AudioOutputPC::ReleaseEngineFill()
    {
        std::unique_lock lock(gMutex);
        gpEngineFill = nullptr;
        gpEngineUser = nullptr;
        gIdle.wait(lock, [] { return gEngineActive == 0; });
    }

    void AudioOutputPC::PlayTestTone(float seconds)
    {
        if (!IsOpen()) Open(48000, 2, nullptr, nullptr);
        gTonePhase.store(0, std::memory_order_relaxed);
        gToneFrames.store(static_cast<long long>(seconds * 48000.0f), std::memory_order_relaxed);
        SetFill(ToneFill, nullptr);
    }

    void AudioOutputPC::NoteEngineFillTiming(unsigned int, unsigned int, unsigned int)
    {
    }
}
