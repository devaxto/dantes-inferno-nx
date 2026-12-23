// Theater mode and first person, following SplatQuest:
// a frame the game did not render from the head is shown on a virtual screen.
// First person starts only after a camera hook marks the frame as rendered from the head.
#pragma once

#include "vr_math.h"

namespace dante_vr {

enum class ViewMode { Theater, FirstPerson };

// DANTE_VR_VIEW=theater forces the screen. Anything else asks for first person.
ViewMode requested_mode();

// Game thread, once the camera hook has written the head view for this frame.
void note_rendered_from_head(const Pose& head, float aspect, float fovy_degrees);
void end_frame();

struct RenderedView {
  Pose head;
  float aspect = 16.0f / 9.0f;
  float fovy = 70.0f;
};

// True when the last few frames were rendered from the head. Otherwise the compositor uses the theater screen.
bool rendered_view(RenderedView& view);

}  // namespace dante_vr
