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

#include "noise_module.h"

namespace vital {

  NoiseModule::NoiseModule() : SynthModule(kNumInputs, kNumOutputs), noise_(nullptr), on_(nullptr) {
    noise_ = new NoiseSource();
    was_on_ = std::make_shared<bool>(true);
  }

  void NoiseModule::init() {
    on_ = createBaseControl("noise_on");
    Value* type = createBaseControl("noise_type");
    Value* slope = createBaseControl("noise_filter_slope");
    Output* level = createPolyModControl("noise_level", true, true);
    Output* pan = createPolyModControl("noise_pan");
    Output* width = createPolyModControl("noise_width");
    Output* low_cutoff = createPolyModControl("noise_low_cutoff", true, true);
    Output* high_cutoff = createPolyModControl("noise_high_cutoff", true, true);

    noise_->useInput(input(kReset), NoiseSource::kReset);
    noise_->useInput(input(kNotePressed), NoiseSource::kNotePressed);
    noise_->plug(type, NoiseSource::kType);
    noise_->plug(level, NoiseSource::kLevel);
    noise_->plug(pan, NoiseSource::kPan);
    noise_->plug(width, NoiseSource::kWidth);
    noise_->plug(low_cutoff, NoiseSource::kLowCutoff);
    noise_->plug(high_cutoff, NoiseSource::kHighCutoff);
    noise_->plug(slope, NoiseSource::kFilterSlope);
    noise_->useOutput(output(kRaw), NoiseSource::kRaw);
    noise_->useOutput(output(kLevelled), NoiseSource::kLevelled);

    addProcessor(noise_);
    SynthModule::init();
  }

  void NoiseModule::process(int num_samples) {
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
