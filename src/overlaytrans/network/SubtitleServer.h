#pragma once

#include "overlaytrans/subtitle/Subtitle.h"
#include <cstdint>

namespace overlaytrans::network {
// Serves one immutable batch cue on IPv4 loopback until the process is stopped.
// Port zero selects a free port. Prints the selected port and a fresh pairing token.
void serveSubtitle(const subtitle::Subtitle& subtitle, std::uint16_t port);
}
