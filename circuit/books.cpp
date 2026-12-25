// =============================================================================
//  circuit/books.cpp  -  the libraries that are written in Python
// =============================================================================
//  They are texts, and run in the machine like the program that uses them (see Book
//  in machine.hpp). Here is where they are found.
// =============================================================================
#include "machine.hpp"

#include <algorithm>

namespace ckt {
namespace {

template <class Test>
const Book* find(Language l, Test test) {
    const int here = l == Language::Python ? Book::Pi : l == Language::MicroPython ? Book::Micro : Book::Sketch;
    for (const std::vector<Book>* all : {&chipBooks(), &drawBooks(), &piBooks(), &microBooks(), &arduinoBooks(), &serialBooks(), &signalBooks(), &wireBooks(), &boardBooks()})
        for (const Book& b : *all)
            if ((b.where & here) && test(b)) return &b;
    return nullptr;
}

}  // namespace

const std::vector<const Book*>& sketchBooks() {
    static const std::vector<const Book*> kAll = [] {
        std::vector<const Book*> all;
        for (const std::vector<Book>* some : {&arduinoBooks(), &serialBooks(), &wireBooks(), &boardBooks()})
            for (const Book& b : *some)
                if (b.header) all.push_back(&b);
        return all;
    }();
    return kAll;
}
const Book* bookNamed(const std::string& name, Language l) {
    return find(l, [&](const Book& b) { return name == b.name; });
}
bool packageNamed(const std::string& name, Language l) {
    return find(l, [&](const Book& b) { return std::strncmp(b.name, name.c_str(), name.size()) == 0 && b.name[name.size()] == '.'; }) != nullptr;
}
std::vector<std::string> librariesFor(Language l) {
    std::vector<std::string> all;
    find(l, [&](const Book& b) {
        if (b.name[0] != '_' && (l != Language::Arduino || b.header)) all.push_back(b.name);  // (the others are only for these)
        return false;
    });
    return all;
}

}  // namespace ckt
