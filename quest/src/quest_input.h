// Touch controllers as the Xbox pad the recompiled game already reads through SDL.
#pragma once

namespace dante_input {

// Safe to call every presented frame. Attaches the virtual pad once SDL is up.
void pump();

}  // namespace dante_input
