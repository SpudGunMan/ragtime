#ifndef RAGTIME_OVERLAY_LETTERS_H
#define RAGTIME_OVERLAY_LETTERS_H

#include <memory>

#include "ragtime/overlay/Paint.h"

// The letters for what is laid over a picture, drawn by wxWidgets in the
// system's fonts (overlay::Painter does the rest). On the window's thread.
std::shared_ptr<ragtime::overlay::Letters> systemLetters();

#endif
