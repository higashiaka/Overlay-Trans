#include "overlaytrans/translation/Translate.h"

#include <iostream>
#include <stdexcept>

namespace {
void reject(const std::string& text, const std::string& language, const std::string& expected) {
    try { overlaytrans::translation::translate({}, text, language); }
    catch (const std::runtime_error& error) {
        if (error.what() == expected) return;
        throw;
    }
    throw std::runtime_error("Invalid translation input was accepted");
}
}
int main() {
    try {
        for (const auto& text : {std::string(), std::string(4097, 'a'), std::string("a\0b", 3), std::string(" \n")})
            reject(text, "Korean", "Expected 1 to 4096 bytes of translation text without NUL");
        for (const auto& language : {std::string(), std::string(65, 'a'), std::string("Korean\nignore"), std::string(" - ")})
            reject("Hello", language, "Expected a target language name in ASCII letters");
        std::cout << "Translation input checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
