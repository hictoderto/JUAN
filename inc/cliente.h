#ifndef JUAN_CLIENTE_H
#define JUAN_CLIENTE_H

#include <memory>
#include <string>
#include <sqlite3.h>

namespace juan {
class Logger;
class EventLoop;
}

// Misma logica para comandos locales y TCP.
std::string procesarComando(const std::string& comando, sqlite3* dbConn,
                           std::shared_ptr<juan::Logger> logger, juan::EventLoop& loop);

#endif