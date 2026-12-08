#pragma once

// Critical Charge and Great Critical Charge read IsSprinting at the hit (their PERK conditions: the Forward attack
// type and IsSprinting == 1). An action plays outside the vanilla sprint state, and the engine turns sprinting off
// as it starts (11-30: 0.004 s after the NBTP - MCO's sprint power attack began), so those perks never applied.
// While a hit is calculated (HitData::Populate), an attacker whose running action started while it sprinted counts
// as sprinting; the flag goes back the moment the calculation returns, so movement, stamina, the graph and the
// camera never see it.
namespace AnimationInjector::SprintHit {

// Finds every call to HitData::Populate (Address Library 42832 / 44001) in the game's code by its target, checks
// each site (CallSite::Verify) and hooks it; another plugin's hook at a site is kept and called. Logs the sites
// found and hooked (written=N).
void Install();

}  // namespace AnimationInjector::SprintHit
