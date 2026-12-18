#include "Audio/Audio.h"
#include "Core/Log.h"

#include <AL/al.h>
#include <AL/alc.h>

#include <cstdio>
#include <cstring>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace {

// OpenAL entry points resolved at runtime.
struct Api {
    void* (*alcOpenDevice)(const char*) = nullptr;
    void* (*alcCreateContext)(void*, const int*) = nullptr;
    unsigned char (*alcMakeContextCurrent)(void*) = nullptr;
    void (*alcDestroyContext)(void*) = nullptr;
    unsigned char (*alcCloseDevice)(void*) = nullptr;
    void (*alGenBuffers)(int, unsigned int*) = nullptr;
    void (*alDeleteBuffers)(int, const unsigned int*) = nullptr;
    void (*alBufferData)(unsigned int, int, const void*, int, int) = nullptr;
    void (*alGenSources)(int, unsigned int*) = nullptr;
    void (*alDeleteSources)(int, const unsigned int*) = nullptr;
    void (*alSourcei)(unsigned int, int, int) = nullptr;
    void (*alSourcef)(unsigned int, int, float) = nullptr;
    void (*alSource3f)(unsigned int, int, float, float, float) = nullptr;
    void (*alSourcePlay)(unsigned int) = nullptr;
    int (*alGetSourcei)(unsigned int, int, int*) = nullptr;
    void (*alListener3f)(int, float, float, float) = nullptr;
    void (*alListenerfv)(int, const float*) = nullptr;
    int (*alGetError)() = nullptr;
};

Api api;

void* openLibrary(const char* name) {
#ifdef _WIN32
    return (void*)LoadLibraryA(name);
#else
    return dlopen(name, RTLD_NOW);
#endif
}

void* symbol(void* lib, const char* name) {
#ifdef _WIN32
    return (void*)GetProcAddress((HMODULE)lib, name);
#else
    return dlsym(lib, name);
#endif
}

bool readWav(const std::string& path, std::vector<unsigned char>& data, int& channels, int& rate) {
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    long size = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    if (size <= 44) {
        std::fclose(f);
        return false;
    }
    std::vector<unsigned char> raw((size_t)size);
    size_t got = std::fread(raw.data(), 1, raw.size(), f);
    std::fclose(f);
    if (got != raw.size()) return false;
    if (std::memcmp(raw.data(), "RIFF", 4) != 0 || std::memcmp(raw.data() + 8, "WAVE", 4) != 0) return false;

    channels = 1;
    rate = 22050;
    size_t pos = 12;
    size_t dataStart = 0, dataLen = 0;
    int bits = 16;
    while (pos + 8 <= raw.size()) {
        char id[5] = {0};
        std::memcpy(id, raw.data() + pos, 4);
        uint32_t len = 0;
        std::memcpy(&len, raw.data() + pos + 4, 4);
        size_t body = pos + 8;
        if (std::strcmp(id, "fmt ") == 0 && body + 16 <= raw.size()) {
            uint16_t ch = 0, b = 0;
            uint32_t r = 0;
            std::memcpy(&ch, raw.data() + body + 2, 2);
            std::memcpy(&r, raw.data() + body + 4, 4);
            std::memcpy(&b, raw.data() + body + 14, 2);
            channels = ch ? ch : 1;
            rate = r ? (int)r : 22050;
            bits = b ? b : 16;
        } else if (std::strcmp(id, "data") == 0) {
            dataStart = body;
            dataLen = len;
            if (dataStart + dataLen > raw.size()) dataLen = raw.size() - dataStart;
            break;
        }
        pos = body + len + (len & 1);
    }
    if (dataStart == 0 || dataLen == 0 || bits != 16) return false;
    data.assign(raw.begin() + (long)dataStart, raw.begin() + (long)(dataStart + dataLen));
    return true;
}

} // namespace

