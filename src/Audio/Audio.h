#pragma once
#include <glm/glm.hpp>
#include <string>
#include <vector>

// Audio playback through OpenAL Soft, loaded at runtime so a missing driver or
// a headless build degrades to silence instead of failing to start.
//
// Every sound is a real recording loaded from the `audio` folder next to the
// executable; nothing is synthesised. See assets/audio/CREDITS.txt.
class Audio {
public:
    bool init();
    void shutdown();
    bool available() const { return ok_; }

    // Loads a mono/stereo 16-bit PCM wav. Returns an index, or -1 on failure.
    int load(const std::string& path);

    // position: world space when relative is false, listener space when true.
    void playAt(int sound, const glm::vec3& position, float gain, float pitch, bool relative);
    void setListener(const glm::vec3& position, const glm::vec3& forward, const glm::vec3& up);
    void stopAll();

    // A single looping bed (room tone). Returns false when audio is unavailable.
    bool startLoop(int sound, float gain);
    void setLoopGain(float gain);

    // A positional looping buzz that follows the nearest fixture.
    bool startBuzz(int sound, float gain);
    void setBuzz(const glm::vec3& position, float gain);

    // For the self test: how many sounds loaded and how many played so far.
    int loadedCount() const { return (int)buffers_.size(); }
    int playCount() const { return plays_; }

private:
    struct Buffer {
        unsigned int id = 0;
        float duration = 0.0f;
    };

    bool ok_ = false;
    void* library_ = nullptr;
    void* device_ = nullptr;
    void* context_ = nullptr;
    std::vector<Buffer> buffers_;
    std::vector<unsigned int> sources_;
    size_t nextSource_ = 0;
    int plays_ = 0;
    unsigned int loopSource_ = 0;
    bool loopOn_ = false;
    unsigned int buzzSource_ = 0;
    bool buzzOn_ = false;
};

// Parses a wav header without needing an audio device; used by the self test.
bool audioWavPlayable(const std::string& path, float* durationSeconds);
