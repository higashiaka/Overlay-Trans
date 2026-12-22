#include "overlaytrans/network/SubtitleServer.h"

int main() {
    overlaytrans::network::serveSubtitle({"quote: \"\\\n\t\x01", "translation", 3000}, 0);
}
