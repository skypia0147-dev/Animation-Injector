#include "PCH.h"
#include "core/PoseTrackBones.h"

namespace AnimationInjector::PoseTrackBones {
std::vector<int> Chain(const RE::hkaSkeleton* skeleton, const char* name, int& index) {
    index = -1;
    for (int i = 0; i < skeleton->bones._size; ++i)
        if (const char* n = skeleton->bones._data[i].name.c_str(); n && _stricmp(n, name) == 0) index = i;
    std::vector<int> chain;
    if (index < 0 || skeleton->parentIndices._size != skeleton->bones._size) return chain;
    for (int b = index; b >= 0 && chain.size() < 64; b = skeleton->parentIndices._data[b])
        chain.insert(chain.begin(), b);
    return chain;
}
}
