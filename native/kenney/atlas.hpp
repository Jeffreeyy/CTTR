#pragma once
#include <algorithm>
#include <iterator>
#include <string_view>

namespace cttr::glyph {
struct Image {
    std::string_view name;
    const unsigned* palette;
    const char* indices;
    unsigned pixel(int x,int y) const {
        return palette[static_cast<unsigned char>(indices[y*128+x])];
    }
};
const Image* findImage(std::string_view name);
}
