// =============================================================================
//  circuit/minds.hpp  -  what goes on in the neural networks of a program, for the lab to show
// =============================================================================
#pragma once

#include "network.hpp"

#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace ckt {

// A file tells of small steps: a product, an addition, a curve. Several of them are what people call a layer, and here they are put together.
struct Stage {
    enum What { Input, Dense, Pictures, Memory, Other };
    struct View {  // a tensor with what comes out of it
        int    at    = -1;
        int    maps  = -1;                // which of its axes counts pictures; -1: there are none
        int    batch = -1;                // and which the samples that go through the network at the same time; -1: that is not known
        double scale = 0.0, zero = 0.0;   // of whole numbers that stand for others, if the tensor does not tell itself
    };
    What              what = Other;
    std::string       name, curve;        // "Conv 3 x 3" and "ReLU"; of an input what the model calls it
    std::vector<int>  nodes;              // of the graph
    std::vector<int>  from;               // the stages that its numbers come from
    int               rank = 0;           // how many stages lie between it and the inputs
    std::vector<View> views;              // the same numbers, in one shape or in several
    int               weights = -1;       // of a dense one: the tensor that tells how much each number that comes in counts for each that goes out
    int               scales = -1, zeros = -1;  // what its whole numbers stand for, if an .onnx tells that in tensors
    bool              across  = false;    // each row of it belongs to one that goes out
    int               enters  = -1;       // the tensor that comes in, if it is a single one
    bool              direct  = false;    // what comes in has the order in which from[0] shows it
    bool              each    = false;    // and each number that goes out comes from the one at the same place
    long long         units   = 0;        // so many numbers go out, or pictures; 0: that is not known before it runs
    double            learned = 0.0;      // so many numbers it has learned
    bool              result  = false;    // what comes out is what the network says
};
std::vector<Stage> stagesOf(const Network& n);
// The weights of a dense stage as they work: for each number that goes out a row, with one for each that comes in. Nothing: it has none.
std::vector<float> weightsOf(const Network& n, const Stage& s);
// Numbers of a tensor from a place on, every step-th, as what they stand for.
void               numbersAt(const Network& n, const Stage::View& v, const Tensor& t, long long from, long long step, size_t many, double* to);

// A network that a program has loaded, and what became of its last run.
struct Mind {
    std::string                         name;                   // its file; nothing: the program had its bytes
    std::shared_ptr<const Network>      net;
    std::vector<std::pair<int, Tensor>> in;                     // what it was given
    long long                           runs = 0;
    double                              at = 0.0, takes = 0.0;  // s: when that was over, and how long the board needed for it
    NetworkPace                         pace{};                 // of the board
    bool                                apart = false;          // it is computed outside the lab: only what goes in is known, and what comes out of its layers has to be worked out once more
    // For those who look. What comes out of each layer is kept as long as somebody does.
    bool                                watched = false;
    std::vector<Stage>                  stages;
    std::shared_ptr<const std::vector<char>> shown;             // the tensors that they show
    std::vector<Tensor>                 values;                 // and what is in them
    std::vector<Layer>                  layers;                 // what each layer had to do
    void look();                                                // somebody does, from now on
};

}  // namespace ckt
