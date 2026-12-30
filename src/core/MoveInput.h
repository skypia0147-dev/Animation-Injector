#pragma once

// 우리 동작 중 플레이어의 이동 입력 방향 (1.2.5).
//
// In its directional setting TDM turns the player toward the movement keys and hands the game the keys as the body
// sees them (forward). While the player is animation driven it does neither (TdmTurn.h). The runtime turned the body in
// its stead but left the input as the camera sees it, so whatever reads it from the body went a second time the key's
// way: with right held the body had turned right, and a dodge mod's roll went right of that, that is back (12-30 user
// report with TK Dodge, reproduced with DMCO's key; without bFollowTDM the body stays, and so did not happen).
//
// So the input is turned into the body's frame here too, as the movement handler takes it, before any later input
// handler reads it.
namespace AnimationInjector::MoveInput {
void Install();
}
