#include "cliente.h"
#include "database.h"
#include "event_loop.h"
#include "job.h"
#include "juan_session.h"
#include "logger.h"

#include <filesystem>
#include <iostream>
#include <memory>
#include <sqlite3.h>
#include <string>
#include <utility>

using namespace juan;
using namespace std;
bool revisarJobsInconclusos(sqlite3* dbConn, const shared_ptr<Logger>& logger) {

    const char* sql = "SELECT id, command FROM jobs WHERE status = ?";
    sqlite3_stmt* stmt = nullptr;

    int rc = sqlite3_prepare_v2(dbConn, sql, -1, &stmt, nullptr);

    if (rc != SQLITE_OK) {
        logger->error("Error preparando busqueda de jobs inconclusos: {}", sqlite3_errmsg(dbConn));
        return false;
    }

    rc = sqlite3_bind_int(stmt, 1, LAUNCHED);

    if (rc != SQLITE_OK) {
        logger->error("Error buscando jobs inconclusos: {}", sqlite3_errmsg(dbConn));
        sqlite3_finalize(stmt);
        return false;
    }

    while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {

        JobID id = sqlite3_column_int64(stmt, 0);

        const auto* command_text = sqlite3_column_text(stmt, 1);

        string command =
            command_text ? reinterpret_cast<const char*>(command_text) : "(comando no disponible)";

        logger->warn("El job {} ({}) quedo en estado LAUNCHED; "
                     "no se registro su finalizacion "
                     "y el proceso pudo interrumpirse en la ejecucion anterior.",
                     id, command);
    }

    sqlite3_finalize(stmt);

    if (rc != SQLITE_DONE) {
        logger->error("Error leyendo jobs inconclusos: {}", sqlite3_errmsg(dbConn));
        return false;
    }

    return true;
}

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
    // REVISAR JOBS INCONCLUSOS
    // ==========================================
    if (!revisarJobsInconclusos(dbConn, logger)) {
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