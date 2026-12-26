#pragma once

#include <float.h>
#include <stdint.h>

// Qualification model for recorded or simulated inputs. No GPIO or relay access.
namespace m7 {

constexpr uint32_t circulationMs = 180000; // Owner's preheat circulation target.
constexpr uint32_t observationMs = 90000;   // Heater-off observation in the M7 guide.
constexpr uint32_t baselineAverageMs = 10000; // V0.9.3: baseline = mean of last 10 s of circulation.
constexpr float settleSmoothingS = 5.0f;
// V0.9.4n (26 Dec): "A/B difference too large" tripped on the first reading over 1.2 C. It now
// needs 2.5 s continuously out of range - five 500 ms probe readings in a row - so an air bubble
// or a bad read cannot lock the spa out. No-flow is still cut by the rate/rise checks.
constexpr uint32_t excessDifferenceHoldMs = 2500;      // V0.9.4k: settle check uses ~5 s smoothed readings (probe wobble ~0.1 C)
constexpr uint32_t invalidToleranceMs = 10000; // V0.9.3: while heating, ride through late readings this long.

enum class Phase { Idle, Circulating, Pulse, Observing, Passed, Failed };
enum class Failure { None, Configuration, Interlock, InvalidSample, BaselineMismatch,
                     Overtemperature, ExcessRise, ExcessDifference, NoResponse, DidNotRecover };

struct Limits {
    uint32_t pulseMs;
    uint32_t maxSampleGapMs;
    float baselineDifferenceC;
    float minPeakRiseC;
    float maxPeakRiseC;
    float maxDifferenceC;
    float recoveryRiseC;
    float maxTemperatureC;
    uint32_t recoveryHoldMs;
    float maxRecoveryCreepC;
    // V0.9.4l: alternative pass on the AVERAGE rise from pulse start +10 s to pulse end +8 s.
    // Averaging ~1 min of readings beats probe wobble that a single peak cannot (14 Dec).
    float minMeanRiseC = 0.10f;
};

struct Sample {
    uint32_t timeMs;
    float aC;
    float bC;
    bool valid;
    bool interlocksOk; // Simulated/replayed demand, LOW, cutoff and fault state.
};

inline const char *failureName(Failure f)
{
    switch (f) {
    case Failure::Configuration: return "configuration";
    case Failure::Interlock: return "interlock dropped";
    case Failure::InvalidSample: return "late or invalid probe reading";
    case Failure::BaselineMismatch: return "A/B baseline mismatch";
    case Failure::Overtemperature: return "over temperature";
    case Failure::ExcessRise: return "rise too large";
    case Failure::ExcessDifference: return "A/B difference too large";
    case Failure::NoResponse: return "no heat response";
    case Failure::DidNotRecover: return "did not settle after pulse";
    default: return "none";
    }
}

class Qualification {
public:
    constexpr explicit Qualification(Limits limits) : limits_(limits) {}

    constexpr Phase phase() const { return phase_; }
    constexpr Failure failure() const { return failure_; }
    constexpr bool sampleOk() const { return sampleOk_; }
    constexpr float peakRiseC() const { return peakRiseC_; }
    constexpr float meanRiseC() const
    {
        if (!meanCount_) return 0;
        const float a = meanSumAC_ / (float)meanCount_, b = meanSumBC_ / (float)meanCount_;
        return a > b ? a : b;
    }

    constexpr void start(uint32_t now)
    {
        phase_ = Phase::Circulating;
        failure_ = Failure::None;
        phaseStarted_ = lastSample_ = now;
        peakRiseC_ = 0;
        meanSumAC_ = meanSumBC_ = 0;
        meanCount_ = 0;
        recoveryInRange_ = false;
        smoothInit_ = false;
        excessDifferenceSince_ = 0;
        sampleOk_ = true;
        invalidSince_ = 0;
        baselineSumAC_ = baselineSumBC_ = 0;
        baselineCount_ = 0;
        if (!(finite(limits_.baselineDifferenceC) && finite(limits_.minPeakRiseC) &&
              finite(limits_.maxPeakRiseC) && finite(limits_.maxDifferenceC) &&
              finite(limits_.recoveryRiseC) && finite(limits_.maxTemperatureC) &&
              limits_.pulseMs > 0 && limits_.maxSampleGapMs > 0 &&
              limits_.maxSampleGapMs < limits_.pulseMs &&
              limits_.baselineDifferenceC >= 0 &&
              limits_.minPeakRiseC > 0 && limits_.minPeakRiseC <= limits_.maxPeakRiseC &&
              limits_.maxDifferenceC >= limits_.baselineDifferenceC &&
              limits_.recoveryRiseC >= 0 && limits_.recoveryRiseC < limits_.maxPeakRiseC &&
              limits_.maxTemperatureC > 0 &&
              limits_.recoveryHoldMs >= limits_.maxSampleGapMs &&
              limits_.recoveryHoldMs < observationMs &&
              finite(limits_.maxRecoveryCreepC) && limits_.maxRecoveryCreepC >= 0)) {
            fail(Failure::Configuration);
        }
    }

