#include <jni.h>
#include <oboe/Oboe.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace {
constexpr float kPi = 3.14159265358979323846f;
constexpr int32_t kRequestedSampleRate = 44100;
constexpr size_t kRingFrames = 16384;

class StereoRingBuffer {
public:
    bool write(float left, float right) noexcept {
        const uint64_t w = write_.load(std::memory_order_relaxed);
        const uint64_t r = read_.load(std::memory_order_acquire);
        if (w - r >= kRingFrames) return false;
        const size_t index = static_cast<size_t>(w % kRingFrames) * 2;
        data_[index] = left;
        data_[index + 1] = right;
        write_.store(w + 1, std::memory_order_release);
        return true;
    }

    void read(float* output, size_t frames) noexcept {
        const uint64_t r = read_.load(std::memory_order_relaxed);
        const uint64_t w = write_.load(std::memory_order_acquire);
        const size_t count = static_cast<size_t>(std::min<uint64_t>(w - r, frames));
        for (size_t i = 0; i < count; ++i) {
            const size_t index = static_cast<size_t>((r + i) % kRingFrames) * 2;
            output[i * 2] = data_[index];
            output[i * 2 + 1] = data_[index + 1];
        }
        if (count < frames) {
            std::fill(output + count * 2, output + frames * 2, 0.0f);
        }
        read_.store(r + count, std::memory_order_release);
    }

    void reset() noexcept {
        read_.store(0, std::memory_order_relaxed);
        write_.store(0, std::memory_order_relaxed);
    }

private:
    alignas(64) std::array<float, kRingFrames * 2> data_{};
    alignas(64) std::atomic<uint64_t> read_{0};
    alignas(64) std::atomic<uint64_t> write_{0};
};

class EffectsProcessor {
public:
    void prepare(int32_t sampleRate) {
        sampleRate_ = std::max(sampleRate, 22050);
        delayL_.assign(static_cast<size_t>(sampleRate_ * 1.5), 0.0f);
        delayR_.assign(static_cast<size_t>(sampleRate_ * 1.5), 0.0f);
        chorusL_.assign(static_cast<size_t>(sampleRate_ * 0.06) + 8, 0.0f);
        chorusR_.assign(static_cast<size_t>(sampleRate_ * 0.06) + 8, 0.0f);
        const std::array<int, 4> base = {149, 211, 263, 293};
        for (size_t i = 0; i < 4; ++i) {
            const size_t length = static_cast<size_t>(sampleRate_ * (0.021f + 0.009f * static_cast<float>(i))) + base[i];
            combL_[i].assign(length, 0.0f);
            combR_[i].assign(length + 17, 0.0f);
            combIndexL_[i] = 0;
            combIndexR_[i] = 0;
        }
        delayIndex_ = 0;
        chorusIndex_ = 0;
        chorusPhase_ = 0.0f;
    }

    void setEnabled(int effect, bool enabled) noexcept {
        if (effect == 0) delayEnabled_.store(enabled, std::memory_order_relaxed);
        if (effect == 1) reverbEnabled_.store(enabled, std::memory_order_relaxed);
        if (effect == 2) chorusEnabled_.store(enabled, std::memory_order_relaxed);
    }

    void setParameter(int effect, float value) noexcept {
        value = std::clamp(value, 0.0f, 1.0f);
        if (effect == 0) delayMix_.store(value, std::memory_order_relaxed);
        if (effect == 1) reverbMix_.store(value, std::memory_order_relaxed);
        if (effect == 2) chorusDepth_.store(value, std::memory_order_relaxed);
    }

    void setMaster(float value) noexcept {
        master_.store(std::clamp(value, 0.0f, 1.0f), std::memory_order_relaxed);
    }

