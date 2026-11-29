#ifndef JUAN_PROTOCOLO_H
#define JUAN_PROTOCOLO_H

#include <string>

namespace juan {

class Protocolo {

public:

    static constexpr int VERSION = 1;

    static std::string bienvenida();

    static std::string respuestaCorrecta();

    static std::string respuestaError();

    static bool validar(const std::string& mensaje);
};

}

#endif