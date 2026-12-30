// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "Params.h"

/** Presets and saved states are the same short text: a version, a name, and the settings that differ from the
    defaults. It may come from anywhere, so every line is checked and every number is put within its range. */
namespace surr
{
struct Preset
{
    std::string id, name, category, about;
    Values values = defaultValues();
};

constexpr int formatVersion = 1;
constexpr size_t maxPresetSize = 64 * 1024;

std::string toText (const Preset&);
/** Leaves the preset alone and returns false if the text is not a preset at all, or made by a newer version. */
bool fromText (std::string_view text, Preset&);

/** Reads the bank of factory presets: many presets after each other. */
std::vector<Preset> readBank (std::string_view text);
}