    void process(float& left, float& right) noexcept {
        float l = left;
        float r = right;
        const float sr = static_cast<float>(sampleRate_);

        if (!delayL_.empty()) {
            const size_t delayFrames = std::min(delayL_.size() - 1, static_cast<size_t>(sr * 0.36f));
            const size_t readIndex = (delayIndex_ + delayL_.size() - delayFrames) % delayL_.size();
            const float delayedL = delayL_[readIndex];
            const float delayedR = delayR_[readIndex];
            delayL_[delayIndex_] = l + delayedL * 0.30f;
            delayR_[delayIndex_] = r + delayedR * 0.30f;
            if (delayEnabled_.load(std::memory_order_relaxed)) {
                const float mix = delayMix_.load(std::memory_order_relaxed);
                l += delayedL * mix;
                r += delayedR * mix;
            }
            delayIndex_ = (delayIndex_ + 1) % delayL_.size();
        }

        if (chorusEnabled_.load(std::memory_order_relaxed) && !chorusL_.empty()) {
            const float depth = chorusDepth_.load(std::memory_order_relaxed);
            const float lfo = 0.5f + 0.5f * std::sin(chorusPhase_);
            const size_t baseDelay = static_cast<size_t>(sr * 0.018f);
            const size_t modulation = static_cast<size_t>(sr * 0.006f * depth * lfo);
            const size_t delay = std::min(baseDelay + modulation, chorusL_.size() - 2);
            const size_t readIndex = (chorusIndex_ + chorusL_.size() - delay) % chorusL_.size();
            const float chorusLeft = chorusL_[readIndex];
            const float chorusRight = chorusR_[readIndex];
            chorusL_[chorusIndex_] = l;
            chorusR_[chorusIndex_] = r;
            l = l * 0.78f + chorusLeft * (0.22f + depth * 0.16f);
            r = r * 0.78f + chorusRight * (0.22f + depth * 0.16f);
            chorusIndex_ = (chorusIndex_ + 1) % chorusL_.size();
            chorusPhase_ += 2.0f * kPi * 0.65f / sr;
            if (chorusPhase_ > 2.0f * kPi) chorusPhase_ -= 2.0f * kPi;
        }

        if (reverbEnabled_.load(std::memory_order_relaxed)) {
            float wetL = 0.0f;
            float wetR = 0.0f;
            for (size_t i = 0; i < 4; ++i) {
                auto& lineL = combL_[i];
                auto& lineR = combR_[i];
                const float delayedL = lineL[combIndexL_[i]];
                const float delayedR = lineR[combIndexR_[i]];
                const float feedback = 0.70f + 0.035f * static_cast<float>(i);
                lineL[combIndexL_[i]] = l + delayedL * feedback;
                lineR[combIndexR_[i]] = r + delayedR * feedback;
                combIndexL_[i] = (combIndexL_[i] + 1) % lineL.size();
                combIndexR_[i] = (combIndexR_[i] + 1) % lineR.size();
                wetL += delayedL * 0.25f;
                wetR += delayedR * 0.25f;
            }
            const float mix = reverbMix_.load(std::memory_order_relaxed);
            l = l * (1.0f - mix * 0.45f) + wetL * mix;
            r = r * (1.0f - mix * 0.45f) + wetR * mix;
        }

        const float gain = master_.load(std::memory_order_relaxed);
        left = std::clamp(l * gain, -0.98f, 0.98f);
        right = std::clamp(r * gain, -0.98f, 0.98f);
    }

private:
    int32_t sampleRate_ = kRequestedSampleRate;
    std::vector<float> delayL_, delayR_, chorusL_, chorusR_;
    std::array<std::vector<float>, 4> combL_, combR_;
    std::array<size_t, 4> combIndexL_{}, combIndexR_{};
    size_t delayIndex_ = 0;
    size_t chorusIndex_ = 0;
    float chorusPhase_ = 0.0f;
    std::atomic<bool> delayEnabled_{true};
    std::atomic<bool> reverbEnabled_{false};
    std::atomic<bool> chorusEnabled_{false};
    std::atomic<float> delayMix_{0.30f};
    std::atomic<float> reverbMix_{0.24f};
    std::atomic<float> chorusDepth_{0.32f};
    std::atomic<float> master_{0.75f};
};

class AudioEngine final : public oboe::AudioStreamDataCallback, public oboe::AudioStreamErrorCallback {
public:
    int start(int32_t inputDeviceId, int32_t outputDeviceId) {
        stop();
        lastError_.clear();
        ring_.reset();
        peak_.store(0.0f, std::memory_order_relaxed);

        oboe::AudioStreamBuilder inputBuilder;
        inputBuilder.setDirection(oboe::Direction::Input)
            ->setDeviceId(inputDeviceId)
            ->setSampleRate(kRequestedSampleRate)
            ->setChannelCount(oboe::ChannelCount::Stereo)
            ->setFormat(oboe::AudioFormat::Float)
            ->setSharingMode(oboe::SharingMode::Shared)
            ->setPerformanceMode(oboe::PerformanceMode::LowLatency)
            ->setDataCallback(this)
            ->setErrorCallback(this);

        auto result = inputBuilder.openStream(inputStream_);
        if (result != oboe::Result::OK || !inputStream_) {
            lastError_ = std::string("Entrada USB: ") + oboe::convertToText(result);
            stop();
            return static_cast<int>(result);
        }

        const int32_t sampleRate = inputStream_->getSampleRate();
        const int32_t inputChannels = inputStream_->getChannelCount();
        if (inputStream_->getFormat() != oboe::AudioFormat::Float || inputChannels < 1 || inputChannels > 2) {
            lastError_ = "Formato ou quantidade de canais da entrada USB não compatível.";
            stop();
            return -1001;
        }
        effects_.prepare(sampleRate);

        oboe::AudioStreamBuilder outputBuilder;
        outputBuilder.setDirection(oboe::Direction::Output)
            ->setDeviceId(outputDeviceId)
            ->setSampleRate(sampleRate)
            ->setChannelCount(oboe::ChannelCount::Stereo)
            ->setFormat(oboe::AudioFormat::Float)
            ->setSharingMode(oboe::SharingMode::Shared)
            ->setPerformanceMode(oboe::PerformanceMode::LowLatency)
            ->setDataCallback(this)
            ->setErrorCallback(this);

        result = outputBuilder.openStream(outputStream_);
        if (result != oboe::Result::OK || !outputStream_) {
            lastError_ = std::string("Saída USB: ") + oboe::convertToText(result);
            stop();
            return static_cast<int>(result);
        }
        if (outputStream_->getFormat() != oboe::AudioFormat::Float ||
            outputStream_->getChannelCount() != 2 ||
            outputStream_->getSampleRate() != sampleRate) {
            lastError_ = "A saída USB precisa aceitar áudio estéreo Float na mesma taxa da entrada.";
            stop();
            return -1002;
        }

        running_.store(true, std::memory_order_release);
        result = inputStream_->requestStart();
        if (result != oboe::Result::OK) {
            lastError_ = std::string("Início da entrada: ") + oboe::convertToText(result);
            stop();
            return static_cast<int>(result);
        }
        result = outputStream_->requestStart();
        if (result != oboe::Result::OK) {
            lastError_ = std::string("Início da saída: ") + oboe::convertToText(result);
            stop();
            return static_cast<int>(result);
        }
        return 0;
    }

