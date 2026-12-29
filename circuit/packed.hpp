// =============================================================================
//  circuit/packed.hpp  -  data that have been packed to be smaller
// =============================================================================
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace ckt {

// What 'deflate' has packed (.zip, .gz, .png): 'out' gets it, at most so many bytes. False: the data are damaged, or there are more.
// 'end': where in 'in' the packed data are over.
bool inflate(const std::string& in, size_t from, std::string& out, size_t most, size_t* end = nullptr);
// And the other way round. Not as small as it could be, but quick.
std::string deflated(const std::string& in);
// The sum that stands at the end of what zlib has packed; of the parts of a text one after the other.
std::uint32_t adler(const std::string& in, std::uint32_t before = 1);

}  // namespace ckt
