#pragma once
#include "vector_timing.hpp"
#include <map>
#include <vector>

namespace cttr::vectors {
// Simulate the short pipeline once at build time. An incoming state is
// local to a PC. Only branches with distinct incoming latencies need a
// runtime state index. The delay slot executes on both successors.
struct Schedule {
    using State = machine::vu::Scoreboard;
    struct Site {
        std::vector<State> arrivals;
        std::vector<unsigned> stalls;
    };
    struct Step { unsigned pc, index; State after; };
    std::map<unsigned, Site> sites;
    std::map<std::pair<unsigned, unsigned>, std::vector<unsigned>> transitions;
    bool valid = true;

    Schedule(const uint8_t *code, unsigned mask, unsigned entry, int local_return) {
        using namespace machine::vu;
        std::vector<Step> work;
        auto execute = [&](unsigned pc, State before, const Step *previous) {
            Site &site = sites[pc];
            auto it = std::find(site.arrivals.begin(), site.arrivals.end(), before);
            unsigned id = unsigned(it - site.arrivals.begin());
            // Bound the offline work on unfamiliar uploads. The interpreter
            // has the identical scoreboard without a limit on control flow.
            if (id >= 64) { valid = false; return Step{}; }
            if (previous) {
                auto &edge = transitions[{previous->pc, pc}];
                if (previous->index >= edge.size()) edge.resize(previous->index + 1);
                edge[previous->index] = id;
            }
            auto pair = fetch(code, mask, pc);
            State after = before;
            auto stall = after.issue(Dependencies(pair.low, pair.high));
            if (it == site.arrivals.end()) {
                site.arrivals.push_back(before);
                site.stalls.push_back(stall);
            }
            return Step{pc, id, after};
        };
        // A PC can be reached as both a slot and a normal instruction.
        // Only the latter should discover its own outgoing branches.
        std::map<unsigned, uint64_t> queued;
        auto visit = [&](Step step) {
            auto bit = uint64_t{1} << step.index;
            if (!(queued[step.pc] & bit)) work.push_back(step);
            queued[step.pc] |= bit;
        };
        visit(execute(entry, {}, nullptr));
        while (valid && !work.empty()) {
            auto step = work.back();
            work.pop_back();
            auto pc = step.pc;
            auto pair = fetch(code, mask, pc);
            auto next = (pc + 8) & mask;
            if (pair.ends() || pair.branch()) {
                if (fetch(code, mask, next).branch()) { valid = false; break; }
                step = execute(next, step.after, &step);
                if (pair.ends()) continue;
                unsigned op = pair.low >> 25;
                if (op == 36 || op == 37) {
                    if (local_return >= 0) visit(execute(local_return, step.after, &step));
                    continue;
                }
                auto target = (next + 8 * (pair.low & 2047)) & mask;
                visit(execute(target, step.after, &step));
                if (op == 32 || op == 33) continue;
                next = (next + 8) & mask;
            }
            visit(execute(next, step.after, &step));
        }
    }
};
} // namespace cttr::vectors
