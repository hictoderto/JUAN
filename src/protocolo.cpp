#include "protocolo.h"

namespace juan {

std::string Protocolo::bienvenida() {

    return "JUAN/" +
           std::to_string(VERSION) + "\n";
}

std::string Protocolo::respuestaCorrecta() {

    return "OK JUAN/" +
           std::to_string(VERSION) + "\n";
}

std::string Protocolo::respuestaError() {

    return "ERROR UNSUPPORTED_PROTOCOL\n";
}

bool Protocolo::validar(const std::string& mensaje) {

    return mensaje ==
           "HELLO JUAN/" + std::to_string(VERSION);
}

}