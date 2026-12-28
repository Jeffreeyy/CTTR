#pragma once
#include <vector>

namespace cttr::render {
// When a race supplies exact camera and kart transforms, only bodywork
// without a strip match needs a UV search. Copies on material seams must
// still agree, including copies that never ask for a match themselves.
class SharedMatches {
    static constexpr int unknown = -2;
    std::vector<int> next, result;
public:
    void reset(const std::vector<int>& owners) {
        next.assign(owners.size(), -1);
        result.assign(owners.size(), unknown);
        // Link each group in submission order, preserving tie breaks.
        for (int i = int(owners.size()) - 1; i >= 0; --i) {
            const int first = owners[i];
            if (first == i) continue;
            next[i] = next[first];
            next[first] = i;
        }
    }

    template<class Vertices, class Find, class Score>
    int resolve(int first, const Vertices& vertices, Find find, Score score) {
        int& best = result[first];
        if (best != unknown) return best;
        best = find(vertices[first]);
        for (int i = next[first]; i >= 0; i = next[i]) {
            const auto& v = vertices[i];
            const int candidate = find(v);
            if (score(v, candidate) < score(v, best)) best = candidate;
        }
        return best;
    }
};
}
