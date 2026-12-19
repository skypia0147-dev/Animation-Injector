#pragma once
#include "core/PoseTrackReader.h"
#include "core/UpperStabilize.h"
#include <vector>

// One bone's rotation read from and written to a generator's dense pose track (core/PoseTrackReader.h checks the track),
// and a bone's chain in the skeleton. Shared by the part layers (core/UpperLayer.cpp) and <Action aimPitch>
// (core/AimPitch.cpp).
namespace AnimationInjector::PoseTrackBones {
using Quat = UpperStabilize::Quat;
inline constexpr int kPoseTrack = 2;  // hkbGeneratorOutput::TRACK_POSE (core/CarryPoseLock)

inline bool ReadRotation(const PoseTrackReader::Output& output, int bone, Quat& out) {
    const auto r = PoseTrackReader::Read(output, kPoseTrack, bone);
    if (r.error) return false;
    out = {r.qs[4], r.qs[5], r.qs[6], r.qs[7]};
    return std::isfinite(out[0]) && std::isfinite(out[1]) && std::isfinite(out[2]) && std::isfinite(out[3]);
}
// Writes one bone's rotation (Havok x, y, z, w) over a dense track already validated by a read of that bone.
inline void WriteRotation(PoseTrackReader::Output& output, int bone, const Quat& q) {
    const auto read = PoseTrackReader::Read(output, kPoseTrack, bone);
    if (read.error) return;
    auto* base = const_cast<std::byte*>(reinterpret_cast<const std::byte*>(output.tracks));
    PoseTrackReader::Header header;
    std::memcpy(
        &header, base + sizeof(PoseTrackReader::Master) + kPoseTrack * sizeof(PoseTrackReader::Header), sizeof(header));
    std::memcpy(base + header.offset + bone * 48 + 4 * sizeof(float), q.data(), 4 * sizeof(float));
}
// The bone's chain from the root, by the skeleton's parent indices; empty when the name is not there.
std::vector<int> Chain(const RE::hkaSkeleton* skeleton, const char* name, int& index);
}
