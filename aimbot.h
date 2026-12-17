#pragma once

// Aim assist with two steering modes:
//
//   camera - writes the gameplay camera pitch/yaw toward the target bone via
//            _SET_GAMEPLAY_CAM_RAW_PITCH / _RAW_YAW.  The per-degree screen
//            sensitivity is *measured at runtime* (a 2-degree nudge observed
//            through the screen projector), so no rotation-convention formula
//            is assumed and no sign can be wrong.
//   mouse  - injects relative mouse movement toward the target's screen
//            position via SendInput, i.e. aims the way a human would.
//
// Target selection is shared: nearest player to the screen centre inside the
// FOV circle, optionally requiring clear line of sight.  The entity list comes
// from Esp::Tick(), so the aim point is exactly the drawn head bone.

namespace Aimbot
{
	// Per-frame: pick/hold a target and steer toward it.  Everything is gated
	// on settings, the menu being closed, a ready bridge and the game window
	// being foreground; any gate closing releases the target immediately.
	void Tick();
}
