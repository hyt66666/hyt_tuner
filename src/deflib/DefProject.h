/*
 * This file is part of romHEX14.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include "DefLibrary.h"

class Project;

// Connects projects with the definition library.
namespace deflib {

DefLibrary::Source sourceOf(const Project &project);

// Stores the definitions of a project in the background.  Does nothing when
// the user switched that off.
void learn(const Project &project);

bool learnsAutomatically();
void setLearnsAutomatically(bool on);
bool matchesAutomatically();             // compare every new ROM with the library
void setMatchesAutomatically(bool on);

} // namespace deflib
