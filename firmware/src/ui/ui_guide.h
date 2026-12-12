#pragma once

#include "ui_trace.h"

enum class GuideSection { Topics, FirstHunt, GhostLore };

// Lesson numbers start at 1 in each section.
TraceIcon ui_guide_icon(int lesson);
void ui_guide_example(const UiRect& panel, int lesson, GuideSection section = GuideSection::Topics);
