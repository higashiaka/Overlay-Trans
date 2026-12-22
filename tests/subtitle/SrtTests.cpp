#include "overlaytrans/subtitle/Subtitle.h"

#include <iostream>
#include <stdexcept>

namespace {
void reject(const overlaytrans::subtitle::Subtitle& subtitle) {
    try { overlaytrans::subtitle::toSrt(subtitle); }
    catch (const std::runtime_error&) { return; }
    throw std::runtime_error("Invalid subtitle was accepted");
}
}
int main() {
    try {
        using overlaytrans::subtitle::toSrt;
        if (toSrt({" hello\r\n\n world ", " translated\ttext ", 11001}) !=
            "1\n00:00:00,000 --> 00:00:11,001\nhello world\ntranslated text\n\n")
            throw std::runtime_error("Incorrect SRT formatting");
        if (toSrt({"a", "b", 1}).find("00:00:00,001") == std::string::npos ||
            toSrt({"a", "b", 30000}).find("00:00:30,000") == std::string::npos)
            throw std::runtime_error("Incorrect SRT duration boundary");
        reject({"a", "b", 0}); reject({"a", "b", 30001});
        reject({" \r\n", "b", 1}); reject({"a", "", 1});
        std::cout << "SRT timing, text normalization and validation passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
