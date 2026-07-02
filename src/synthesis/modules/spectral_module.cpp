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

#include "spectral_module.h"

namespace vital {

  SpectralModule::SpectralModule() : SynthModule(kNumInputs, kNumOutputs), spectral_(nullptr), on_(nullptr) {
    spectral_ = new SpectralSource();
    was_on_ = std::make_shared<bool>(true);
  }

  void SpectralModule::init() {
    on_ = createBaseControl("spectral_on");
    Value* keytrack = createBaseControl("spectral_keytrack");
    Value* root_key = createBaseControl("spectral_root_key");
    Value* transpose_quantize = createBaseControl("spectral_transpose_quantize");
    Value* transpose_quantize_key = createBaseControl("spectral_transpose_quantize_key");
    Value* transpose_quantize_scale = createBaseControl("spectral_transpose_quantize_scale");
    Value* transpose_quantize_mode = createBaseControl("spectral_transpose_quantize_mode");
    Value* play_mode = createBaseControl("spectral_play_mode");
    Value* freeze = createBaseControl("spectral_freeze");
    Value* keep_fundamental = createBaseControl("spectral_keep_fundamental");
    Value* phase_mode = createBaseControl("spectral_phase_mode");
    Value* preserve_transients = createBaseControl("spectral_preserve_transients");
    Value* spectral_effect = createBaseControl("spectral_effect");
    Output* level = createPolyModControl("spectral_level", true, true);
    Output* transpose = createPolyModControl("spectral_transpose");
    Output* tune = createPolyModControl("spectral_tune");
    Output* position = createPolyModControl("spectral_position", true, true);
    Output* speed = createPolyModControl("spectral_speed");
    Output* loop_start = createPolyModControl("spectral_loop_start", true, true);
    Output* loop_end = createPolyModControl("spectral_loop_end", true, true);
    Output* bin_low = createPolyModControl("spectral_bin_low", true, true);
    Output* bin_high = createPolyModControl("spectral_bin_high", true, true);
    Output* spectral_shift = createPolyModControl("spectral_shift");
    Output* spectral_stretch = createPolyModControl("spectral_stretch");
    Output* spectral_blur = createPolyModControl("spectral_blur");
    Output* spectral_tilt = createPolyModControl("spectral_tilt");
    Output* phase_randomize = createPolyModControl("spectral_phase_randomize");
    Output* effect_amount = createPolyModControl("spectral_effect_amount");
    Output* pan = createPolyModControl("spectral_pan");

    spectral_->useInput(input(kReset), SpectralSource::kReset);
    spectral_->useInput(input(kMidi), SpectralSource::kMidi);
    spectral_->useInput(input(kNotePressed), SpectralSource::kNotePressed);
    spectral_->plug(keytrack, SpectralSource::kKeytrack);
    spectral_->plug(root_key, SpectralSource::kRootKey);
    spectral_->plug(level, SpectralSource::kLevel);
    spectral_->plug(transpose, SpectralSource::kTranspose);
    spectral_->plug(transpose_quantize, SpectralSource::kTransposeQuantize);
    spectral_->plug(transpose_quantize_key, SpectralSource::kTransposeQuantizeKey);
    spectral_->plug(transpose_quantize_scale, SpectralSource::kTransposeQuantizeScale);
    spectral_->plug(transpose_quantize_mode, SpectralSource::kTransposeQuantizeMode);
    spectral_->plug(tune, SpectralSource::kTune);
    spectral_->plug(play_mode, SpectralSource::kPlayMode);
    spectral_->plug(position, SpectralSource::kPosition);
    spectral_->plug(speed, SpectralSource::kSpeed);
    spectral_->plug(loop_start, SpectralSource::kLoopStart);
    spectral_->plug(loop_end, SpectralSource::kLoopEnd);
    spectral_->plug(bin_low, SpectralSource::kBinLow);
    spectral_->plug(bin_high, SpectralSource::kBinHigh);
    spectral_->plug(spectral_shift, SpectralSource::kSpectralShift);
    spectral_->plug(spectral_stretch, SpectralSource::kSpectralStretch);
    spectral_->plug(spectral_blur, SpectralSource::kSpectralBlur);
    spectral_->plug(spectral_tilt, SpectralSource::kSpectralTilt);
    spectral_->plug(phase_randomize, SpectralSource::kPhaseRandomize);
    spectral_->plug(freeze, SpectralSource::kFreeze);
    spectral_->plug(keep_fundamental, SpectralSource::kKeepFundamental);
    spectral_->plug(phase_mode, SpectralSource::kPhaseMode);
    spectral_->plug(preserve_transients, SpectralSource::kPreserveTransients);
    spectral_->plug(spectral_effect, SpectralSource::kSpectralEffect);
    spectral_->plug(effect_amount, SpectralSource::kEffectAmount);
    spectral_->plug(pan, SpectralSource::kPan);
    spectral_->useOutput(output(kRaw), SpectralSource::kRaw);
    spectral_->useOutput(output(kLevelled), SpectralSource::kLevelled);

    addProcessor(spectral_);
    SynthModule::init();
  }

  void SpectralModule::process(int num_samples) {
    const bool on = on_->value();

    if (on)
      SynthModule::process(num_samples);
    else if (*was_on_) {
      output(kRaw)->clearBuffer();
      output(kLevelled)->clearBuffer();
    }

    *was_on_ = on;
  }
} // namespace vital