    void stop() {
        running_.store(false, std::memory_order_release);
        if (outputStream_) {
            outputStream_->requestStop();
            outputStream_->close();
            outputStream_.reset();
        }
        if (inputStream_) {
            inputStream_->requestStop();
            inputStream_->close();
            inputStream_.reset();
        }
    }

    void setEffectEnabled(int effect, bool enabled) { effects_.setEnabled(effect, enabled); }
    void setEffectParameter(int effect, float value) { effects_.setParameter(effect, value); }
    void setMaster(float value) { effects_.setMaster(value); }
    const std::string& lastError() const { return lastError_; }

    oboe::DataCallbackResult onAudioReady(
        oboe::AudioStream* stream, void* audioData, int32_t numFrames) override {
        if (!running_.load(std::memory_order_acquire)) return oboe::DataCallbackResult::Stop;

        if (stream->getDirection() == oboe::Direction::Input) {
            const auto* input = static_cast<const float*>(audioData);
            const int32_t channels = stream->getChannelCount();
            float peak = 0.0f;
            for (int32_t frame = 0; frame < numFrames; ++frame) {
                float left = input[frame * channels];
                float right = channels > 1 ? input[frame * channels + 1] : left;
                peak = std::max(peak, std::max(std::abs(left), std::abs(right)));
                effects_.process(left, right);
                ring_.write(left, right);
            }
            peak_.store(peak, std::memory_order_relaxed);
        } else {
            ring_.read(static_cast<float*>(audioData), static_cast<size_t>(numFrames));
        }
        return oboe::DataCallbackResult::Continue;
    }

    void onErrorBeforeClose(oboe::AudioStream*, oboe::Result error) override {
        lastError_ = std::string("Erro no áudio: ") + oboe::convertToText(error);
        running_.store(false, std::memory_order_release);
    }

    void onErrorAfterClose(oboe::AudioStream*, oboe::Result error) override {
        lastError_ = std::string("Dispositivo de áudio fechado: ") + oboe::convertToText(error);
        running_.store(false, std::memory_order_release);
    }

private:
    std::shared_ptr<oboe::AudioStream> inputStream_;
    std::shared_ptr<oboe::AudioStream> outputStream_;
    StereoRingBuffer ring_;
    EffectsProcessor effects_;
    std::atomic<bool> running_{false};
    std::atomic<float> peak_{0.0f};
    std::string lastError_;
};

AudioEngine gEngine;
} // namespace

extern "C" JNIEXPORT jint JNICALL
Java_app_ge100fxlab_MainActivity_nativeStart(JNIEnv*, jobject, jint inputDeviceId, jint outputDeviceId) {
    return gEngine.start(inputDeviceId, outputDeviceId);
}

extern "C" JNIEXPORT void JNICALL
Java_app_ge100fxlab_MainActivity_nativeStop(JNIEnv*, jobject) {
    gEngine.stop();
}

extern "C" JNIEXPORT void JNICALL
Java_app_ge100fxlab_MainActivity_nativeSetEffectEnabled(JNIEnv*, jobject, jint effect, jboolean enabled) {
    gEngine.setEffectEnabled(effect, enabled == JNI_TRUE);
}

extern "C" JNIEXPORT void JNICALL
Java_app_ge100fxlab_MainActivity_nativeSetEffectParameter(JNIEnv*, jobject, jint effect, jfloat value) {
    gEngine.setEffectParameter(effect, value);
}

extern "C" JNIEXPORT void JNICALL
Java_app_ge100fxlab_MainActivity_nativeSetMasterVolume(JNIEnv*, jobject, jfloat value) {
    gEngine.setMaster(value);
}

extern "C" JNIEXPORT jstring JNICALL
Java_app_ge100fxlab_MainActivity_nativeGetLastError(JNIEnv* env, jobject) {
    return env->NewStringUTF(gEngine.lastError().c_str());
}
