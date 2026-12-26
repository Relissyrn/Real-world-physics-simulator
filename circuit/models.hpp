// =============================================================================
//  circuit/models.hpp  -  small neural networks for the ready circuits
// =============================================================================
#pragma once

#include <string>

namespace ckt {

// The bytes of "digits.tflite" (it reads a handwritten digit) or "sine.tflite" (it has learned the sine). models.cpp is written by
// reference/networks/train.py, which also trains them.
std::string modelNamed(const std::string& name);

}  // namespace ckt
