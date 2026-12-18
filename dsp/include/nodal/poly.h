#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>

#include "mpe.h"

namespace nodal {

// POLY: the notes of a chord, on the semitone grid. A piano (a guitar, a harp, a cheap keyboard) plays
// tempered notes: what has to be found is WHICH keys sound, never a continuous pitch, so nothing can drift
// or jump between two notes.
//
// Which keys sound: JIT-MPE (mpe.h), a small causal network trained on piano, guitar, strings and voices,
// every 20 ms, 88 keys.
//
// The notes on top of it (as Guitarcatcher does with MPE: nothing is committed once for all): a key starts
// when the network hears it (presence over the SENSITIVITY threshold) and its own level is over the GATE;
// from then on its volume IS its own level, measured on its three bands every 20 ms, so a piano note fades
// as the string does and a key heard by mistake stays as quiet as what was heard. It ends when the network
// stops hearing it (two frames in a row) or when it has fallen 20 dB under its peak (the pedal's ringing).
// A new attack on a sounding key (the network's onset head, the level back near its peak) strikes it again.
class PolyTracker {
public:
    static constexpr int kLow = MultiPitch::kLowMidi, kHigh = MultiPitch::kLowMidi + MultiPitch::kNotes - 1;  // A0 .. C8
    static constexpr int kKeys = kHigh - kLow + 1;
    static constexpr float kDropDb = 20.0f;  // a note ends this far under its peak

    struct Key {
        bool on = false;
        bool attack = false;    // started or struck again this hop
        float level = 0.0f;     // its own level (linear RMS), smoothed between frames
        float target = 0.0f;    // its level at the last frame
        float peakDb = -200.0f;
        int offFrames = 0;
    };

    // The weights every new tracker loads (set once, before the engines are made; the bytes must outlive them).
    static void setDefaultModel(const void* data, size_t size) { defaultData() = data; defaultSize() = size; }

    PolyTracker() : net_(std::make_unique<MultiPitch>()) {
        if (defaultData() != nullptr) net_->load(defaultData(), defaultSize());
    }

    // The network's weights (resources/jitmpe/S-s1.safetensors). Without them POLY plays nothing.
    bool loadModel(const void* data, size_t size) {
        const bool ok = net_->load(data, size);
        if (ok && sampleRate_ > 0.0f) net_->prepare(sampleRate_);
        return ok;
    }
    bool ready() const { return net_->loaded(); }

    void prepare(float sampleRate, int hop) {
        sampleRate_ = sampleRate;
        // Level smoothing between two 20 ms frames, per hop (~10 ms).
        smooth_ = 1.0f - std::exp(-float(hop) / (0.010f * sampleRate));
        if (net_->loaded()) net_->prepare(sampleRate);
        reset();
    }
    void reset() {
        if (net_->loaded()) net_->reset();
        for (auto& k : keys_) k = Key{};
        fresh_ = false;
    }
    void push(float x) {
        if (net_->loaded() && net_->push(x)) fresh_ = true;
    }
    // floorDb: GATE (the quietest note that may start). sensitivity 0..1: the presence threshold (0.5 = the
    // released calibration; higher hears more of the quiet notes, lower only the clear ones).
    void setThresholds(float floorDb, float sensitivity) {
        floorDb_ = floorDb;
        onLogit_ = 2.0f * (0.5f - std::clamp(sensitivity, 0.0f, 1.0f));
    }

    // Once per hop: a new frame of the network (every 20 ms) updates the keys; between frames their levels
    // glide towards the frame's.
    void analyse() {
        for (auto& k : keys_) k.attack = false;
        if (fresh_) {
            fresh_ = false;
            frame();
        }
        for (auto& k : keys_) {
            if (k.target > k.level) k.level = k.target;  // rises at once (an attack)
            else k.level += smooth_ * (k.target - k.level);
        }
    }

    const Key& key(int midi) const { return keys_[size_t(std::clamp(midi, kLow, kHigh) - kLow)]; }
    float tuningCents() const { return 0.0f; }

private:
    static const void*& defaultData() { static const void* d = nullptr; return d; }
    static size_t& defaultSize() { static size_t n = 0; return n; }

    void frame() {
        for (int p = 0; p < kKeys; ++p) {
            Key& k = keys_[size_t(p)];
            const float lg = net_->logit(p, 0), db = net_->levelDb(p) + 3.0f;  // band peak (half the amplitude) -> RMS
            if (!k.on) {
                if (lg >= onLogit_ && db > floorDb_) {
                    k.on = k.attack = true;
                    k.peakDb = db;
                    k.offFrames = 0;
                }
            } else {
                // Struck again: the onset head, the level back near (or over) its peak after a fall.
                if (net_->onsetLogit(p, 0) > 0.3f && db > k.peakDb - 6.0f && k.level < 0.7f * dbToGainF(k.peakDb)) {
                    k.attack = true;
                    k.peakDb = db;
                }
                k.peakDb = std::max(k.peakDb, db);
                k.offFrames = lg < onLogit_ - 1.0f ? k.offFrames + 1 : 0;
                if (k.offFrames >= 2 || db < k.peakDb - kDropDb) k.on = false;
            }
            k.target = k.on ? dbToGainF(db) : 0.0f;
        }
    }
    static float dbToGainF(float db) { return std::pow(10.0f, 0.05f * db); }

    std::unique_ptr<MultiPitch> net_;
    std::array<Key, kKeys> keys_{};
    float sampleRate_ = 0.0f, smooth_ = 0.3f, floorDb_ = -60.0f, onLogit_ = 0.0f;
    bool fresh_ = false;
};

}  // namespace nodal
