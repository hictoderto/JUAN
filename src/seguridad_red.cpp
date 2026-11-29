#include "seguridad_red.h"

#include <arpa/inet.h>

namespace juan {

bool ipAutorizada(
    const std::string& ip,
    const std::string& red,
    const std::string& mascara) {

    in_addr direccionCliente{};
    in_addr direccionRed{};
    in_addr mascaraRed{};

    if (inet_pton(AF_INET, ip.c_str(),
                  &direccionCliente) != 1) {
        return false;
    }

    // Permitir conexiones desde localhost.
    if (ip == "127.0.0.1") {
        return true;
    }

    if (inet_pton(AF_INET, red.c_str(),
                  &direccionRed) != 1) {
        return false;
    }

    if (inet_pton(AF_INET, mascara.c_str(),
                  &mascaraRed) != 1) {
        return false;
    }

    return
        (direccionCliente.s_addr & mascaraRed.s_addr) ==
        (direccionRed.s_addr & mascaraRed.s_addr);
}

}