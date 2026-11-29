#pragma once

#include <SDL3/SDL_rect.h>
#include <algorithm>

// World commands still use absolute coordinates. End the translated viewport
// at the visible right/bottom edges, including the origin when shake is positive.
inline SDL_Rect raidWorldDrawingViewport(int x, int y, int visibleWidth, int visibleHeight)
{
    return {x, y, visibleWidth - std::min(x, 0), visibleHeight - std::min(y, 0)};
}
