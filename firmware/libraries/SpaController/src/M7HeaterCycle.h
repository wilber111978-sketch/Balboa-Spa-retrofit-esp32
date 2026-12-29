#pragma once

#include "M7Qualification.h"

namespace m7 {

enum class Shutdown { None, Qualification, UnexpectedHeat };

struct Outputs {
    bool contactor = false;
    bool ssr = false;
    Shutdown fault = Shutdown::None;
};

// Logical outputs for one thermostat call. The caller owns the physical
// output gate, independent cutoff, fault latching and pump interlocks.
class HeaterCycle {
public:
    constexpr HeaterCycle(Limits limits, uint32_t proofMs, uint32_t contactorSettleMs,
                          float proofRiseC)
        : qualification_(limits), maxSampleGapMs_(limits.maxSampleGapMs), proofMs_(proofMs),
          contactorSettleMs_(contactorSettleMs), proofRiseC_(proofRiseC) {}

    constexpr Phase phase() const { return active_ ? qualification_.phase() : Phase::Idle; }
    constexpr Failure qualificationFailure() const { return qualification_.failure(); }
    constexpr float qualificationPeakRiseC() const { return qualification_.peakRiseC(); }
    constexpr float qualificationMeanRiseC() const { return qualification_.meanRiseC(); }
    constexpr uint8_t retries() const { return retries_; }
    constexpr bool settleRetried() const { return settleRetried_; }
    // V0.9.4r: what the "heat with SSR off" proof saw when it tripped (27 Dec 15:01 was unexplained).
    constexpr float proofTripBaselineC() const { return proofTripBaselineC_; }
    constexpr float proofTripGapC() const { return proofTripGapC_; }
    constexpr bool proofTripWhileHeating() const { return proofTripWhileHeating_; }
    static constexpr uint8_t maxRetries = 2;

