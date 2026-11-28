// bfed_undo.h - OWNER: C. PURE undo/redo stack (no engine). One "stroke" (a whole finger drag) = one undo step.
#pragma once
#include <vector>
#include <utility>

namespace edu {

struct Change { int layer, idx, before, after; };
typedef std::vector<Change> Stroke;

struct Stack {
    std::vector<Stroke> done, undone;
    size_t limit = 200;  // at least 100 steps are required; 200 is cheap (strokes are tiny)

    void clear() { done.clear(); undone.clear(); }
    void push(Stroke s) {
        if (s.empty()) return;
        done.push_back(std::move(s));
        if (done.size() > limit) done.erase(done.begin());
        undone.clear();
    }
    bool can_undo() const { return !done.empty(); }
    bool can_redo() const { return !undone.empty(); }
    // The caller applies the returned stroke: undo -> walk it BACKWARDS setting `before`; redo -> walk it FORWARDS setting `after`.
    bool undo(Stroke& out) {
        if (done.empty()) return false;
        out = std::move(done.back()); done.pop_back();
        undone.push_back(out);
        return true;
    }
    bool redo(Stroke& out) {
        if (undone.empty()) return false;
        out = std::move(undone.back()); undone.pop_back();
        done.push_back(out);
        return true;
    }
};

}  // namespace edu