    constexpr void update(Sample sample)
    {
        if (phase_ == Phase::Idle || phase_ == Phase::Failed) return;
        if (!sample.interlocksOk) return fail(Failure::Interlock);
        const bool late = sample.timeMs - lastSample_ > limits_.maxSampleGapMs;
        lastSample_ = sample.timeMs;
        if (!sample.valid || !finite(sample.aC) || !finite(sample.bC) || late) {
            // V0.9.3: after a pass, one late/invalid reading pauses the heater (sampleOk()
            // false -> SSR off) instead of shutting the spa down; only a sustained loss fails.
            if (phase_ != Phase::Passed) return fail(Failure::InvalidSample);
            if (sampleOk_) { sampleOk_ = false; invalidSince_ = sample.timeMs; }
            else if (sample.timeMs - invalidSince_ >= invalidToleranceMs) return fail(Failure::InvalidSample);
            return;
        }
        sampleOk_ = true;
        if (sample.aC >= limits_.maxTemperatureC || sample.bC >= limits_.maxTemperatureC)
            return fail(Failure::Overtemperature);
        const float differenceC = absolute(sample.aC - sample.bC);
        const uint32_t elapsedMs = sample.timeMs - phaseStarted_;

        if (phase_ == Phase::Circulating) {
            // V0.9.3: a single-sample baseline caught probe noise (A 0.08 C low on the
            // second live run), so average the last 10 s of circulation instead.
            if (elapsedMs + baselineAverageMs >= circulationMs) {
                baselineSumAC_ += sample.aC;
                baselineSumBC_ += sample.bC;
                ++baselineCount_;
            }
            if (elapsedMs < circulationMs) return;
            baselineAC_ = baselineSumAC_ / (float)baselineCount_;
            baselineBC_ = baselineSumBC_ / (float)baselineCount_;
            if (absolute(baselineAC_ - baselineBC_) > limits_.baselineDifferenceC)
                return fail(Failure::BaselineMismatch);
            transition(Phase::Pulse, sample.timeMs);
            return;
        }
        if (differenceC > limits_.maxDifferenceC) {
            if (!excessDifferenceSince_) excessDifferenceSince_ = sample.timeMs ? sample.timeMs : 1;
            else if (sample.timeMs - excessDifferenceSince_ >= excessDifferenceHoldMs)
                return fail(Failure::ExcessDifference);
        } else excessDifferenceSince_ = 0;
        if (phase_ == Phase::Passed) return;

        const float aRiseC = sample.aC - baselineAC_;
        const float bRiseC = sample.bC - baselineBC_;
        const float riseC = aRiseC > bRiseC ? aRiseC : bRiseC;
        if (riseC > limits_.maxPeakRiseC) return fail(Failure::ExcessRise);
        if (riseC > peakRiseC_) peakRiseC_ = riseC;
        if ((phase_ == Phase::Pulse && elapsedMs >= 10000) || (phase_ == Phase::Observing && elapsedMs <= 8000)) {
            meanSumAC_ += aRiseC; meanSumBC_ += bRiseC; ++meanCount_;
        }

        if (phase_ == Phase::Pulse && elapsedMs >= limits_.pulseMs) {
            transition(Phase::Observing, sample.timeMs);
        } else if (phase_ == Phase::Observing) {
            // V0.9.4k: judge "settled" on smoothed readings. On 5 Dec a correct test failed
            // because single-reading wobble (0.1 C) crossed the 0.15 C creep limit.
            if (!smoothInit_) { smoothAC_ = sample.aC; smoothBC_ = sample.bC; smoothInit_ = true; }
            else {
                const float dtS = (sample.timeMs - smoothLast_) / 1000.0f;
                const float k = dtS / (settleSmoothingS + dtS);
                smoothAC_ += k * (sample.aC - smoothAC_); smoothBC_ += k * (sample.bC - smoothBC_);
            }
            smoothLast_ = sample.timeMs;
            Sample smooth = sample; smooth.aC = smoothAC_; smooth.bC = smoothBC_;
            const float sRise = (smoothAC_ - baselineAC_) > (smoothBC_ - baselineBC_) ?
                smoothAC_ - baselineAC_ : smoothBC_ - baselineBC_;
            updateRecovery(smooth, sRise, absolute(smoothAC_ - smoothBC_));
            if (elapsedMs >= observationMs) {
                if (peakRiseC_ < limits_.minPeakRiseC && meanRiseC() < limits_.minMeanRiseC)
                    return fail(Failure::NoResponse);
                if (!recoveryInRange_ || sample.timeMs - recoveryStarted_ < limits_.recoveryHoldMs)
                    return fail(Failure::DidNotRecover);
                transition(Phase::Passed, sample.timeMs);
            }
        }
    }

private:
    static constexpr bool finite(float value) { return value >= -FLT_MAX && value <= FLT_MAX; }
    static constexpr float absolute(float value) { return value < 0 ? -value : value; }