    constexpr Outputs update(Sample sample, bool demand)
    {
        if (!demand || !sample.interlocksOk) {
            active_ = false;
            retries_ = 0;
            settleRetried_ = false;
            return {};
        }
        if (!active_) {
            if (!(proofMs_ > 0 && proofMs_ < circulationMs &&
                  maxSampleGapMs_ < circulationMs - proofMs_ &&
                  contactorSettleMs_ > 0 && proofRiseC_ > 0)) {
                return {false, false, Shutdown::Qualification};
            }
            fault_ = Shutdown::None;
            active_ = true;
            started_ = sample.timeMs;
            proofStarted_ = false;
            normalContactorStarted_ = false;
            qualification_.start(sample.timeMs);
        }
        if (fault_ != Shutdown::None) return {false, false, fault_};

        const Phase previous = qualification_.phase();
        qualification_.update(sample);
        const Phase current = qualification_.phase();
        if (current == Phase::Failed) {
            // V0.9.3: a late/invalid reading during the test restarts it (heater already off)
            // rather than latching; the third in one heating call is a fault.
            if (qualification_.failure() == Failure::InvalidSample && previous != Phase::Passed &&
                retries_ < maxRetries) {
                ++retries_;
                active_ = false;
                return {};
            }
            // V0.9.4k/l: "did not settle" or "no heat response" gets one fresh test per heating
            // call (the heater is already off and the retest starts with 3 min of circulation).
            // A real fault fails the retest too and still locks out.
            if ((qualification_.failure() == Failure::DidNotRecover ||
                 qualification_.failure() == Failure::NoResponse) && !settleRetried_) {
                settleRetried_ = true;
                active_ = false;
                return {};
            }
            return {false, false, Shutdown::Qualification};
        }

        if (current == Phase::Circulating || (previous == Phase::Circulating && current == Phase::Pulse)) {
            if (sample.timeMs - started_ < circulationMs - proofMs_ - maxSampleGapMs_) return {};
            if (!proofStarted_) {
                if (current == Phase::Pulse) return {false, false, Shutdown::Qualification};
                proofStarted_ = true;
                proofAt_ = sample.timeMs;
                proofReset();
            }
            if (proofStep(sample)) {
                proofTripWhileHeating_ = false;
                fault_ = Shutdown::UnexpectedHeat;
                return {false, false, fault_};
            }
            if (current == Phase::Circulating) return {true, false};
            if (sample.timeMs - proofAt_ < proofMs_)
                return {false, false, Shutdown::Qualification};
        }

        if (current == Phase::Pulse) return {true, true};
        if (current == Phase::Observing) return {};
        if (current == Phase::Passed) {
            if (!normalContactorStarted_) {
                normalContactorStarted_ = true;
                normalContactorAt_ = sample.timeMs;
                proofReset();
            }
            const uint32_t settleMs = proofMs_ > contactorSettleMs_ ? proofMs_ : contactorSettleMs_;
            if (sample.timeMs - normalContactorAt_ <= settleMs && proofStep(sample)) {
                proofTripWhileHeating_ = true;
                fault_ = Shutdown::UnexpectedHeat;
                return {false, false, fault_};
            }
            return {true, sample.timeMs - normalContactorAt_ >= settleMs && qualification_.sampleOk()};
        }
        return {};
    }

private:
    // V0.9.4s (27 Dec): the "heat with SSR off" proof no longer compares one reading with one
    // reading. It reads the A/B gap every 2 s; the first 5 readings (10 s) are averaged as the
    // baseline, and it trips only when 5 readings in a row (10 s) are >= proofRiseC above it.
    static constexpr uint32_t proofIntervalMs = 2000;
    static constexpr uint8_t proofBaselineReadings = 5, proofTripReadings = 5;
    constexpr void proofReset()
    {
        proofReadAt_ = 0; proofBaseCount_ = 0; proofBaseSum_ = 0; proofBase_ = 0;
        proofOverCount_ = 0; proofOverSum_ = 0;
    }
    constexpr bool proofStep(Sample sample)
    {
        if (proofReadAt_ && sample.timeMs - proofReadAt_ < proofIntervalMs) return false;
        proofReadAt_ = sample.timeMs ? sample.timeMs : 1;
        const float gap = absoluteDifference(sample);
        if (proofBaseCount_ < proofBaselineReadings) {
            proofBaseSum_ += gap;
            if (++proofBaseCount_ == proofBaselineReadings) proofBase_ = proofBaseSum_ / proofBaselineReadings;
            return false;
        }
        if (gap - proofBase_ >= proofRiseC_) {
            proofOverSum_ += gap;
            if (++proofOverCount_ >= proofTripReadings) {
                proofTripBaselineC_ = proofBase_;
                proofTripGapC_ = proofOverSum_ / proofOverCount_;
                return true;
            }
        } else { proofOverCount_ = 0; proofOverSum_ = 0; }
        return false;
    }

    static constexpr float absoluteDifference(Sample sample)
    {
        return sample.aC >= sample.bC ? sample.aC - sample.bC : sample.bC - sample.aC;
    }

    Qualification qualification_;
    uint32_t maxSampleGapMs_;
    uint32_t proofMs_;
    uint32_t contactorSettleMs_;
    float proofRiseC_;
    bool active_ = false;
    uint8_t retries_ = 0;
    bool settleRetried_ = false;
    bool proofStarted_ = false;
    bool normalContactorStarted_ = false;
    uint32_t started_ = 0;
    uint32_t proofAt_ = 0;
    uint32_t normalContactorAt_ = 0;
    float proofBaselineDifference_ = 0;
    uint32_t proofReadAt_ = 0;
    uint8_t proofBaseCount_ = 0;
    float proofBaseSum_ = 0;
    float proofBase_ = 0;
    uint8_t proofOverCount_ = 0;
    float proofOverSum_ = 0;
    float proofTripBaselineC_ = 0;
    float proofTripGapC_ = 0;
    bool proofTripWhileHeating_ = false;
    float normalBaselineDifference_ = 0;
    Shutdown fault_ = Shutdown::None;
};

} // namespace m7
