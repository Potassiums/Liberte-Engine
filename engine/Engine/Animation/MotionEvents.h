#pragma once
#include "Engine/Animation/Animation.h"
#include "Engine/Animation/Animator.h"

#include <vector>

namespace Engine
{

// Has the animator remember the events of a clip from the one phase to the other. One at the later phase belongs to
// what comes next, unless the clip ends there. `motion`: what is said to have told them.
void TellEvents(Animator& animator, const std::string& motion, const Animation& clip, float from, float to, bool loops,
	uint64_t step);
// Keeps the list short. Those of this step stay in any case.
void ForgetOldEvents(std::vector<MotionEvent>& events, uint64_t step);

} // namespace Engine
