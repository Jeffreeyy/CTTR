#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <vector>

namespace cttr::garage {
struct Model;
using Preview=std::shared_ptr<const Model>;

// The board uses one cached sprite for the selector artwork and another
// for the animated model. Both are immutable after window-thread loading.
constexpr int panelSize=512;
using Panel=std::shared_ptr<const std::vector<std::uint32_t>>;
struct Selection {
    Preview model;
    Panel panel;
    explicit operator bool() const { return model && panel; }
};
struct Artwork;
class Catalog {
    std::shared_ptr<const Artwork> art;
    std::array<Preview,8> drivers;
    std::array<Preview,24> cars;
    std::array<Panel,4> modes;
    Selection current;
    unsigned last=~0u;
public:
    Selection load(const std::filesystem::path& iso,unsigned driver,unsigned car,bool choosingCar);
    Panel modePanel(const std::filesystem::path& iso,unsigned selected);
};
std::vector<std::uint32_t> render(const Model&,int size,float seconds);
}
