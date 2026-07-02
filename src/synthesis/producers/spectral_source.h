/* Copyright 2013-2019 Matt Tytel
 *
 * vital is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * vital is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with vital.  If not, see <http://www.gnu.org/licenses/>.
 */

#pragma once

#include "processor.h"
#include "sample_source.h"
#include "spectral_analysis.h"

#include <array>

namespace vital {

  class SpectralSource : public Processor {
    public:
      static constexpr mono_float kMaxAmplitude = 1.41421356237f;

      enum {
        kReset,
        kMidi,
        kNotePressed,
        kKeytrack,
        kRootKey,
        kLevel,
        kTranspose,
        kTransposeQuantize,
        kTransposeQuantizeKey,
        kTransposeQuantizeScale,
        kTransposeQuantizeMode,
        kTune,
        kPlayMode,
        kPosition,
        kSpeed,
        kLoopStart,
        kLoopEnd,
        kBinLow,
        kBinHigh,
        kSpectralShift,
        kSpectralStretch,
        kSpectralBlur,
        kSpectralTilt,
        kPhaseRandomize,
        kFreeze,
        kKeepFundamental,
        kPhaseMode,
        kPreserveTransients,
        kSpectralEffect,
        kEffectAmount,
        kPan,
        kNumInputs
      };

      enum {
        kRaw,
        kLevelled,
        kNumOutputs
      };

      enum PlayMode {
        kManual,
        kForward,
        kReverse,
        kLoop,
        kBounce,
        kNumPlayModes
      };

      enum PhaseMode {
        kVocoder,
        kLocked,
        kPeakLocked,
        kNumPhaseModes
      };

      enum SpectralEffect {
        kNoEffect,
        kGate,
        kCompress,
        kExpand,
        kComb,
        kDetune,
        kSpread,
        kShapedTone,
        kNumSpectralEffects
      };

      SpectralSource();
      SpectralSource(const SpectralSource& other);

      void process(int num_samples) override;
      Processor* clone() const override { return new SpectralSource(*this); }
      Sample* getSample() { return sample_.get(); }

    private:
      struct LaneState {
        bool analysis_valid = false;
        int analyzed_sample_length = 0;
        int analyzed_sample_rate = 0;
        double position = 0.0;
        double fallback_position = 0.0;
        bool bounce_forward = true;
        int write_pos = 0;
        int read_pos = 0;
        int samples_until_frame = 0;
        unsigned int random_seed = 1;
        float fundamental_phase_l = 0.0f;
        float fundamental_phase_r = 0.0f;
        std::array<float, SpectralAnalysis::kFftSize> overlap_l {};
        std::array<float, SpectralAnalysis::kFftSize> overlap_r {};
        std::array<float, SpectralAnalysis::kNumBins> synth_phase_l {};
        std::array<float, SpectralAnalysis::kNumBins> synth_phase_r {};
        std::array<float, SpectralAnalysis::kFftSize * 2> work {};
        std::array<float, SpectralAnalysis::kNumBins> magnitude {};
        std::array<float, SpectralAnalysis::kNumBins> frequency {};
        std::array<float, SpectralAnalysis::kNumBins> phase {};
        std::array<float, SpectralAnalysis::kNumBins> scratch {};
        std::array<float, SpectralAnalysis::kNumBins> effect_original {};
        std::array<int, SpectralAnalysis::kNumBins> peak_of {};
      };

      static poly_float snapTranspose(poly_float input_midi, poly_float transpose, int quantize);
      static int quantizeScaleMask(int scale, int key);
      static float noteToFrequency(float note);

      void analyzeIfNeeded();
      void resetLane(int lane);
      float readFallbackSample(int lane, double position) const;
      void advancePosition(LaneState& lane, int play_mode, float position, float speed,
                           float loop_start, float loop_end) const;
      void synthesizeFrame(LaneState& lane, int channel, float pitch_ratio, float root_note,
                           int phase_mode, int spectral_effect, float pan_randomize);

      std::shared_ptr<Sample> sample_;
      std::array<SpectralAnalysis, 2> analyses_;
      std::array<LaneState, poly_float::kSize> lanes_;
      std::array<float, SpectralAnalysis::kFftSize> window_;
      juce::dsp::FFT fft_;
      poly_float pan_amplitude_;
      poly_float level_;
      int transpose_quantize_;
      poly_float last_quantized_transpose_;

      JUCE_LEAK_DETECTOR(SpectralSource)
  };
} // namespace vital
