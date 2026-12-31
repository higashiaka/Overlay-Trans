#pragma once

#include "ApiTranslator.h"

namespace overlaytrans::translation {
StreamPost makeStreamTransport(std::uint16_t port, bool secure, int timeout);
JsonPost makeWinHttpTransport(std::uint16_t port = 443, bool secure = true, int timeout = 4000);
}
