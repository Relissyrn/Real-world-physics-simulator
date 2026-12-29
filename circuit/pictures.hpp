// =============================================================================
//  circuit/pictures.hpp  -  pictures, and the files that they are kept in
// =============================================================================
#pragma once

#include <string>
#include <vector>

namespace ckt {

struct Picture {
    int                        w = 0, h = 0, each = 3;  // each: bytes of a dot: 1 grey; 3 red, green, blue; 4 also how solid it is
    std::vector<unsigned char> dots;                    // row by row from the top
    int                        held = 1;                // how the camera was held, as Exif counts it: 1 upright, 6 a quarter to the left ...
    Picture() = default;
    Picture(int w_, int h_, int each_) : w(w_), h(h_), each(each_), dots(static_cast<size_t>(w_) * static_cast<size_t>(h_) * static_cast<size_t>(each_)) {}
    unsigned char*       row(int y) { return dots.data() + static_cast<size_t>(y) * static_cast<size_t>(w) * static_cast<size_t>(each); }
    const unsigned char* row(int y) const { return dots.data() + static_cast<size_t>(y) * static_cast<size_t>(w) * static_cast<size_t>(each); }
};

constexpr long long kMostDots = 64000000;  // of a picture

// Reads a .jpg, .png, .bmp, .ppm or .pgm. False: it is none of them, or damaged; 'why' says so. 'grey': only how bright it is.
bool readPicture(const std::string& file, Picture& to, std::string& why, bool grey = false);
// The kind of file by its first bytes: "JPEG", "PNG", "BMP", "PPM", or "".
const char* pictureKind(const std::string& file);

std::string jpegOf(const Picture& p, int quality, bool fine = false);  // quality 1 to 100; fine: the colours of every dot, not of every fourth
std::string pngOf(const Picture& p);
std::string bmpOf(const Picture& p);
std::string ppmOf(const Picture& p);

Picture reduced(const Picture& p, int by);          // one dot for each square of by x by
Picture upright(const Picture& p);                  // turned as 'held' says
Picture withEach(const Picture& p, int each);       // as grey, in colours, or with solidity

}  // namespace ckt
