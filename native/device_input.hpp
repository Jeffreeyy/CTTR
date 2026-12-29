#pragma once
#include "input_glyph.hpp"
#include <cstdlib>

namespace cttr::ui {
// Ignore drift, resting triggers and the trip back to centre. A held stick
// must move deliberately before it can reclaim prompts after a mouse event.
struct AxisActivity {
    int last[6]{};
    bool moved(unsigned axis,int value) {
        if (axis>=6) return false;
        int& before=last[axis];
        const int magnitude=std::abs(value);
        const int threshold=axis<4?8000:3500;
        if (magnitude<threshold/2) {before=0;return false;}
        if (magnitude<threshold || std::abs(value-before)<2500) return false;
        const bool active=value*before<=0 || magnitude>std::abs(before);
        before=value;
        return active;
    }
};
}
