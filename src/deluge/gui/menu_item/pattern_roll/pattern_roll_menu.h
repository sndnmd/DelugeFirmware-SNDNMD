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
#include "definitions_cxx.hpp"
#include "gui/l10n/l10n.h"
#include "gui/menu_item/menu_item.h"
#include "gui/menu_item/selection.h"
#include "gui/menu_item/submenu.h"
#include "gui/ui/sound_editor.h"
#include "gui/views/instrument_clip_view.h"
#include "hid/display/display.h"
#include "model/drum/drum.h"
#include "model/instrument/kit.h"
#include "model/settings/runtime_feature_settings.h"
#include "model/song/song.h"
#include <strings.h>

/// Menu for the pattern roll (community feature): swap a kit row's notes for a random pattern file from the row's
/// pool. Sits in the sound editor's menu of a kit row and of the kit (affect-entire). See the PATTERN ROLL section of
/// instrument_clip_view.cpp.
namespace deluge::gui::menu_item::pattern_roll {

/// The submenu. Only there while the feature is enabled.
class Root final : public Submenu {
public:
	using Submenu::Submenu;

	bool isRelevant(ModControllableAudio* modControllable, int32_t whichThing) const override {
		return runtimeFeatureSettings.isOn(RuntimeFeatureSettingType::PatternRoll);
	}
};

/// Which folder inside PATTERNS/RHYTHMIC/DRUM the drum's patterns are rolled from. Per drum, so not in the kit's
/// affect-entire menu.
class Pool final : public Selection {
public:
	using Selection::Selection;

	bool isRelevant(ModControllableAudio* modControllable, int32_t whichThing) const override {
		return !soundEditor.editingKitAffectEntire();
	}

	void beginSession(MenuItem* navigatedBackwardFrom) override {
		// The folders are read from the card each time the item is entered
		instrumentClipView.patternRollListPools();
		Selection::beginSession(navigatedBackwardFrom);
	}

	void readCurrentValue() override {
		int32_t value = 0; // "None"
		Drum* drum = getDrum();
		if (drum != nullptr) {
			char const* name;
			for (int32_t i = 0; (name = instrumentClipView.patternRollPoolName(i)) != nullptr; i++) {
				if (!strcasecmp(name, drum->patternRollPool.c_str())) {
					value = i + 1;
					break;
				}
			}
		}
		this->setValue(value);
	}

	void writeCurrentValue() override {
		Drum* drum = getDrum();
		if (drum == nullptr) {
			return;
		}
		int32_t value = this->getValue();
		char const* name = (value >= 1) ? instrumentClipView.patternRollPoolName(value - 1) : nullptr;
		if (name != nullptr) {
			drum->patternRollPool = name;
		}
		else {
			drum->patternRollPool.clear();
		}
		drum->patternRollLastFile.clear();
	}

	deluge::vector<std::string_view> getOptions(OptType optType) override {
		(void)optType;
		deluge::vector<std::string_view> options{l10n::getView(l10n::String::STRING_FOR_NONE)};
		char const* name;
		for (int32_t i = 0; (name = instrumentClipView.patternRollPoolName(i)) != nullptr; i++) {
			options.push_back(name);
		}
		return options;
	}

private:
	static Drum* getDrum() {
		Kit* kit = getCurrentKit();
		return (kit != nullptr) ? kit->selectedDrum : nullptr;
	}
};

/// An action: pressing SELECT on it rolls (direction 1) or steps back one roll (direction -1). Nothing is entered, so
/// BACK leaves the menu as usual. In a kit row's menu it acts on that row; in the kit's affect-entire menu on every
/// row that has a pool.
class Roll final : public MenuItem {
public:
	Roll(l10n::String newName, int32_t newDirection) : MenuItem(newName), direction(newDirection) {}

	MenuItem* selectButtonPress() override {
		instrumentClipView.patternRollFromMenu(direction, soundEditor.editingKitAffectEntire());
		return NO_NAVIGATION;
	}
	bool shouldEnterSubmenu() override { return false; }

private:
	int32_t direction;
};

} // namespace deluge::gui::menu_item::pattern_roll
