// =============================================================================
//  circuit/cards.hpp  -  the memory card of a circuit
// =============================================================================
#pragma once

#include "card.hpp"
#include "devices.hpp"

#include <memory>
#include <string>
#include <vector>

namespace ckt {

std::unique_ptr<Device> makeCard(const Part& p);

// What the lab shows of it
struct CardLook {
    std::shared_ptr<Store> store;
    bool                   in     = true;   // it is in its slot
    bool                   awake  = false, ready = false, writes = false;  // somebody has woken it; it is through with that
    bool                   legible = true;  // it has a file system that the boards know
    long long              blocksRead = 0, blocksWritten = 0;
    double                 weak = 0.0;      // V: what was left of its supply when that broke down under what the card takes; 0: it has not
};
bool lookAtCard(const Device* d, CardLook& look);  // false: this is none
bool eraseOnCard(Device* d, const std::string& path);  // what a program has put there, or a folder; false: there is no such thing

std::uint32_t cardBlocks(int size);                // of the choices in its field "size"

}  // namespace ckt