    constexpr void updateRecovery(Sample sample, float riseC, float differenceC)
    {
        if (riseC > limits_.recoveryRiseC || differenceC > limits_.baselineDifferenceC) {
            recoveryInRange_ = false;
            return;
        }
        if (!recoveryInRange_ || sample.aC - recoveryMinAC_ > limits_.maxRecoveryCreepC ||
            sample.bC - recoveryMinBC_ > limits_.maxRecoveryCreepC) {
            recoveryInRange_ = true;
            recoveryStarted_ = sample.timeMs;
            recoveryMinAC_ = sample.aC;
            recoveryMinBC_ = sample.bC;
            return;
        }
        if (sample.aC < recoveryMinAC_) recoveryMinAC_ = sample.aC;
        if (sample.bC < recoveryMinBC_) recoveryMinBC_ = sample.bC;
    }

    constexpr void transition(Phase phase, uint32_t now)
    {
        phase_ = phase;
        phaseStarted_ = now;
    }

    constexpr void fail(Failure reason)
    {
        phase_ = Phase::Failed;
        failure_ = reason;
    }

    Limits limits_;
    Phase phase_ = Phase::Idle;
    Failure failure_ = Failure::None;
    uint32_t phaseStarted_ = 0;
    uint32_t lastSample_ = 0;
    float baselineAC_ = 0;
    float baselineBC_ = 0;
    float baselineSumAC_ = 0;
    float baselineSumBC_ = 0;
    uint32_t baselineCount_ = 0;
    float peakRiseC_ = 0;
    float meanSumAC_ = 0;
    float meanSumBC_ = 0;
    uint32_t meanCount_ = 0;
    bool sampleOk_ = true;
    uint32_t invalidSince_ = 0;
    bool recoveryInRange_ = false;
    uint32_t recoveryStarted_ = 0;
    float recoveryMinAC_ = 0;
    float recoveryMinBC_ = 0;
    bool smoothInit_ = false;
    uint32_t excessDifferenceSince_ = 0;
    uint32_t smoothLast_ = 0;
    float smoothAC_ = 0;
    float smoothBC_ = 0;
};

} // namespace m7

// First supervised commissioning profile: 1500 W element, two-speed pump on LOW.
// 90 s heater-off observation, A/B baseline within 1.0 C after >= 2 min circulation.
// Tuned from three supervised live runs (2026-11-26, 20.5 C water, ~1500 L, high LOW flow):
// against a 10 s averaged baseline an 18 s pulse gave only 0.09-0.19 C peak rise, and
// continuous heating showed ~0.20 C after 30 s and ~0.25 C after 45 s. Probe noise and
// wander reach ~0.08 C, so minRise stays 0.15 C and the pulse is 45 s (still far under the
// 1.5 C ceiling; no-flow cases are cut by the cycle within seconds). Recovery creep 0.15 C,
// judged on ~5 s smoothed readings since V0.9.4k (5 Dec: wobble alone used 0.11 C of it).
// V0.9.4l (14 Dec): a healthy 45 s pulse averaged only +0.06-0.18 C while settled no-heat
// wobble averaged up to +0.08 C, so two mornings tripped "no heat response". Pulse 75 s
// (heater keeps warming the outlet; no-flow is still cut by the cycle within seconds) and the
// test also passes on a >= 0.10 C average rise; one retest before lockout.
//                              pulse  gap   base  minRise maxRise maxDiff recover maxT   hold   creep  meanRise
#define SPA_M7_FIRST_PROFILE (m7::Limits{75000, 2000, 1.0f, 0.15f,  1.5f,   1.2f,   0.3f,   40.0f, 20000, 0.15f, 0.10f})
