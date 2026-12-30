#pragma once
#include <cstdint>
#include <filesystem>
#include <memory>
#include <vector>

namespace cttr::garage {
struct Model;
using Preview=std::shared_ptr<const Model>;

// The window thread loads the chosen pair. The GS thread renders immutable
// meshes into two of the menu's existing, independently textured glyphs.
struct Selection {
    Preview driver,car;
    explicit operator bool() const { return driver && car; }
};
Selection load(const std::filesystem::path& iso, unsigned driver, unsigned car);
std::vector<std::uint32_t> render(const Model&,int size,float seconds);
}
