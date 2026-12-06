#pragma once

#include <juce_core/juce_core.h>

// Puts a file on the system clipboard as a file, as Finder or Explorer copy one, so a host such as
// REAPER pastes it as a media item. Returns false if the clipboard could not be set.
bool copyFileToClipboard (const juce::File& file);
