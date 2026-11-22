#include "cliente.h"
#include "job.h"
#include "types.h"
#include "logger.h"
#include "event_loop.h"

#include <cerrno>
#include <csignal>
#include <cstring>
#include <exception>
#include <map>
#include <queue>
#include <string>
#include <unordered_map>
#include <vector>
#include <unistd.h>

using namespace juan;
using namespace std;

// Estado compartido administrado por main.cpp.
extern unordered_map<int, ClienteTCP> clientes;
extern queue<Job> trabajosEnCola;
extern vector<Job> RuningJobs;
extern map<JobID, pid_t> mapaIdPid;
extern map<JobID, int> mapaIdPidfd;
extern const int MAX_JOBS;
extern const int MAX_COLA;

bool cancelarEnCola(JobID id, sqlite3* dbConn, std::shared_ptr<Logger> logger);
int enviarSenalPidfd(int pidfd, int senal);
bool programarCancelacion(JobID id, std::shared_ptr<Logger> logger, EventLoop& loop);
void correr(Job nuevoJob, std::shared_ptr<Logger> logger, EventLoop& loop);

JobID registrarJobRed(sqlite3* dbConn, const string& comando, s8 estado) {

    sqlite3_stmt* stmt = nullptr;

    const char* sql = "INSERT INTO jobs (command, status) VALUES (?, ?)";

    if (sqlite3_prepare_v2(dbConn, sql, -1, &stmt, nullptr) != SQLITE_OK) {

        return -1;
    }

    sqlite3_bind_text(stmt, 1, comando.c_str(), -1, SQLITE_TRANSIENT);

    sqlite3_bind_int(stmt, 2, estado);

    JobID id = -1;

    if (sqlite3_step(stmt) == SQLITE_DONE) {
        id = static_cast<JobID>(sqlite3_last_insert_rowid(dbConn));
    }

    sqlite3_finalize(stmt);

    return id;
}

