#include "InvitationQr.h"
#include <iostream>

int main()
{
    auto code = ReadInvitationQr("<svg><path style=\"fill:#000000\" d=\"M0,0h1v1h-1zM20,0h1v1h-1zM0,20h1v1h-1z\"/></svg>");
    if (code.size != 21 || code.modules.size() != 3 || code.modules[2] != std::make_pair(0,20)) {
        std::cerr << "Could not read Chatmail's QR module path\n";
        return 1;
    }
    for (const auto* invalid : {"<svg/>", "<path d=\"M177,0h1v1h-1z\"/>",
            "<path d=\"M-1,0h1v1h-1z\"/>", "<path d=\"M20,20h1v1h\"/>",
            "<path d=\"M21,21h1v1h-1z\"/>"}) {
        if (ReadInvitationQr(invalid).size) {
            std::cerr << "Accepted a malformed QR path\n";
            return 1;
        }
    }
}