bool Audio::init() {
    if (ok_) return true;
    const char* names[] = {"soft_oal.dll", "OpenAL32.dll", "libopenal.so.1", "libopenal.so"};
    for (const char* n : names) {
        library_ = openLibrary(n);
        if (library_) break;
    }
    if (!library_) {
        LOG_INFO("audio: no OpenAL library found, running silent");
        return false;
    }
    bool sym = true;
    sym &= (api.alcOpenDevice = (decltype(api.alcOpenDevice))symbol(library_, "alcOpenDevice")) != nullptr;
    sym &= (api.alcCreateContext = (decltype(api.alcCreateContext))symbol(library_, "alcCreateContext")) != nullptr;
    sym &= (api.alcMakeContextCurrent = (decltype(api.alcMakeContextCurrent))symbol(library_, "alcMakeContextCurrent")) != nullptr;
    sym &= (api.alcDestroyContext = (decltype(api.alcDestroyContext))symbol(library_, "alcDestroyContext")) != nullptr;
    sym &= (api.alcCloseDevice = (decltype(api.alcCloseDevice))symbol(library_, "alcCloseDevice")) != nullptr;
    sym &= (api.alGenBuffers = (decltype(api.alGenBuffers))symbol(library_, "alGenBuffers")) != nullptr;
    sym &= (api.alDeleteBuffers = (decltype(api.alDeleteBuffers))symbol(library_, "alDeleteBuffers")) != nullptr;
    sym &= (api.alBufferData = (decltype(api.alBufferData))symbol(library_, "alBufferData")) != nullptr;
    sym &= (api.alGenSources = (decltype(api.alGenSources))symbol(library_, "alGenSources")) != nullptr;
    sym &= (api.alDeleteSources = (decltype(api.alDeleteSources))symbol(library_, "alDeleteSources")) != nullptr;
    sym &= (api.alSourcei = (decltype(api.alSourcei))symbol(library_, "alSourcei")) != nullptr;
    sym &= (api.alSourcef = (decltype(api.alSourcef))symbol(library_, "alSourcef")) != nullptr;
    sym &= (api.alSource3f = (decltype(api.alSource3f))symbol(library_, "alSource3f")) != nullptr;
    sym &= (api.alSourcePlay = (decltype(api.alSourcePlay))symbol(library_, "alSourcePlay")) != nullptr;
    sym &= (api.alGetSourcei = (decltype(api.alGetSourcei))symbol(library_, "alGetSourcei")) != nullptr;
    sym &= (api.alListener3f = (decltype(api.alListener3f))symbol(library_, "alListener3f")) != nullptr;
    sym &= (api.alListenerfv = (decltype(api.alListenerfv))symbol(library_, "alListenerfv")) != nullptr;
    sym &= (api.alGetError = (decltype(api.alGetError))symbol(library_, "alGetError")) != nullptr;
    if (!sym) {
        LOG_WARN("audio: OpenAL library is missing entry points, running silent");
        return false;
    }

    device_ = api.alcOpenDevice(nullptr);
    if (!device_) {
        LOG_INFO("audio: no output device, running silent");
        return false;
    }
    context_ = api.alcCreateContext(device_, nullptr);
    if (!context_ || !api.alcMakeContextCurrent(context_)) {
        LOG_WARN("audio: could not create an OpenAL context, running silent");
        return false;
    }

    sources_.resize(16, 0);
    api.alGenSources((int)sources_.size(), sources_.data());
    ok_ = true;
    LOG_INFO("audio: OpenAL ready, %zu sources", sources_.size());
    return true;
}

void Audio::shutdown() {
    if (ok_) {
        api.alDeleteSources((int)sources_.size(), sources_.data());
        if (!buffers_.empty()) {
            std::vector<unsigned int> ids;
            ids.reserve(buffers_.size());
            for (const Buffer& b : buffers_) ids.push_back(b.id);
            api.alDeleteBuffers((int)ids.size(), ids.data());
        }
        if (context_) api.alcDestroyContext(context_);
        if (device_) api.alcCloseDevice(device_);
    }
    buffers_.clear();
    sources_.clear();
    context_ = nullptr;
    device_ = nullptr;
    ok_ = false;
}

int Audio::load(const std::string& path) {
    if (!ok_) return -1;
    std::vector<unsigned char> data;
    int channels = 1, rate = 22050;
    if (!readWav(path, data, channels, rate)) {
        LOG_WARN("audio: could not read %s", path.c_str());
        return -1;
    }
    unsigned int id = 0;
    api.alGenBuffers(1, &id);
    int format = (channels == 1) ? AL_FORMAT_MONO16 : AL_FORMAT_STEREO16;
    api.alBufferData(id, format, data.data(), (int)data.size(), rate);
    Buffer b;
    b.id = id;
    b.duration = (float)data.size() / (float)(channels * 2 * rate);
    buffers_.push_back(b);
    return (int)buffers_.size() - 1;
}