string procesarComando(const string& comando, sqlite3* dbConn, std::shared_ptr<Logger> logger, EventLoop& loop) {

    // ==========================================
    // AYUDA
    // ==========================================
    if (comando == "ayuda" || comando == "help") {

        return "Comandos disponibles:\n"
               "  ayuda          - Mostrar ayuda\n"
               "  status         - Mostrar estados de JUAN\n"
               "  correr <cmd>   - Ejecutar comando Linux\n"
               "  cancelar <id>  - Cancelar un job\n"
               "  corriendo      - Mostrar jobs activos\n"
               "  cola           - Mostrar jobs en cola\n"
               "  jobs           - Mostrar todos los jobs\n"
               "  salir          - Cerrar esta conexion";
    }

    // ==========================================
    // STATUS
    // ==========================================
    if (comando == "status") {

        string respuesta;
        respuesta += "JUAN funcionando...\n";

        respuesta += "Clientes conectados: " + to_string(clientes.size()) + "\n";

        respuesta +=
            "Jobs activos: " + to_string(RuningJobs.size()) + "/" + to_string(MAX_JOBS) + "\n";

        respuesta +=
            "Jobs en cola: " + to_string(trabajosEnCola.size()) + "/" + to_string(MAX_COLA);

        return respuesta;
    }

    // ==========================================
    // CANCELAR
    // ==========================================
    if (comando.rfind("cancelar ", 0) == 0) {

        string idTexto = comando.substr(9);

        if (idTexto.empty()) {
            return "Debes indicar el ID del job.";
        }

        try {

            size_t posicion = 0;
            JobID id = stoll(idTexto, &posicion);

            if (posicion != idTexto.size() || id < 0) {
                return "ID invalido.";
            }

            // Primero comprobar si el job está en cola.
            if (cancelarEnCola(id, dbConn, logger)) {

                return "Job " + to_string(id) + " cancelado y eliminado de la cola.";
            }

            // Si no está en cola, buscarlo entre los activos.
            auto it = mapaIdPid.find(id);

            if (it == mapaIdPid.end()) {

                return "No existe un job con ID " + to_string(id) + ".";
            }

            bool yaCancelando = false;

            for (auto& job : RuningJobs) {

                if (job.id == id) {

                    if (job.status == CANCELING) {
                        yaCancelando = true;
                    } else {
                        job.status = CANCELING;
                    }

                    break;
                }
            }

            if (yaCancelando) {

                return "El job " + to_string(id) + " ya tiene una cancelacion pendiente.";
            }

            if (enviarSenalPidfd(mapaIdPidfd.at(id), SIGTERM) == 0) {

                if (!programarCancelacion(id, logger, loop)) {
                    return "SIGTERM enviado al job " + to_string(id) +
                           ", pero no se pudo programar el timeout.";
                }

                return "Cancelacion solicitada para job " + to_string(id) + ". Timeout: 5000 ms.";
            }

            logger->error("Error al enviar SIGTERM: {}", strerror(errno));

            return "Error al solicitar la cancelacion del job " + to_string(id) + ".";

        } catch (const exception&) {

            return "ID invalido.";
        }
    }

    // ==========================================
    // CORRIENDO
    // ==========================================
    if (comando == "corriendo") {

        if (RuningJobs.empty()) {
            return "No hay jobs ejecutandose.";
        }

        string respuesta = "Jobs activos:\n";

        for (const auto& job : RuningJobs) {

            auto it = mapaIdPid.find(job.id);

            pid_t pid = (it != mapaIdPid.end()) ? it->second : -1;

            respuesta += "ID: " + to_string(job.id) + " | PID: " + to_string(pid) +
                         " | Comando: " + job.command +
                         " | Estado: " + string(Jobs_tatus_str(job.status)) + "\n";
        }

        return respuesta;
    }

    // ==========================================
    // COLA
    // ==========================================
    if (comando == "cola") {

        if (trabajosEnCola.empty()) {
            return "No hay Jobs en cola.";
        }

        string respuesta = "Jobs en cola:\n";

        auto auxiliar = trabajosEnCola;

        while (!auxiliar.empty()) {

            const auto& job = auxiliar.front();

            respuesta += "ID: " + to_string(job.id) + " | PID: --" + " | Comando: " + job.command +
                         " | Estado: " + string(Jobs_tatus_str(job.status)) + "\n";

            auxiliar.pop();
        }

        return respuesta;
    }

    // ==========================================
    // JOBS (ACTIVOS + EN COLA)
    // ==========================================
    if (comando == "jobs") {

        string respuesta;

        // Jobs activos.
        if (RuningJobs.empty()) {

            respuesta += "No hay jobs ejecutandose.\n";

        } else {

            respuesta += "Jobs activos:\n";

            for (const auto& job : RuningJobs) {

                auto it = mapaIdPid.find(job.id);

                pid_t pid = (it != mapaIdPid.end()) ? it->second : -1;

                respuesta += "ID: " + to_string(job.id) + " | PID: " + to_string(pid) +
                             " | Comando: " + job.command +
                             " | Estado: " + string(Jobs_tatus_str(job.status)) + "\n";
            }
        }

        // Jobs en cola.
        if (trabajosEnCola.empty()) {

            respuesta += "\nNo hay Jobs en cola.\n";

        } else {

            respuesta += "\nJobs en cola:\n";

            auto auxiliar = trabajosEnCola;

            while (!auxiliar.empty()) {

                const auto& job = auxiliar.front();

                respuesta += "ID: " + to_string(job.id) + " | PID: --" +
                             " | Comando: " + job.command +
                             " | Estado: " + string(Jobs_tatus_str(job.status)) + "\n";

                auxiliar.pop();
            }
        }

        return respuesta;
    }

    // ==========================================
    // CORRER
    // ==========================================
    if (comando == "correr" || comando.rfind("correr ", 0) == 0) {

        string cmd = comando == "correr" ? "" : comando.substr(7);

        if (cmd.empty()) {
            return "Debes escribir un comando despues de 'correr'.";
        }

        // Hay espacio para ejecutar inmediatamente.
        if (RuningJobs.size() < static_cast<size_t>(MAX_JOBS)) {

            JobID id = registrarJobRed(dbConn, cmd, LAUNCHED);

            if (id == -1) {
                return "No se pudo registrar el job en SQLite.";
            }

            Job nuevoJob{};

            nuevoJob.id = id;
            nuevoJob.command = cmd;
            nuevoJob.status = LAUNCHED;

            correr(nuevoJob, logger, loop);

            return "Job creado.\nID: " + to_string(id);
        }

        // Si no hay espacio, intentar agregarlo a la cola.
        if (trabajosEnCola.size() < static_cast<size_t>(MAX_COLA)) {

            JobID id = registrarJobRed(dbConn, cmd, QUEUED);

            if (id == -1) {
                return "No se pudo registrar el job en SQLite.";
            }

            Job nuevoJob{};

            nuevoJob.id = id;
            nuevoJob.command = cmd;
            nuevoJob.status = QUEUED;

            trabajosEnCola.push(nuevoJob);

            return "Job creado en cola.\n"
                   "ID: " +
                   to_string(id) + "\nPosicion en cola: " + to_string(trabajosEnCola.size()) + "/" +
                   to_string(MAX_COLA);
        }

        return "Limite de trabajos alcanzado.\n"
               "Activos: " +
               to_string(MAX_JOBS) + " | Cola: " + to_string(MAX_COLA);
    }

    // ==========================================
    // SALIR
    // ==========================================
   
 if (comando == "salir" || comando == "exit") {
        return "Cerrando conexion con JUAN...";
    }
    // ==========================================
    // COMANDO INVALIDO
    // ==========================================
    return "Comando invalido. Escribe 'ayuda' para ver los comandos.";
}