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

#include "gui/context_menu/fugue_overwrite.h"
#include "gui/l10n/l10n.h"
#include "gui/menu_item/menu_item.h"
#include "gui/menu_item/submenu.h"
#include "gui/ui/ui.h"
#include "model/fugue/fugue.h"
#include "model/settings/runtime_feature_settings.h"

// Menu items for the Fugue community feature. The work happens in model/fugue/fugue.cpp.

namespace deluge::gui::menu_item::fugue_menu {

/// The "Fugue" entry of the clip menu. Hidden unless the community feature is switched on.
class Root final : public Submenu {
public:
	using Submenu::Submenu;

	bool isRelevant(ModControllableAudio* modControllable, int32_t whichThing) const override {
		return runtimeFeatureSettings.isOn(RuntimeFeatureSettingType::Fugue);
	}

	// Leaving the menu ends the visit, so the next one asks before overwriting again. (Not done on the way in:
	// beginSession() also runs each time the "Overwrite?" question closes.)
	void endSession() override {
		deluge::fugue::fugue.endVisit();
		Submenu::endSession();
	}
};

/// Press SELECT: roll new layers, or (previous) bring back the roll before. Nothing to enter.
class Roll final : public MenuItem {
public:
	Roll(l10n::String newName, bool newPrevious) : MenuItem(newName), previous(newPrevious) {}

	MenuItem* selectButtonPress() override {
		using deluge::fugue::fugue;
		deluge::fugue::Result result = previous ? fugue.previous() : fugue.roll();
		if (result == deluge::fugue::Result::NEEDS_CONFIRMATION
		    && context_menu::fugueOverwrite.setupAndCheckAvailability()) {
			openUI(&context_menu::fugueOverwrite);
		}
		return NO_NAVIGATION;
	}
	bool shouldEnterSubmenu() override { return false; }

private:
	bool previous;
};

} // namespace deluge::gui::menu_item::fugue_menu