void Audio::playAt(int sound, const glm::vec3& position, float gain, float pitch, bool relative) {
    if (!ok_ || sound < 0 || sound >= (int)buffers_.size() || sources_.empty()) return;
    // Reuse a finished source first, otherwise round-robin.
    unsigned int source = 0;
    for (size_t i = 0; i < sources_.size(); i++) {
        unsigned int candidate = sources_[(nextSource_ + i) % sources_.size()];
        int state = 0;
        api.alGetSourcei(candidate, AL_SOURCE_STATE, &state);
        if (state != AL_PLAYING) {
            source = candidate;
            nextSource_ = (nextSource_ + i + 1) % sources_.size();
            break;
        }
    }
    if (source == 0) {
        source = sources_[nextSource_];
        nextSource_ = (nextSource_ + 1) % sources_.size();
    }
    api.alSourcei(source, AL_BUFFER, (int)buffers_[(size_t)sound].id);
    api.alSourcef(source, AL_GAIN, gain);
    api.alSourcef(source, AL_PITCH, pitch);
    api.alSourcei(source, AL_SOURCE_RELATIVE, relative ? 1 : 0);
    if (relative) {
        api.alSource3f(source, AL_POSITION, position.x, position.y, position.z);
    } else {
        api.alSource3f(source, AL_POSITION, position.x, position.y, position.z);
    }
    api.alSourcePlay(source);
    plays_++;
}

void Audio::setListener(const glm::vec3& position, const glm::vec3& forward, const glm::vec3& up) {
    if (!ok_) return;
    api.alListener3f(AL_POSITION, position.x, position.y, position.z);
    float orientation[6] = {forward.x, forward.y, forward.z, up.x, up.y, up.z};
    api.alListenerfv(AL_ORIENTATION, orientation);
}

bool Audio::startLoop(int sound, float gain) {
    if (!ok_ || sound < 0 || sound >= (int)buffers_.size() || sources_.empty()) return false;
    if (loopSource_ == 0) {
        api.alGenSources(1, &loopSource_);
        if (loopSource_ == 0) return false;
    }
    api.alSourcei(loopSource_, AL_BUFFER, (int)buffers_[(size_t)sound].id);
    api.alSourcei(loopSource_, AL_LOOPING, 1);
    api.alSourcei(loopSource_, AL_SOURCE_RELATIVE, 1);
    api.alSource3f(loopSource_, AL_POSITION, 0.0f, 0.0f, 0.0f);
    api.alSourcef(loopSource_, AL_GAIN, gain);
    api.alSourcePlay(loopSource_);
    loopOn_ = true;
    return true;
}

void Audio::setLoopGain(float gain) {
    if (!ok_ || !loopOn_) return;
    api.alSourcef(loopSource_, AL_GAIN, gain);
}

bool Audio::startBuzz(int sound, float gain) {
    if (!ok_ || sound < 0 || sound >= (int)buffers_.size()) return false;
    if (buzzSource_ == 0) {
        api.alGenSources(1, &buzzSource_);
        if (buzzSource_ == 0) return false;
    }
    api.alSourcei(buzzSource_, AL_BUFFER, (int)buffers_[(size_t)sound].id);
    api.alSourcei(buzzSource_, AL_LOOPING, 1);
    api.alSourcei(buzzSource_, AL_SOURCE_RELATIVE, 0);
    api.alSourcef(buzzSource_, AL_GAIN, gain);
    api.alSourcePlay(buzzSource_);
    buzzOn_ = true;
    return true;
}

void Audio::setBuzz(const glm::vec3& position, float gain) {
    if (!ok_ || !buzzOn_) return;
    api.alSource3f(buzzSource_, AL_POSITION, position.x, position.y, position.z);
    api.alSourcef(buzzSource_, AL_GAIN, gain);
}

void Audio::stopAll() {
    if (!ok_) return;
    for (unsigned int s : sources_) api.alSourcei(s, AL_BUFFER, 0);
}

bool audioWavPlayable(const std::string& path, float* durationSeconds) {
    std::vector<unsigned char> data;
    int channels = 1, rate = 22050;
    if (!readWav(path, data, channels, rate)) return false;
    if (durationSeconds) *durationSeconds = (float)data.size() / (float)(channels * 2 * rate);
    return true;
}
