#ifndef JUAN_CONSULTA_LOG_H
#define JUAN_CONSULTA_LOG_H

#include <string>
#include <cstddef>

namespace juan {

std::string consultarLog(const std::string& ruta,
                         std::size_t cantidad);

bool esComandoLog(const std::string& comando);

std::string procesarComandoLog(const std::string& comando);

}

#endif