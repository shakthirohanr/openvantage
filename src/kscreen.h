// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "display.h"
#include <KScreen/Types>

PanelModes laptop_display (const KScreen::ConfigPtr &config);
KScreen::ConfigPtr with_rate (const KScreen::ConfigPtr &config, int rate);
