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

#include "spectral_source.h"

#include "futils.h"
#include "poly_utils.h"
#include "synth_constants.h"

#include <algorithm>
#include <cmath>
#include <random>

namespace vital {
  namespace {
    constexpr int kSpectralTransposeQuantizeCustomScale = 14;
    constexpr int kSpectralTransposeQuantizeScaleMasks[] = {
      0,
      (1 << 12) - 1,
      (1 << 0) | (1 << 2) | (1 << 4) | (1 << 5) | (1 << 7) | (1 << 9) | (1 << 11),
      (1 << 0) | (1 << 2) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 8) | (1 << 10),
      (1 << 0) | (1 << 2) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 8) | (1 << 11),
      (1 << 0) | (1 << 2) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 9) | (1 << 11),
      (1 << 0) | (1 << 2) | (1 << 4) | (1 << 7) | (1 << 9),
      (1 << 0) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 10),
      (1 << 0) | (1 << 3) | (1 << 5) | (1 << 6) | (1 << 7) | (1 << 10),
      (1 << 0) | (1 << 2) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 9) | (1 << 10),
      (1 << 0) | (1 << 1) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 8) | (1 << 10),
      (1 << 0) | (1 << 2) | (1 << 4) | (1 << 6) | (1 << 7) | (1 << 9) | (1 << 11),
      (1 << 0) | (1 << 2) | (1 << 4) | (1 << 5) | (1 << 7) | (1 << 9) | (1 << 10),
      (1 << 0) | (1 << 1) | (1 << 3) | (1 << 5) | (1 << 6) | (1 << 8) | (1 << 10),
      -1,
    };

    int rotateSpectralMask(int mask, int key) {
      int result = 0;
      key = std::max(0, std::min(kNotesPerOctave - 1, key));
      for (int i = 0; i < kNotesPerOctave; ++i) {
        if ((mask >> i) & 1)
          result |= 1 << ((i + key) % kNotesPerOctave);
      }
      return result;
    }

    bool finite(float value) {
      return std::isfinite(value);
    }

    float curvedLowBinControl(float value) {
      value = juce::jlimit(0.0f, 1.0f, value);
      return std::pow(value, 2.6f);
    }

    float curvedHighBinControl(float value) {
      value = juce::jlimit(0.0f, 1.0f, value);
      return 1.0f - std::pow(1.0f - value, 2.6f);
    }

    float curvedSpectralAmount(float value) {
      value = juce::jlimit(0.0f, 1.0f, value);
      return value * value * (3.0f - 2.0f * value);
    }

    float curvedGateThreshold(float value) {
      value = juce::jlimit(0.0f, 1.0f, value);
      return std::pow(value, 3.0f) * 0.75f;
    }

    float stableSourceFrequency(int bin, float analyzed_frequency, double source_sample_rate) {
      const float sample_rate = static_cast<float>(source_sample_rate);
      const float nominal_hz = bin * sample_rate / SpectralAnalysis::kFftSize;
      const float bin_width = sample_rate / SpectralAnalysis::kFftSize;
      const float analyzed_hz = analyzed_frequency * sample_rate / juce::MathConstants<float>::twoPi;

      if (!finite(analyzed_hz) || analyzed_hz <= 0.0f ||
          std::abs(analyzed_hz - nominal_hz) > bin_width * 1.5f)
        return nominal_hz;

      return analyzed_hz * 0.7f + nominal_hz * 0.3f;
    }
  } // namespace

  SpectralSource::SpectralSource() :
      Processor(kNumInputs, kNumOutputs), sample_(std::make_shared<Sample>()),
      fft_(SpectralAnalysis::kFftOrder), pan_amplitude_(1.0f), level_(0.0f),
      transpose_quantize_(0), last_quantized_transpose_(0.0f) {
    for (int i = 0; i < SpectralAnalysis::kFftSize; ++i) {
      window_[static_cast<size_t>(i)] = 0.5f - 0.5f * std::cos(juce::MathConstants<float>::twoPi *
                                                               i / (SpectralAnalysis::kFftSize - 1.0f));
    }
  }

  SpectralSource::SpectralSource(const SpectralSource& other) :
      Processor(other), sample_(other.sample_), analyses_(other.analyses_),
      window_(other.window_), fft_(SpectralAnalysis::kFftOrder),
      pan_amplitude_(other.pan_amplitude_), level_(other.level_),
      transpose_quantize_(other.transpose_quantize_),
      last_quantized_transpose_(other.last_quantized_transpose_) {
    for (int lane = 0; lane < poly_float::kSize; ++lane) {
      lanes_[lane].analysis_valid = false;
      lanes_[lane].analyzed_sample_length = 0;
      lanes_[lane].analyzed_sample_rate = 0;
      resetLane(lane);
    }
  }

  int SpectralSource::quantizeScaleMask(int scale, int key) {
    scale = utils::iclamp(scale, 0, kSpectralTransposeQuantizeCustomScale);
    if (scale == kSpectralTransposeQuantizeCustomScale)
      return 0;
    return rotateSpectralMask(kSpectralTransposeQuantizeScaleMasks[scale], key);
  }

  poly_float SpectralSource::snapTranspose(poly_float input_midi, poly_float transpose, int quantize) {
    if (quantize == 0)
      return input_midi + transpose;

    bool global_transpose = utils::isTransposeQuantizeGlobal(quantize);
    poly_float pre_add = 0.0f;
    poly_float post_add = input_midi;
    if (global_transpose) {
      pre_add = input_midi;
      post_add = 0.0f;
    }

    return post_add + utils::snapTranspose(pre_add + transpose, quantize);
  }

  float SpectralSource::noteToFrequency(float note) {
    return 440.0f * std::pow(2.0f, (note - 69.0f) / 12.0f);
  }

  void SpectralSource::analyzeIfNeeded() {
    const int length = sample_->activeLength() >> Sample::kUpsampleTimes;
    const int sample_rate = sample_->activeSampleRate();
    if (length <= 0)
      return;

    if (lanes_[0].analysis_valid && lanes_[0].analyzed_sample_length == length &&
        lanes_[0].analyzed_sample_rate == sample_rate)
      return;

    const mono_float* left = sample_->getActiveLeftBuffer(Sample::kUpsampleTimes) + Sample::kBufferSamples;
    const mono_float* right = sample_->getActiveRightBuffer(Sample::kUpsampleTimes) + Sample::kBufferSamples;
    if (length < SpectralAnalysis::kFftSize) {
      std::vector<float> padded_left(static_cast<size_t>(SpectralAnalysis::kFftSize), 0.0f);
      std::vector<float> padded_right(static_cast<size_t>(SpectralAnalysis::kFftSize), 0.0f);
      for (int i = 0; i < length; ++i) {
        padded_left[static_cast<size_t>(i)] = left[i];
        padded_right[static_cast<size_t>(i)] = right[i];
      }
      analyses_[0].analyzeChannel(padded_left.data(), SpectralAnalysis::kFftSize, sample_rate);
      analyses_[1].analyzeChannel(padded_right.data(), SpectralAnalysis::kFftSize, sample_rate);
    }
    else {
      analyses_[0].analyzeChannel(left, length, sample_rate);
      analyses_[1].analyzeChannel(right, length, sample_rate);
    }

    const bool valid = analyses_[0].numFrames() > 0;
    for (int lane = 0; lane < poly_float::kSize; ++lane) {
      lanes_[lane].analysis_valid = valid;
      lanes_[lane].analyzed_sample_length = length;
      lanes_[lane].analyzed_sample_rate = sample_rate;
      resetLane(lane);
    }
  }

  void SpectralSource::resetLane(int lane_index) {
    LaneState& lane = lanes_[static_cast<size_t>(lane_index)];
    lane.position = 0.0;
    lane.fallback_position = 0.0;
    lane.bounce_forward = true;
    lane.write_pos = 0;
    lane.read_pos = 0;
    lane.samples_until_frame = 0;
    lane.random_seed = 1u + static_cast<unsigned int>(lane_index) * 7919u;
    lane.fundamental_phase_l = 0.0f;
    lane.fundamental_phase_r = 0.0f;
    lane.overlap_l.fill(0.0f);
    lane.overlap_r.fill(0.0f);
    lane.synth_phase_l.fill(0.0f);
    lane.synth_phase_r.fill(0.0f);
  }

  float SpectralSource::readFallbackSample(int lane, double position) const {
    const int length = sample_->activeLength() >> Sample::kUpsampleTimes;
    if (length <= 1)
      return 0.0f;

    const mono_float* buffer = (lane & 1) ?
        sample_->getActiveRightBuffer(Sample::kUpsampleTimes) :
        sample_->getActiveLeftBuffer(Sample::kUpsampleTimes);
    const double clamped = juce::jlimit(0.0, length - 1.001, position);
    const int index = static_cast<int>(std::floor(clamped));
    const float fraction = static_cast<float>(clamped - index);
    const float a = buffer[index + Sample::kBufferSamples];
    const float b = buffer[index + Sample::kBufferSamples + 1];
    const float value = a + (b - a) * fraction;
    return finite(value) ? value : 0.0f;
  }

  void SpectralSource::advancePosition(LaneState& lane, int play_mode, float position, float speed,
                                       float loop_start, float loop_end) const {
    const int num_frames = analyses_[0].numFrames();
    if (num_frames <= 1) {
      lane.position = 0.0;
      return;
    }

    auto loopBounds = [&](double& low, double& high) {
      low = juce::jlimit(0.0, static_cast<double>(num_frames - 1), loop_start * (num_frames - 1.0));
      high = juce::jlimit(0.0, static_cast<double>(num_frames - 1), loop_end * (num_frames - 1.0));
      if (low > high)
        std::swap(low, high);
      if (high - low < 1.0)
        high = std::min<double>(num_frames - 1, low + 1.0);
    };

    const double source_to_host = analyses_[0].sourceSampleRate() / std::max(1, getSampleRate());
    const double delta = speed * source_to_host;
    switch (play_mode) {
      case kManual:
        lane.position = juce::jlimit(0.0, static_cast<double>(num_frames - 1), position * (num_frames - 1.0));
        break;
      case kForward:
        lane.position = juce::jlimit(0.0, static_cast<double>(num_frames - 1), lane.position + delta);
        break;
      case kReverse:
        lane.position = juce::jlimit(0.0, static_cast<double>(num_frames - 1), lane.position - std::abs(delta));
        break;
      case kLoop: {
        double low = 0.0;
        double high = 0.0;
        loopBounds(low, high);
        const double span = std::max(1.0, high - low);
        lane.position += delta;
        while (lane.position > high)
          lane.position -= span;
        while (lane.position < low)
          lane.position += span;
        break;
      }
      case kBounce: {
        double low = 0.0;
        double high = 0.0;
        loopBounds(low, high);
        const double amount = std::abs(delta);
        lane.position += lane.bounce_forward ? amount : -amount;
        if (lane.position >= high) {
          lane.position = high - (lane.position - high);
          lane.bounce_forward = false;
        }
        if (lane.position <= low) {
          lane.position = low + (low - lane.position);
          lane.bounce_forward = true;
        }
        lane.position = juce::jlimit(low, high, lane.position);
        break;
      }
      default:
        lane.position = juce::jlimit(0.0, static_cast<double>(num_frames - 1), position * (num_frames - 1.0));
        break;
    }
  }

  void SpectralSource::synthesizeFrame(LaneState& lane, int channel, float pitch_ratio, float root_note,
                                       int phase_mode, int spectral_effect, float pan_randomize) {
    const SpectralAnalysis& analysis = analyses_[static_cast<size_t>(channel)];
    if (analysis.numFrames() == 0)
      return;

    static constexpr int size = SpectralAnalysis::kFftSize;
    static constexpr int bins = SpectralAnalysis::kNumBins;
    static constexpr int hop = SpectralAnalysis::kHop;

    std::array<float, SpectralAnalysis::kNumBins>& synth_phase =
        channel == 0 ? lane.synth_phase_l : lane.synth_phase_r;
    std::array<float, SpectralAnalysis::kFftSize>& overlap =
        channel == 0 ? lane.overlap_l : lane.overlap_r;
    float& fundamental_phase = channel == 0 ? lane.fundamental_phase_l : lane.fundamental_phase_r;

    bool transient = false;
    analysis.readFrameInterpolated(lane.position, lane.magnitude.data(), lane.frequency.data(),
                                   lane.phase.data(), &transient);

    const float root_frequency = noteToFrequency(root_note);
    const int nominal_fundamental = juce::jlimit(1, bins - 1,
        static_cast<int>(std::round(root_frequency * size / analysis.sourceSampleRate())));
    int fundamental_bin = nominal_fundamental;
    const int search_radius = juce::jmax(5, nominal_fundamental / 4);
    float best_magnitude = -1.0f;
    for (int offset = -search_radius; offset <= search_radius; ++offset) {
      const int bin = nominal_fundamental + offset;
      if (bin < 1 || bin >= bins)
        continue;
      if (lane.magnitude[static_cast<size_t>(bin)] > best_magnitude) {
        best_magnitude = lane.magnitude[static_cast<size_t>(bin)];
        fundamental_bin = bin;
      }
    }

    const float fundamental_magnitude = lane.magnitude[static_cast<size_t>(fundamental_bin)];
    int fundamental_low = fundamental_bin;
    int fundamental_high = fundamental_bin;
    if (fundamental_magnitude > 1.0e-6f) {
      const float threshold = fundamental_magnitude * 0.35f;
      while (fundamental_low > 1 && (fundamental_bin - fundamental_low) < 8 &&
             lane.magnitude[static_cast<size_t>(fundamental_low - 1)] >= threshold)
        --fundamental_low;
      while (fundamental_high < bins - 1 && (fundamental_high - fundamental_bin) < 8 &&
             lane.magnitude[static_cast<size_t>(fundamental_high + 1)] >= threshold)
        ++fundamental_high;
    }

    const bool keep_fundamental = input(kKeepFundamental)->at(0)[0] >= 0.5f;
    if (keep_fundamental && fundamental_magnitude > 1.0e-6f) {
      for (int bin = fundamental_low; bin <= fundamental_high; ++bin)
        lane.magnitude[static_cast<size_t>(bin)] = 0.0f;
    }

    const float low_bin_normalized = curvedLowBinControl(input(kBinLow)->at(0)[0]);
    const float high_bin_normalized = curvedHighBinControl(input(kBinHigh)->at(0)[0]);
    const int low_bin = static_cast<int>(std::floor(low_bin_normalized * (bins - 1)));
    const int high_bin = static_cast<int>(std::ceil(high_bin_normalized * (bins - 1)));
    const int low = std::min(low_bin, high_bin);
    const int high = std::max(low_bin, high_bin);
    for (int bin = 0; bin < bins; ++bin) {
      if (bin < low || bin > high)
        lane.magnitude[static_cast<size_t>(bin)] = 0.0f;
    }

    const float tilt = juce::jlimit(-24.0f, 24.0f, input(kSpectralTilt)->at(0)[0]);
    if (std::abs(tilt) > 0.0001f) {
      const float reference_bin = bins / 8.0f;
      for (int bin = 1; bin < bins; ++bin) {
        const float octaves = std::log2(bin / reference_bin);
        lane.magnitude[static_cast<size_t>(bin)] *= std::pow(10.0f, tilt * octaves / 20.0f);
      }
    }

    const float raw_effect_amount = juce::jlimit(0.0f, 1.0f, input(kEffectAmount)->at(0)[0]);
    const float effect_amount = curvedSpectralAmount(raw_effect_amount);
    if (spectral_effect != kNoEffect) {
      float max_magnitude = 1.0e-9f;
      for (int bin = 1; bin < bins; ++bin)
        max_magnitude = std::max(max_magnitude, lane.magnitude[static_cast<size_t>(bin)]);
      const float global_reference = std::max(analysis.globalMaxMagnitude(), max_magnitude);
      std::copy(lane.magnitude.begin(), lane.magnitude.end(), lane.effect_original.begin());
      switch (spectral_effect) {
        case kGate: {
          const float threshold = curvedGateThreshold(raw_effect_amount) * global_reference;
          for (int bin = 1; bin < bins; ++bin) {
            if (lane.magnitude[static_cast<size_t>(bin)] < threshold)
              lane.magnitude[static_cast<size_t>(bin)] = 0.0f;
          }
          break;
        }
        case kCompress: {
          const float power = 1.0f - 0.7f * effect_amount;
          for (int bin = 1; bin < bins; ++bin) {
            const float normalized = lane.magnitude[static_cast<size_t>(bin)] / max_magnitude;
            lane.magnitude[static_cast<size_t>(bin)] = std::pow(normalized, power) * max_magnitude;
          }
          break;
        }
        case kExpand: {
          const float power = 1.0f + 3.0f * effect_amount;
          for (int bin = 1; bin < bins; ++bin) {
            const float normalized = lane.magnitude[static_cast<size_t>(bin)] / max_magnitude;
            lane.magnitude[static_cast<size_t>(bin)] = std::pow(normalized, power) * max_magnitude;
          }
          break;
        }
        case kComb: {
          if (effect_amount <= 0.001f)
            break;
          const int period = 2 + static_cast<int>(std::round(effect_amount * 14.0f));
          for (int bin = 1; bin < bins; ++bin) {
            if ((bin % period) != 0)
              lane.magnitude[static_cast<size_t>(bin)] = 0.0f;
          }
          break;
        }
        case kDetune: {
          const float peak_floor = 0.05f * max_magnitude;
          const float offset_bins = effect_amount * 1.8f;
          const float duplicate_gain = 0.5f + 0.4f * effect_amount;
          std::copy(lane.magnitude.begin(), lane.magnitude.end(), lane.scratch.begin());
          for (int bin = 2; bin < bins - 2; ++bin) {
            const float magnitude = lane.scratch[static_cast<size_t>(bin)];
            if (magnitude < peak_floor)
              continue;
            if (magnitude <= lane.scratch[static_cast<size_t>(bin - 1)] ||
                magnitude < lane.scratch[static_cast<size_t>(bin + 1)] ||
                magnitude < lane.scratch[static_cast<size_t>(bin - 2)] ||
                magnitude < lane.scratch[static_cast<size_t>(bin + 2)])
              continue;

            const float target_bin = bin + offset_bins;
            const int target_index = static_cast<int>(std::floor(target_bin));
            const float fraction = target_bin - target_index;
            const float add_magnitude = magnitude * duplicate_gain;
            if (target_index >= 1 && target_index < bins)
              lane.magnitude[static_cast<size_t>(target_index)] += add_magnitude * (1.0f - fraction);
            if (target_index + 1 >= 1 && target_index + 1 < bins)
              lane.magnitude[static_cast<size_t>(target_index + 1)] += add_magnitude * fraction;
          }
          break;
        }
        case kSpread: {
          const int width = 1 + static_cast<int>(std::round(effect_amount * 6.0f));
          const float peak_floor = 0.05f * max_magnitude;
          std::copy(lane.magnitude.begin(), lane.magnitude.end(), lane.scratch.begin());
          for (int bin = 2; bin < bins - 2; ++bin) {
            const float magnitude = lane.scratch[static_cast<size_t>(bin)];
            if (magnitude < peak_floor ||
                magnitude <= lane.scratch[static_cast<size_t>(bin - 1)] ||
                magnitude < lane.scratch[static_cast<size_t>(bin + 1)])
              continue;
            for (int spread = 1; spread <= width; ++spread) {
              const float spread_magnitude = magnitude * (1.0f - spread / (width + 1.0f));
              if (bin - spread >= 1)
                lane.magnitude[static_cast<size_t>(bin - spread)] =
                    std::max(lane.magnitude[static_cast<size_t>(bin - spread)], spread_magnitude);
              if (bin + spread < bins)
                lane.magnitude[static_cast<size_t>(bin + spread)] =
                    std::max(lane.magnitude[static_cast<size_t>(bin + spread)], spread_magnitude);
            }
          }
          break;
        }
        case kShapedTone: {
          if (fundamental_bin >= 1) {
            const float base_bin = static_cast<float>(fundamental_bin);
            for (int bin = 1; bin < bins; ++bin) {
              const float harmonic_index = bin / base_bin;
              const float distance = std::abs(harmonic_index - std::round(harmonic_index));
              const float harmonic_gain = 1.0f - std::min(1.0f, distance * 2.0f);
              lane.magnitude[static_cast<size_t>(bin)] *= (1.0f - effect_amount) + effect_amount * harmonic_gain;
            }
          }
          break;
        }
        default:
          break;
      }

      for (int bin = 1; bin < bins; ++bin) {
        lane.magnitude[static_cast<size_t>(bin)] =
            lane.effect_original[static_cast<size_t>(bin)] * (1.0f - effect_amount) +
            lane.magnitude[static_cast<size_t>(bin)] * effect_amount;
      }
    }

    float cleanup_reference = 1.0e-9f;
    for (int bin = 1; bin < bins; ++bin)
      cleanup_reference = std::max(cleanup_reference, lane.magnitude[static_cast<size_t>(bin)]);
    const float cleanup_floor = cleanup_reference * 2.5e-5f;
    for (int bin = 1; bin < bins; ++bin) {
      if (lane.magnitude[static_cast<size_t>(bin)] < cleanup_floor)
        lane.magnitude[static_cast<size_t>(bin)] = 0.0f;
    }

    if (cleanup_reference > 1.0e-8f) {
      lane.scratch[0] = lane.magnitude[0];
      lane.scratch[static_cast<size_t>(bins - 1)] = lane.magnitude[static_cast<size_t>(bins - 1)];
      for (int bin = 1; bin < bins - 1; ++bin) {
        lane.scratch[static_cast<size_t>(bin)] = 0.08f * lane.magnitude[static_cast<size_t>(bin - 1)] +
                                                 0.84f * lane.magnitude[static_cast<size_t>(bin)] +
                                                 0.08f * lane.magnitude[static_cast<size_t>(bin + 1)];
      }
      std::copy(lane.scratch.begin(), lane.scratch.end(), lane.magnitude.begin());
    }

    const float blur = juce::jlimit(0.0f, 1.0f, input(kSpectralBlur)->at(0)[0]);
    if (blur > 0.001f) {
      const int passes = 1 + static_cast<int>(std::round(blur * 12.0f));
      for (int pass = 0; pass < passes; ++pass) {
        lane.scratch[0] = lane.magnitude[0];
        lane.scratch[static_cast<size_t>(bins - 1)] = lane.magnitude[static_cast<size_t>(bins - 1)];
        for (int bin = 1; bin < bins - 1; ++bin) {
          lane.scratch[static_cast<size_t>(bin)] = 0.25f * lane.magnitude[static_cast<size_t>(bin - 1)] +
                                                   0.5f * lane.magnitude[static_cast<size_t>(bin)] +
                                                   0.25f * lane.magnitude[static_cast<size_t>(bin + 1)];
        }
        std::copy(lane.scratch.begin(), lane.scratch.end(), lane.magnitude.begin());
      }
    }

    const bool peak_locked = phase_mode == kPeakLocked;
    if (peak_locked) {
      float max_magnitude = 1.0e-9f;
      for (int bin = 1; bin < bins; ++bin)
        max_magnitude = std::max(max_magnitude, lane.magnitude[static_cast<size_t>(bin)]);
      const float peak_floor = max_magnitude * 0.01f;
      lane.peak_of.fill(-1);
      for (int bin = 2; bin < bins - 2; ++bin) {
        const float magnitude = lane.magnitude[static_cast<size_t>(bin)];
        if (magnitude > peak_floor &&
            magnitude >= lane.magnitude[static_cast<size_t>(bin - 1)] &&
            magnitude > lane.magnitude[static_cast<size_t>(bin + 1)] &&
            magnitude >= lane.magnitude[static_cast<size_t>(bin - 2)] &&
            magnitude > lane.magnitude[static_cast<size_t>(bin + 2)])
          lane.peak_of[static_cast<size_t>(bin)] = bin;
      }
      int last = -1;
      for (int bin = 0; bin < bins; ++bin) {
        if (lane.peak_of[static_cast<size_t>(bin)] == bin)
          last = bin;
        else if (last >= 0)
          lane.peak_of[static_cast<size_t>(bin)] = last;
      }
      int next = -1;
      for (int bin = bins - 1; bin >= 0; --bin) {
        const bool is_peak = bin >= 2 && bin < bins - 2 &&
                             lane.magnitude[static_cast<size_t>(bin)] > peak_floor &&
                             lane.magnitude[static_cast<size_t>(bin)] >= lane.magnitude[static_cast<size_t>(bin - 1)] &&
                             lane.magnitude[static_cast<size_t>(bin)] > lane.magnitude[static_cast<size_t>(bin + 1)] &&
                             lane.magnitude[static_cast<size_t>(bin)] >= lane.magnitude[static_cast<size_t>(bin - 2)] &&
                             lane.magnitude[static_cast<size_t>(bin)] > lane.magnitude[static_cast<size_t>(bin + 2)];
        if (is_peak)
          next = bin;
        else if (next >= 0) {
          const int current = lane.peak_of[static_cast<size_t>(bin)];
          if (current < 0 || std::abs(next - bin) < std::abs(current - bin))
            lane.peak_of[static_cast<size_t>(bin)] = next;
        }
      }
    }

    lane.work.fill(0.0f);
    float stretch = input(kSpectralStretch)->at(0)[0];
    if (!finite(stretch) || stretch < 0.05f)
      stretch = 1.0f;
    stretch = juce::jlimit(0.25f, 4.0f, stretch);

    float shift = input(kSpectralShift)->at(0)[0];
    if (!finite(shift))
      shift = 0.0f;
    const float shift_bins = juce::jlimit(-1.0f, 1.0f, shift) * (bins / 4.0f);
    const float shift_hz = shift_bins * getSampleRate() / static_cast<float>(size);
    const float scale = pitch_ratio * stretch;
    if (std::abs(scale) < 1.0e-6f)
      return;

    std::mt19937 rng(lane.random_seed + static_cast<unsigned int>(channel) * 7919u);
    std::uniform_real_distribution<float> phase_distribution(-juce::MathConstants<float>::pi,
                                                              juce::MathConstants<float>::pi);
    const float random_phase = juce::jlimit(0.0f, 1.0f, input(kPhaseRandomize)->at(0)[0]);
    const bool locked = phase_mode == kLocked;
    const bool reset_phases = input(kPreserveTransients)->at(0)[0] >= 0.5f && transient;

    int fundamental_out_bin = -1;
    float fundamental_note_frequency = 0.0f;
    if (keep_fundamental && fundamental_magnitude > 0.0f) {
      fundamental_note_frequency = noteToFrequency(root_note) * pitch_ratio;
      fundamental_out_bin = juce::jlimit(1, bins - 1,
          static_cast<int>(std::round(fundamental_note_frequency * size / getSampleRate())));
    }
    constexpr int kFundamentalGuardRadius = 2;

    for (int source_bin = 1; source_bin < bins; ++source_bin) {
      const float magnitude = lane.magnitude[static_cast<size_t>(source_bin)];
      if (magnitude <= 1.0e-9f)
        continue;

      const float source_hz = stableSourceFrequency(source_bin, lane.frequency[static_cast<size_t>(source_bin)],
                                                    analysis.sourceSampleRate());
      const float target_hz = source_hz * scale + shift_hz;
      if (!finite(target_hz) || target_hz <= 0.0f || target_hz >= getSampleRate() * 0.48f)
        continue;

      const float output_bin_float = target_hz * size / static_cast<float>(getSampleRate());
      const int output_bin = static_cast<int>(std::floor(output_bin_float));
      const float output_fraction = output_bin_float - output_bin;
      if (output_bin < 1 || output_bin + 1 >= bins)
        continue;
      if (fundamental_out_bin >= 0 && std::abs(output_bin - fundamental_out_bin) <= kFundamentalGuardRadius)
        continue;
      if (fundamental_out_bin >= 0 && std::abs(output_bin + 1 - fundamental_out_bin) <= kFundamentalGuardRadius)
        continue;

      float phase = 0.0f;
      if (locked)
        phase = lane.phase[static_cast<size_t>(source_bin)];
      else if (peak_locked) {
        const int peak = lane.peak_of[static_cast<size_t>(source_bin)];
        if (peak >= 0 && peak != source_bin) {
          const float analysis_delta = lane.phase[static_cast<size_t>(source_bin)] -
                                       lane.phase[static_cast<size_t>(peak)];
          phase = synth_phase[static_cast<size_t>(peak)] + analysis_delta;
          synth_phase[static_cast<size_t>(source_bin)] =
              std::remainder(phase, juce::MathConstants<float>::twoPi);
        }
        else {
          const float omega = juce::MathConstants<float>::twoPi * target_hz / static_cast<float>(getSampleRate());
          phase = synth_phase[static_cast<size_t>(source_bin)] + omega * hop;
          phase = std::remainder(phase, juce::MathConstants<float>::twoPi);
          synth_phase[static_cast<size_t>(source_bin)] = phase;
        }
      }
      else {
        const float omega = juce::MathConstants<float>::twoPi * target_hz / static_cast<float>(getSampleRate());
        phase = synth_phase[static_cast<size_t>(source_bin)] + omega * hop;
        if (reset_phases)
          phase = lane.phase[static_cast<size_t>(source_bin)];
        phase = std::remainder(phase, juce::MathConstants<float>::twoPi);
        synth_phase[static_cast<size_t>(source_bin)] = phase;
      }

      if (random_phase > 0.001f)
        phase += random_phase * phase_distribution(rng);

      const float real = magnitude * std::cos(phase);
      const float imag = magnitude * std::sin(phase);
      const float lower_gain = 1.0f - output_fraction;
      const float upper_gain = output_fraction;
      lane.work[static_cast<size_t>(2 * output_bin)] += real * lower_gain;
      lane.work[static_cast<size_t>(2 * output_bin + 1)] += imag * lower_gain;
      lane.work[static_cast<size_t>(2 * (output_bin + 1))] += real * upper_gain;
      lane.work[static_cast<size_t>(2 * (output_bin + 1) + 1)] += imag * upper_gain;
    }

    if (fundamental_out_bin >= 0) {
      const float omega = juce::MathConstants<float>::twoPi * fundamental_note_frequency / getSampleRate();
      fundamental_phase += omega * hop;
      fundamental_phase = std::remainder(fundamental_phase, juce::MathConstants<float>::twoPi);
      lane.work[static_cast<size_t>(2 * fundamental_out_bin)] =
          fundamental_magnitude * std::cos(fundamental_phase);
      lane.work[static_cast<size_t>(2 * fundamental_out_bin + 1)] =
          fundamental_magnitude * std::sin(fundamental_phase);
    }

    fft_.performRealOnlyInverseTransform(lane.work.data());
    const float random_pan_gain = juce::jlimit(0.25f, 1.0f, 1.0f - pan_randomize * random_phase * 0.25f);
    for (int i = 0; i < size; ++i) {
      const int index = (lane.write_pos + i) % size;
      const float value = lane.work[static_cast<size_t>(i)] * window_[static_cast<size_t>(i)] * random_pan_gain;
      overlap[static_cast<size_t>(index)] += finite(value) ? value : 0.0f;
    }
  }

  void SpectralSource::process(int num_samples) {
    if (num_samples <= 0)
      return;

    sample_->markUsed();
    analyzeIfNeeded();

    poly_float current_pan = pan_amplitude_;
    poly_float current_level = level_;
    pan_amplitude_ = futils::panAmplitude(utils::clamp(input(kPan)->at(0), -1.0f, 1.0f));
    level_ = utils::clamp(input(kLevel)->at(0), 0.0f, kMaxAmplitude);
    const poly_float delta_pan = (pan_amplitude_ - current_pan) * (1.0f / num_samples);
    const poly_float delta_level = (level_ - current_level) * (1.0f / num_samples);

    poly_mask reset_mask = getResetMask(kReset);
    current_pan = utils::maskLoad(current_pan, pan_amplitude_, reset_mask);
    current_level = utils::maskLoad(current_level, level_, reset_mask);
    for (int lane = 0; lane < poly_float::kSize; ++lane) {
      if (reset_mask[lane])
        resetLane(lane);
    }

    const int quantize_mode = input(kTransposeQuantizeMode)->at(0)[0] >= 0.5f ? 1 : 0;
    if (quantize_mode == 0) {
      const int scale = static_cast<int>(input(kTransposeQuantizeScale)->at(0)[0] + 0.5f);
      const int key = static_cast<int>(input(kTransposeQuantizeKey)->at(0)[0] + 0.5f);
      transpose_quantize_ = quantizeScaleMask(scale, key);
    }
    else
      transpose_quantize_ = static_cast<int>(input(kTransposeQuantize)->at(0)[0]);

    poly_float midi_note = input(kMidi)->at(0);
    const poly_float root_key = input(kRootKey)->at(0);
    const poly_float keytrack = input(kKeytrack)->at(0);
    poly_float input_midi = (midi_note - root_key) * keytrack;
    const poly_float note_offset = snapTranspose(input_midi, input(kTranspose)->at(0), transpose_quantize_) +
                                   input(kTune)->at(0);
    last_quantized_transpose_ = note_offset;
    const poly_float pitch_ratio = utils::noteOffsetToRatio(note_offset);

    const int play_mode = utils::iclamp(static_cast<int>(input(kPlayMode)->at(0)[0] + 0.5f), 0, kNumPlayModes - 1);
    const int phase_mode = utils::iclamp(static_cast<int>(input(kPhaseMode)->at(0)[0] + 0.5f), 0, kNumPhaseModes - 1);
    const int spectral_effect = utils::iclamp(static_cast<int>(input(kSpectralEffect)->at(0)[0] + 0.5f),
                                              0, kNumSpectralEffects - 1);
    const bool freeze = input(kFreeze)->at(0)[0] >= 0.5f;
    const poly_float note_gate = utils::clamp(input(kNotePressed)->at(0), 0.0f, 1.0f);

    poly_float* raw_output = output(kRaw)->buffer;
    poly_float* levelled_output = output(kLevelled)->buffer;
    for (int frame = 0; frame < num_samples; ++frame) {
      current_pan += delta_pan;
      current_level += delta_level;

      poly_float raw = 0.0f;
      for (int lane_index = 0; lane_index < poly_float::kSize; ++lane_index) {
        LaneState& lane = lanes_[static_cast<size_t>(lane_index)];
        if (!lane.analysis_valid) {
          const int length = sample_->activeLength() >> Sample::kUpsampleTimes;
          if (length > 1) {
            const float position_control = input(kPosition)->at(frame)[lane_index];
            const float speed = input(kSpeed)->at(frame)[lane_index];
            if (reset_mask[lane_index] || play_mode == kManual)
              lane.fallback_position = juce::jlimit(0.0, length - 1.0, position_control * (length - 1.0));
            const float value = readFallbackSample(lane_index, lane.fallback_position);
            raw.set(lane_index, juce::jlimit(-4.0f, 4.0f, value));
            if (!freeze && play_mode != kManual) {
              lane.fallback_position += speed * sample_->activeSampleRate() / std::max(1, getSampleRate());
              if (play_mode == kReverse)
                lane.fallback_position -= 2.0 * speed * sample_->activeSampleRate() / std::max(1, getSampleRate());
              while (lane.fallback_position >= length)
                lane.fallback_position -= length;
              while (lane.fallback_position < 0.0)
                lane.fallback_position += length;
            }
          }
          continue;
        }

        if (lane.samples_until_frame <= 0) {
          if (!freeze) {
            advancePosition(lane, play_mode, input(kPosition)->at(frame)[lane_index],
                            input(kSpeed)->at(frame)[lane_index],
                            input(kLoopStart)->at(frame)[lane_index],
                            input(kLoopEnd)->at(frame)[lane_index]);
          }

          const float ratio = pitch_ratio[lane_index];
          const float root_note = root_key[lane_index];
          synthesizeFrame(lane, 0, ratio, root_note, phase_mode, spectral_effect, -1.0f);
          synthesizeFrame(lane, 1, ratio, root_note, phase_mode, spectral_effect, 1.0f);
          lane.write_pos = (lane.write_pos + SpectralAnalysis::kHop) % SpectralAnalysis::kFftSize;
          lane.samples_until_frame = SpectralAnalysis::kHop;
        }

        const float left = lane.overlap_l[static_cast<size_t>(lane.read_pos)] * (1.0f / 1.5f);
        const float right = lane.overlap_r[static_cast<size_t>(lane.read_pos)] * (1.0f / 1.5f);
        lane.overlap_l[static_cast<size_t>(lane.read_pos)] = 0.0f;
        lane.overlap_r[static_cast<size_t>(lane.read_pos)] = 0.0f;
        lane.read_pos = (lane.read_pos + 1) % SpectralAnalysis::kFftSize;
        --lane.samples_until_frame;

        const bool left_lane = (lane_index & 1) == 0;
        const float value = left_lane ? left : right;
        raw.set(lane_index, finite(value) ? juce::jlimit(-4.0f, 4.0f, value * 0.75f) : 0.0f);
      }

      raw *= note_gate;
      raw_output[frame] = raw;
      levelled_output[frame] = current_pan * current_level * current_level * raw;
      if (!utils::isFinite(levelled_output[frame]))
        levelled_output[frame] = 0.0f;
    }

    if (reset_mask.anyMask()) {
      clearOutputBufferForReset(reset_mask, kReset, kRaw);
      clearOutputBufferForReset(reset_mask, kReset, kLevelled);
    }

    sample_->markUnused();
  }
} // namespace vital
