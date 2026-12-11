/*
 * This file is part of The Synthstrom Audible Deluge Firmware.
 *
 * The Synthstrom Audible Deluge Firmware is free software: you can redistribute it and/or modify it under the
 * terms of the GNU General Public License as published by the Free Software Foundation,
 * either version 3 of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY;
 * without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along with this program.
 * If not, see <https://www.gnu.org/licenses/>.
 */

#pragma once
#include "gui/menu_item/toggle.h"
#include "gui/views/arranger_view.h"
#include "model/settings/runtime_feature_settings.h"
#include "model/song/song.h"

namespace deluge::gui::menu_item::arranger_loop {

/// Song menu: whether the arranger loop lanes (community feature) stay on the bottom rows of arranger view, with the
/// tracks scrolling above them, or scroll along below the bottom track. Kept in the song.
class PinLanes final : public Toggle {
public:
	using Toggle::Toggle;

	void readCurrentValue() override { this->setValue(currentSong->arrangerLoopLanesPinned); }
	void writeCurrentValue() override {
		currentSong->arrangerLoopLanesPinned = this->getValue();
		arrangerView.loopLanesPinnedChanged();
	}

	bool isRelevant(ModControllableAudio* modControllable, int32_t whichThing) const override {
		return runtimeFeatureSettings.isOn(RuntimeFeatureSettingType::ArrangerLoop);
	}
};

} // namespace deluge::gui::menu_item::arranger_loop
