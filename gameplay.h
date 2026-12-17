#pragma once

// The Gameplay tab: aimbot, ESP, combat extras, vehicle/movement extras and
// the overlay instruments.  Tick() is the per-frame feature driver (it runs
// whether the menu is open or not, from the present hook in main.cpp);
// Render() draws the tab body.  IsCapturing() reports an armed key-bind
// capture so the present loop can leave the toggle key alone while a binding
// is being pressed - the same contract Config::IsCapturing() serves.

namespace Gameplay
{
	void Tick();
	void Render();

	bool IsCapturing();
}
