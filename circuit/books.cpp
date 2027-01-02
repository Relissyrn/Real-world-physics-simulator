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
    for (const std::vector<Book>* all : {&chipBooks(), &drawBooks(), &pilBooks(), &visionBooks(), &piBooks(), &microBooks(), &arduinoBooks(), &serialBooks(), &signalBooks(), &wireBooks(), &boardBooks(), &controlBooks(), &letterBooks(), &colourBooks(), &taskBooks(), &espBooks(), &standardBooks(), &zeroBooks(), &moreBooks(), &numpyBooks(), &networkBooks(), &cameraBooks(), &espCamBooks(), &fileBooks(), &cardBooks(), &infraredBooks(), &remoteBooks(), &netBooks(), &webBooks(), &siteBooks(), &talkBooks(), &wifiBooks(), &pageBooks(), &dataBooks(), &typesBooks(), &linuxBooks(), &toolBooks()})
        for (const Book& b : *all)
            if ((b.where & here) && test(b)) return &b;
    return nullptr;
}

}  // namespace

const std::vector<const Book*>& sketchBooks() {
    static const std::vector<const Book*> kAll = [] {
        std::vector<const Book*> all;
        for (const std::vector<Book>* some : {&arduinoBooks(), &serialBooks(), &wireBooks(), &boardBooks(), &controlBooks(), &letterBooks(), &colourBooks(), &taskBooks(), &espBooks(), &networkBooks(), &espCamBooks(), &fileBooks(), &cardBooks(), &infraredBooks(), &remoteBooks(), &netBooks(), &webBooks(), &siteBooks(), &talkBooks(), &wifiBooks(), &pageBooks(), &dataBooks()})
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
const Book* halfOf(const std::string& module, Language l) {
    if (l == Language::Python && module.compare(0, 8, "gpiozero") == 0) return bookNamed("_zero", l);
    const std::string native = nativeModule(module, l);
    return native.empty() || native[0] == '_' ? nullptr : bookNamed("_" + native, l);
}
std::vector<std::string> librariesFor(Language l) {
    std::vector<std::string> all;
    const auto               in = [](const std::vector<Book>& these, const Book& b) { return std::any_of(these.begin(), these.end(), [&b](const Book& o) { return &o == &b; }); };
    find(l, [&](const Book& b) {  // (what belongs to the language itself is none of them)
        if (b.name[0] != '_' && (l != Language::Arduino || b.header) && !in(standardBooks(), b) && !in(moreBooks(), b)) all.push_back(b.name);
        return false;
    });
    return all;
}

}  // namespace ckt
