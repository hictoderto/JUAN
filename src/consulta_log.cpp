#include "consulta_log.h"

#include <deque>
#include <fstream>
#include <exception>

namespace juan {

std::string consultarLog(const std::string& ruta,
                         std::size_t cantidad) {

    if (cantidad == 0 || cantidad > 1000) {
        return "La cantidad debe estar entre 1 y 1000.";
    }

    std::ifstream archivo(ruta);

    if (!archivo.is_open()) {
        return "No se pudo abrir el archivo de log.";
    }

    std::deque<std::string> lineas;

    std::string linea;

    while (std::getline(archivo, linea)) {

        lineas.push_back(linea);

        if (lineas.size() > cantidad) {
            lineas.pop_front();
        }
    }

    if (archivo.bad()) {
        return "Error leyendo el archivo de log.";
    }

    if (lineas.empty()) {
        return "El archivo de log esta vacio.";
    }

    std::string respuesta = "=== LOG DE JUAN ===\n";

    for (const auto& registro : lineas) {

        respuesta += registro + "\n";
    }

    return respuesta;
}

bool esComandoLog(const std::string& comando) {

    return comando == "log" ||
           comando.rfind("log ", 0) == 0;
}

std::string procesarComandoLog(const std::string& comando) {

    std::size_t cantidad = 20;

    if (comando != "log") {

        try {

            std::string argumento = comando.substr(4);

            std::size_t posicion = 0;

            int numero = std::stoi(argumento, &posicion);

            if (posicion != argumento.size() ||
                numero < 1 || numero > 1000) {

                return "Uso: log [cantidad entre 1 y 1000]";
            }

            cantidad = static_cast<std::size_t>(numero);

        } catch (const std::exception&) {

            return "Uso: log [cantidad entre 1 y 1000]";
        }
    }

    return consultarLog("juan_log", cantidad);
}

}