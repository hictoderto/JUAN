#include "cliente.h"
#include "database.h"
#include "event_loop.h"
#include "juan_session.h"
#include "logger.h"

#include <filesystem>
#include <iostream>
#include <memory>
#include <sqlite3.h>
#include <utility>

using namespace juan;
using namespace std;

int main() {

    // ==========================================
    // INICIALIZAR LOGGER
    // ==========================================
    auto output = OFSOutput::open("juan_log");

    if (!output) {
        cerr << "Error al abrir archivo de log." << endl;
        return 1;
    }

    auto logger = make_shared<Logger>(std::move(*output), LogLevel::INFO);

    // ==========================================
    // CREAR DIRECTORIOS
    // ==========================================
    filesystem::create_directories("logs/job_output");

    filesystem::create_directories("logs/job_error");

    // ==========================================
    // CONECTAR BASE DE DATOS
    // ==========================================
    auto db = DB::connect("data.db", logger);

    if (!db) {

        logger->error("Error conectando a SQLite");

        return 1;
    }

    sqlite3* dbConn = db->db;

    // ==========================================
    // INICIALIZAR SESION
    // ==========================================
    auto session = JuanSession::init(logger, std::move(*db));

    if (!session) {

        logger->error("Error inicializando sesion");

        return 1;
    }

    // ==========================================
    // CREAR TABLA JOBS
    // ==========================================
    const char* sql = R"(
        CREATE TABLE IF NOT EXISTS jobs (
            id INTEGER PRIMARY KEY,
            command TEXT NOT NULL,
            status INTEGER NOT NULL,
            queued_at INTEGER,
            launched_at INTEGER,
            finished_at INTEGER,
            result INTEGER
        ) STRICT;
    )";

    char* error = nullptr;

    if (sqlite3_exec(dbConn, sql, nullptr, nullptr, &error) != SQLITE_OK) {

        logger->error("Error creando tabla jobs: {}", error ? error : sqlite3_errmsg(dbConn));

        sqlite3_free(error);

        return 1;
    }

    // ==========================================
    // CREAR EVENT LOOP
    // ==========================================
    auto resultadoLoop = EventLoop::create(logger);

    if (!resultadoLoop) {

        logger->error("Error creando EventLoop");

        return 1;
    }

    auto& loop = *resultadoLoop;

    // ==========================================
    // CREAR OBJETO CLIENTE
    // ==========================================
    Cliente cliente(dbConn, logger, loop);

    // ==========================================
    // EJECUTAR JUAN
    // ==========================================
    return cliente.ejecutar(5050);
}