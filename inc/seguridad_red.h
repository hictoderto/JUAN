#ifndef JUAN_SEGURIDAD_RED_H
#define JUAN_SEGURIDAD_RED_H

#include <string>

namespace juan {

bool ipAutorizada(
    const std::string& ip,
    const std::string& red,
    const std::string& mascara);

}

#endif