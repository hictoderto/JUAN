#include "cliente.h"
#include "consulta_log.h"
#include "parser.h"
#include "protocolo.h"
#include "resource_usage.h"
#include "seguridad_red.h"
#include "timestamp.h"
#include <algorithm>
#include <arpa/inet.h>
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <fcntl.h>
#include <iostream>
#include <limits>
#include <netinet/in.h>
#include <readline/history.h>
#include <readline/readline.h>
#include <sys/epoll.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>
#include <utility>

#ifndef P_PIDFD
#define P_PIDFD 3
#endif

using namespace juan;
using namespace std;

// Constructor de la clase Cliente.
Cliente::Cliente(sqlite3* dbConn, shared_ptr<Logger> logger, EventLoop& loop)
    : dbConn(dbConn), logger(std::move(logger)), loop(loop) {}

// ==========================================
// REGISTRAR JOB EN SQLITE
// ==========================================
JobID Cliente::registrarJobRed(const string& comando, s8 estado) {

    sqlite3_stmt* stmt = nullptr;

    const char* sql = "INSERT INTO jobs (command, status, queued_at) "
                      "VALUES (?, ?, ?)";

    if (sqlite3_prepare_v2(dbConn, sql, -1, &stmt, nullptr) != SQLITE_OK) {
        return -1;
    }

    sqlite3_bind_text(stmt, 1, comando.c_str(), -1, SQLITE_TRANSIENT);

    sqlite3_bind_int(stmt, 2, estado);

    sqlite3_bind_int64(stmt, 3, Timestamp::now().as_s64());

    JobID id = -1;

    if (sqlite3_step(stmt) == SQLITE_DONE) {
        id = static_cast<JobID>(sqlite3_last_insert_rowid(dbConn));
    }

    sqlite3_finalize(stmt);

    return id;
}

// ==========================================
// PROCESAR COMANDOS
// ==========================================
string Cliente::procesarComando(const string& comando) {

    // ==========================================
    // AYUDA
    // ==========================================
    if (comando == "ayuda" || comando == "help") {

        return "Comandos disponibles:\n"
               "  ayuda          - Mostrar ayuda\n"
               "  status <id>    - Mostrar estado y recursos de un job\n"
               "  status         - Mostrar estados de JUAN\n"
               "  correr <cmd>   - Ejecutar comando Linux\n"
               "  cancelar <id>  - Cancelar un job\n"
               "  corriendo      - Mostrar jobs activos\n"
               "  cola           - Mostrar jobs en cola\n"
               "  jobs           - Mostrar todos los jobs\n"
               "  log [cantidad] - Consultar log (solo local)\n"
               "  salir          - Cerrar esta conexion";
    }
    if (comando.rfind("status ", 0) == 0) {

        try {

            std::string argumento = comando.substr(7);

            std::size_t posicion = 0;

            long long valor = std::stoll(argumento, &posicion);

            if (posicion != argumento.size() || valor <= 0 ||
                valor > std::numeric_limits<JobID>::max()) {

                return "ID invalido.\n";
            }

            return statusJob(static_cast<JobID>(valor));

        } catch (const std::exception&) {

            return "Uso: status <id>\n";
        }
    }

    // ==========================================
    // STATUS
    // ==========================================
    if (comando == "status") {

        string respuesta;

        respuesta += "JUAN funcionando...\n";

        respuesta += "Clientes conectados: " + to_string(clientes.size()) + "\n";

        respuesta += view();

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
            if (cancelarEnCola(id)) {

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

            if (kill(-it->second, SIGTERM) == 0) {

                if (!programarCancelacion(id)) {

                    return "SIGTERM enviado al job " + to_string(id) +
                           ", pero no se pudo programar el timeout.";
                }

                return "Cancelacion solicitada para job " + to_string(id) +
                       ". Timeout: " + to_string(TIMEOUT_CANCELACION_MS) + " ms.";
            }

            logger->error("Error al enviar SIGTERM al grupo: {}", strerror(errno));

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

        string respuesta = "Jobs activos:\n\n";

        for (const auto& job : RuningJobs) {

            auto it = mapaIdPid.find(job.id);

            pid_t pid = (it != mapaIdPid.end()) ? it->second : -1;

            respuesta += "ID: " + to_string(job.id) + " | PID: " + to_string(pid) +
                         " | Comando: " + job.command +
                         " | Estado: " + string(Jobs_tatus_str(job.status)) + "\n";

            if (pid > 0) {

                respuesta += view_group(pid);

            } else {

                respuesta += "Recursos no disponibles.\n";
            }

            respuesta += "\n";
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
        // Validar el comando mediante el parser.
        auto resultadoParser = parse_command(cmd);

        if (!resultadoParser) {
            return "Comando invalido: " + string(status_str(resultadoParser.error()));
        }

        if (resultadoParser->empty() || resultadoParser->front().empty()) {
            return "Debes escribir un comando valido.";
        }

        // Hay espacio para ejecutar inmediatamente.
        if (RuningJobs.size() < static_cast<size_t>(MAX_JOBS)) {

            JobID id = registrarJobRed(cmd, LAUNCHED);

            if (id == -1) {
                return "No se pudo registrar el job en SQLite.";
            }

            Job nuevoJob{};

            nuevoJob.id = id;
            nuevoJob.command = cmd;
            nuevoJob.status = LAUNCHED;

            correr(nuevoJob);

            return "Job creado.\nID: " + to_string(id);
        }

        // Si no hay espacio, intentar agregarlo a la cola.
        if (trabajosEnCola.size() < static_cast<size_t>(MAX_COLA)) {

            JobID id = registrarJobRed(cmd, QUEUED);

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
    // CONSULTAR LOG
    // ==========================================
    if (esComandoLog(comando)) {

        logger->flush();

        return procesarComandoLog(comando);
    }

    // ==========================================
    // COMANDO INVALIDO
    // ==========================================
    return "Comando invalido. Escribe 'ayuda' para ver los comandos.";
}
// ==========================================
// ABRIR PIDFD
// ==========================================
int Cliente::abrirPidfd(pid_t pid) {

    return static_cast<int>(syscall(SYS_pidfd_open, pid, 0));
}

// ==========================================
// ENVIAR SEÑAL PIDFD
// ==========================================
int Cliente::enviarSenalPidfd(int pidfd, int senal) {

    return static_cast<int>(syscall(SYS_pidfd_send_signal, pidfd, senal, nullptr, 0));
}
// ==========================================
// PROGRAMAR CANCELACION
// ==========================================
bool Cliente::programarCancelacion(JobID id) {

    auto plazo = Reloj::now() + std::chrono::milliseconds(TIMEOUT_CANCELACION_MS);

    auto resultado = loop.add_deadline_event(plazo, [this, id]() {
        temporizadoresCancelacion.erase(id);

        auto it = mapaIdPid.find(id);

        if (it == mapaIdPid.end()) {
            return;
        }

        pid_t pgid = it->second;

        if (kill(-pgid, SIGKILL) == 0) {

            logger->info("[TIMEOUT] Job {}: se envio SIGKILL al grupo {}.", id, pgid);

        } else if (errno != ESRCH) {

            logger->error("Error enviando SIGKILL al grupo del job {}: {}", id, strerror(errno));
        }

        auto pidfdIt = mapaIdPidfd.find(id);

        if (pidfdIt == mapaIdPidfd.end()) {
            return;
        }

        int pidfd = pidfdIt->second;

        // Si el evento fue retirado, el padre ya termino.
        if (handlesEventos.find(pidfd) == handlesEventos.end()) {

            finalizarJob(pidfd);
        }

        // Si el padre sigue activo, EventLoop detectara
        // su terminacion mediante pidfd.
    });

    if (!resultado) {

        logger->error("Error programando timeout para job {}", id);

        return false;
    }

    temporizadoresCancelacion.emplace(id, *resultado);

    return true;
}
// ==========================================
// CANCELAR JOB EN COLA
// ==========================================
bool Cliente::cancelarEnCola(JobID id) {

    queue<Job> auxiliar;

    bool encontrado = false;

    while (!trabajosEnCola.empty()) {

        Job actual = trabajosEnCola.front();

        trabajosEnCola.pop();

        if (actual.id == id) {

            encontrado = true;

            continue;
        }

        auxiliar.push(actual);
    }

    trabajosEnCola = std::move(auxiliar);

    if (!encontrado) {
        return false;
    }

    // Actualizar el estado del job en SQLite.
    sqlite3_stmt* stmt = nullptr;

    const char* sql = "UPDATE jobs SET status = ?, finished_at = ? WHERE id = ?";

    if (sqlite3_prepare_v2(dbConn, sql, -1, &stmt, nullptr) != SQLITE_OK) {

        logger->error("Error preparando actualizacion: {}", sqlite3_errmsg(dbConn));

        return true;
    }

    sqlite3_bind_int(stmt, 1, CANCELED);

    sqlite3_bind_int64(stmt, 2, Timestamp::now().as_s64());

    sqlite3_bind_int64(stmt, 3, id);

    if (sqlite3_step(stmt) != SQLITE_DONE) {

        logger->error("Error actualizando job: {}", sqlite3_errmsg(dbConn));
    }

    sqlite3_finalize(stmt);

    return true;
}
// ==========================================
// EJECUTAR JOB
// ==========================================
void Cliente::correr(Job nuevoJob) {

    pid_t child = fork();

    if (child == -1) {

        logger->error("Error al crear el proceso: {}", strerror(errno));

        return;
    }

    // Proceso hijo.
    if (child == 0) {

        // Crear un grupo de procesos independiente.
        if (setpgid(0, 0) == -1) {
            _exit(126);
        }

        string logFileNameOut = "logs/job_output/" + to_string(nuevoJob.id) + ".log";

        string logFileNameErr = "logs/job_error/" + to_string(nuevoJob.id) + ".log";

        int salida_out = open(logFileNameOut.c_str(), O_WRONLY | O_CREAT | O_APPEND, 0644);

        int salida_err = open(logFileNameErr.c_str(), O_WRONLY | O_CREAT | O_APPEND, 0644);

        if (salida_out == -1 || salida_err == -1) {

            if (salida_out != -1) {
                close(salida_out);
            }

            if (salida_err != -1) {
                close(salida_err);
            }

            _exit(1);
        }

        dup2(salida_out, STDOUT_FILENO);

        dup2(salida_err, STDERR_FILENO);

        close(salida_out);

        close(salida_err);

        execl("/bin/sh", "sh", "-c", nuevoJob.command.c_str(), nullptr);

        _exit(127);
    }

    // Establecer el grupo de procesos desde el padre.
    if (setpgid(child, child) == -1) {

        if (errno != EACCES && errno != ESRCH) {

            logger->error("Error creando grupo de procesos: {}", strerror(errno));

            kill(child, SIGKILL);

            waitpid(child, nullptr, 0);

            nuevoJob.status = FAILED;
            nuevoJob.result = -1;

            guardarFinalizacion(nuevoJob);

            return;
        }
    }

    // Proceso padre: abrir pidfd.
    int pidfd = abrirPidfd(child);

    if (pidfd == -1) {

        logger->error("Error abriendo pidfd para PID {}: {}", child, strerror(errno));

        kill(child, SIGKILL);

        waitpid(child, nullptr, 0);

        return;
    }

    // Registrar pidfd en EventLoop.
    auto eventoPidfd = loop.add_fd_event(pidfd, EPOLLIN, [this, pidfd](FDEventFlags eventos) {
        if (eventos & (EPOLLIN | EPOLLHUP | EPOLLERR)) {

            procesarTerminacionPidfd(pidfd);
        }
    });

    if (!eventoPidfd) {

        logger->error("Error registrando PIDFD en EventLoop: {}", strerror(errno));

        kill(child, SIGKILL);

        waitpid(child, nullptr, 0);

        close(pidfd);

        return;
    }

    // Guardar identificador del evento.
    handlesEventos[pidfd] = *eventoPidfd;

    // Registrar el lanzamiento en SQLite.
    nuevoJob.status = LAUNCHED;

    guardarLanzamiento(nuevoJob.id);

    // Registrar el proceso.
    RuningJobs.push_back(nuevoJob);

    mapaIdPid[nuevoJob.id] = child;

    mapaIdPidfd[nuevoJob.id] = pidfd;

    mapaFdJob[pidfd] = nuevoJob.id;

    logger->info("Job creado. ID: {} | PID: {} | PIDFD: {} | Jobs activos: {}/{}", nuevoJob.id,
                 child, pidfd, RuningJobs.size(), MAX_JOBS);
}
// ==========================================
// PROCESAR TERMINACION DE JOB
// ==========================================
void Cliente::procesarTerminacionPidfd(int pidfd) {

    auto fdIt = mapaFdJob.find(pidfd);

    if (fdIt == mapaFdJob.end()) {
        return;
    }

    JobID id = fdIt->second;

    auto timeoutIt = temporizadoresCancelacion.find(id);

    // Si existe una cancelacion pendiente, conservar el
    // proceso principal sin recolectarlo hasta el timeout.
    if (timeoutIt != temporizadoresCancelacion.end()) {

        auto handleIt = handlesEventos.find(pidfd);

        if (handleIt != handlesEventos.end()) {

            auto resultado = loop.remove_fd_event(handleIt->second);

            if (!resultado) {
                logger->error("Error retirando evento del job {}", id);
                return;
            }

            handlesEventos.erase(handleIt);
        }

        logger->info("Job {}: proceso principal terminado, esperando timeout.", id);

        return;
    }

    finalizarJob(pidfd);
}
void Cliente::finalizarJob(int pidfd) {

    auto fdIt = mapaFdJob.find(pidfd);

    if (fdIt == mapaFdJob.end()) {
        return;
    }

    JobID id = fdIt->second;

    auto jobIt = find_if(RuningJobs.begin(), RuningJobs.end(),
                         [id](const Job& job) { return job.id == id; });

    if (jobIt == RuningJobs.end()) {
        return;
    }

    // Recuperar el estado del proceso mediante pidfd.
    siginfo_t info{};

    if (waitid(static_cast<idtype_t>(P_PIDFD), static_cast<id_t>(pidfd), &info,
               WEXITED | WNOHANG) == -1) {

        if (errno == EINTR) {
            return;
        }

        logger->error("Error en waitid para job {}: {}", id, strerror(errno));

        // Recuperación excepcional.
        auto pidIt = mapaIdPid.find(id);

        if (pidIt != mapaIdPid.end()) {

            waitpid(pidIt->second, nullptr, 0);
        }

        jobIt->status = FAILED;

        jobIt->result = -1;

    } else if (info.si_pid == 0) {

        // Todavía no está listo para recolectarse.
        return;

    } else {

        pid_t pid = info.si_pid;

        logger->info("[JOB TERMINADO] ID: {} | PID: {} | Comando: {}", id, pid, jobIt->command);

        if (info.si_code == CLD_EXITED) {

            int codigo = info.si_status;

            logger->info("Job {} terminado con codigo {}", id, codigo);

            jobIt->result = codigo;

            jobIt->status = (codigo == 0) ? SUCCEDED : FAILED;

        } else if (info.si_code == CLD_KILLED || info.si_code == CLD_DUMPED) {

            int senal = info.si_status;

            logger->info("Job {} terminado por senal {}", id, senal);

            jobIt->result = -senal;

            jobIt->status = (jobIt->status == CANCELING) ? CANCELED : FAILED;

        } else {

            jobIt->status = FAILED;

            jobIt->result = -1;
        }
    }

    Job terminado = *jobIt;
    // Guardar estado final, tiempo y resultado en SQLite.
    guardarFinalizacion(terminado);

    // Retirar descriptor del EventLoop.
    auto handleIt = handlesEventos.find(pidfd);

    if (handleIt != handlesEventos.end()) {

        auto resultado = loop.remove_fd_event(handleIt->second);

        if (!resultado) {

            logger->error("Error eliminando evento del EventLoop");
        }

        handlesEventos.erase(handleIt);
    }

    // Cerrar pidfd.
    close(pidfd);

    mapaFdJob.erase(pidfd);

    mapaIdPidfd.erase(id);

    mapaIdPid.erase(id);

    // Eliminar timeout si el proceso terminó antes.
    auto timeoutIt = temporizadoresCancelacion.find(id);

    if (timeoutIt != temporizadoresCancelacion.end()) {

        auto resultado = loop.remove_deadline_event(timeoutIt->second);

        if (!resultado) {

            logger->error("Error eliminando deadline del job {}", id);
        }

        temporizadoresCancelacion.erase(timeoutIt);
    }

    // Eliminar el job terminado.
    RuningJobs.erase(jobIt);

    logger->info("Job {} finalizado. Activos: {}/{}", terminado.id, RuningJobs.size(), MAX_JOBS);

    // Iniciar siguiente trabajo de la cola.
    if (!trabajosEnCola.empty()) {

        Job siguiente = trabajosEnCola.front();

        trabajosEnCola.pop();

        siguiente.status = LAUNCHED;

        correr(siguiente);
    }
}
// ==========================================
// MOSTRAR MENSAJE EN TERMINAL
// ==========================================
void Cliente::mostrarMensajeRed(const string& mensaje) {

    if (procesandoComandoTerminal) {

        // Eliminar el prompt vacío.
        cout << "\r\033[2K";

        cout << mensaje << '\n' << flush;

        rl_on_new_line();

        rl_redisplay();

    } else {

        // Conservar lo que el usuario está escribiendo.
        rl_crlf();

        cout << mensaje << '\n' << flush;

        rl_on_new_line();

        rl_redisplay();
    }
}
// ==========================================
// CREAR SERVIDOR TCP
// ==========================================
int Cliente::crearServidor(int puerto) {

    int servidor = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);

    if (servidor == -1) {

        logger->error("Error creando socket");

        return -1;
    }

    int opt = 1;

    if (setsockopt(servidor, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) == -1) {

        logger->error("setsockopt");

        close(servidor);

        return -1;
    }

    sockaddr_in direccion{};

    direccion.sin_family = AF_INET;
    direccion.sin_addr.s_addr = INADDR_ANY;
    direccion.sin_port = htons(puerto);

    if (bind(servidor, reinterpret_cast<sockaddr*>(&direccion), sizeof(direccion)) == -1) {

        logger->error("Error en bind");

        close(servidor);

        return -1;
    }

    if (listen(servidor, SOMAXCONN) == -1) {

        logger->error("Error en listen");

        close(servidor);

        return -1;
    }

    return servidor;
}
// ==========================================
// PROCESAR EVENTOS DEL CLIENTE TCP
// ==========================================
void Cliente::procesarEventoCliente(int fd, FDEventFlags eventos) {

    auto clienteIt = clientes.find(fd);

    if (clienteIt == clientes.end()) {
        return;
    }

    bool desconectar = false;

    // Detectar errores o cierre de conexión.
    if (eventos & (EPOLLERR | EPOLLHUP)) {

        desconectar = true;
    }

    // ==========================================
    // RECEPCION DE DATOS
    // ==========================================
    if (!desconectar && !clienteIt->second.cerrarDespuesDeEnviar &&
        (eventos & (EPOLLIN | EPOLLRDHUP))) {

        char bufferRed[1024];

        while (true) {

            ssize_t bytes = recv(fd, bufferRed, sizeof(bufferRed), 0);

            if (bytes > 0) {

                clienteIt->second.entrada.append(bufferRed, bytes);

                if (clienteIt->second.entrada.size() > 8192) {

                    desconectar = true;

                    break;
                }

                continue;
            }

            if (bytes == 0) {

                clienteIt->second.cerrarDespuesDeEnviar = true;

                break;
            }

            if (errno == EINTR) {
                continue;
            }

            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                break;
            }

            desconectar = true;

            break;
        }
    }

    // ==========================================
    // PROCESAR COMANDOS COMPLETOS
    // ==========================================
    if (!desconectar) {

        auto& entrada = clienteIt->second.entrada;

        size_t posicion;

        while ((posicion = entrada.find('\n')) != string::npos) {

            string comando = entrada.substr(0, posicion);

            entrada.erase(0, posicion + 1);

            if (!comando.empty() && comando.back() == '\r') {

                comando.pop_back();
            }

            if (comando.empty()) {
                continue;
            }
            // ==========================================
            // VALIDAR VERSION DEL PROTOCOLO
            // ==========================================
            if (!clienteIt->second.protocoloValidado) {

                if (Protocolo::validar(comando)) {

                    clienteIt->second.protocoloValidado = true;

                    clienteIt->second.salida += Protocolo::respuestaCorrecta();

                    clienteIt->second.salida += "JUAN-RED> ";

                    logger->info("Protocolo validado para cliente {}", fd);

                } else {

                    clienteIt->second.salida += Protocolo::respuestaError();

                    clienteIt->second.cerrarDespuesDeEnviar = true;

                    clienteIt->second.entrada.clear();

                    logger->info("Protocolo incompatible para cliente {}", fd);

                    break;
                }

                continue;
            }

            sockaddr_in direccion{};

            socklen_t longitud = sizeof(direccion);

            if (getpeername(fd, reinterpret_cast<sockaddr*>(&direccion), &longitud) == 0) {

                char ip[INET_ADDRSTRLEN]{};

                inet_ntop(AF_INET, &direccion.sin_addr, ip, sizeof(ip));

                logger->info("Se recibio comando '{}' desde IP {}", comando, ip);
            }

            // Procesar el comando mediante la clase.
            string respuesta;

            if (esComandoLog(comando)) {

                respuesta = "Comando disponible solo en terminal local.";

            } else {

                respuesta = procesarComando(comando);
            }

            clienteIt->second.salida += respuesta;

            if (comando == "salir" || comando == "exit") {

                clienteIt->second.cerrarDespuesDeEnviar = true;

                clienteIt->second.entrada.clear();

                break;
            } else {

                clienteIt->second.salida += "\nJUAN-RED> ";
            }
        }
    }

    // ==========================================
    // ENVIO DE RESPUESTAS
    // ==========================================
    if (!desconectar && (eventos & EPOLLOUT)) {

        auto& salida = clienteIt->second.salida;

        while (!salida.empty()) {

            ssize_t enviados = send(fd, salida.data(), salida.size(), MSG_NOSIGNAL);

            if (enviados > 0) {

                salida.erase(0, static_cast<size_t>(enviados));

                continue;
            }

            if (enviados == -1 && errno == EINTR) {
                continue;
            }

            if (enviados == -1 && (errno == EAGAIN || errno == EWOULDBLOCK)) {

                break;
            }

            desconectar = true;

            break;
        }
    }

    // ==========================================
    // CERRAR CLIENTE
    // ==========================================
    if (desconectar ||
        (clienteIt->second.cerrarDespuesDeEnviar && clienteIt->second.salida.empty())) {

        auto handleIt = handlesEventos.find(fd);

        if (handleIt != handlesEventos.end()) {

            auto resultado = loop.remove_fd_event(handleIt->second);

            if (!resultado) {

                logger->error("Error retirando cliente {} del EventLoop", fd);
            }

            handlesEventos.erase(handleIt);
        }

        close(fd);

        clientes.erase(clienteIt);

        logger->info("Cliente desconectado. FD: {}", fd);

        return;
    }

    // ==========================================
    // ACTUALIZAR INTERES DE EVENTOS
    // ==========================================
    FDEventFlags nuevosEventos = 0;

    if (!clienteIt->second.cerrarDespuesDeEnviar) {

        nuevosEventos |= EPOLLIN | EPOLLRDHUP;
    }

    if (!clienteIt->second.salida.empty()) {

        nuevosEventos |= EPOLLOUT;
    }

    auto handleIt = handlesEventos.find(fd);

    if (handleIt != handlesEventos.end()) {

        auto resultado = loop.modify_fd_event(handleIt->second, nuevosEventos);

        if (!resultado) {

            logger->error("Error actualizando eventos del cliente {}", fd);

            auto resultadoEliminar = loop.remove_fd_event(handleIt->second);

            if (!resultadoEliminar) {

                logger->error("Error eliminando evento del EventLoop");
            }

            handlesEventos.erase(handleIt);

            close(fd);

            clientes.erase(clienteIt);
        }
    }
}
// ==========================================
// ACEPTAR CLIENTES TCP
// ==========================================
void Cliente::aceptarClientes(int servidor) {

    while (true) {

        sockaddr_in direccionCliente{};

        socklen_t longitud = sizeof(direccionCliente);

        int cliente = accept4(servidor, reinterpret_cast<sockaddr*>(&direccionCliente), &longitud,
                              SOCK_NONBLOCK | SOCK_CLOEXEC);

        if (cliente == -1) {

            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                break;
            }

            if (errno == EINTR) {
                continue;
            }

            logger->error("Error aceptando cliente: {}", strerror(errno));

            break;
        }

        // Obtener IP del cliente.
        char ipCliente[INET_ADDRSTRLEN]{};

        if (inet_ntop(AF_INET, &direccionCliente.sin_addr, ipCliente, sizeof(ipCliente)) ==
            nullptr) {

            close(cliente);
            continue;
        }

        // Validar si pertenece a la LAN autorizada.
        if (!ipAutorizada(ipCliente, "192.168.1.0", "255.255.255.0")) {

            logger->info("Conexion rechazada desde IP {}", ipCliente);

            close(cliente);
            continue;
        }

        // Registrar cliente autorizado.
        clientes.emplace(cliente, ClienteTCP{});

        // Registrar cliente en EventLoop.
        auto eventoCliente = loop.add_fd_event(
            cliente, EPOLLIN | EPOLLRDHUP | EPOLLOUT,
            [this, cliente](FDEventFlags eventos) { procesarEventoCliente(cliente, eventos); });

        if (!eventoCliente) {

            logger->error("Error registrando cliente {} en EventLoop", cliente);

            close(cliente);

            clientes.erase(cliente);

            continue;
        }

        handlesEventos[cliente] = *eventoCliente;

        // Mensaje de bienvenida.
        // Enviar version del protocolo.
        clientes[cliente].salida = Protocolo::bienvenida();

        // Registrar conexion solamente en el log.
        logger->info("Cliente autorizado conectado desde IP {}", ipCliente);
    }
}
// ==========================================
// CERRAR TODOS LOS CLIENTES TCP
// ==========================================
void Cliente::cerrarClientes() {

    for (auto& [fd, cliente] : clientes) {

        auto it = handlesEventos.find(fd);

        if (it != handlesEventos.end()) {

            auto resultado = loop.remove_fd_event(it->second);

            if (!resultado) {

                logger->error("Error retirando cliente {}", fd);
            }

            handlesEventos.erase(it);
        }

        close(fd);
    }

    clientes.clear();
}
// ==========================================
// INSTANCIA PARA READLINE
// ==========================================
Cliente*& Cliente::instanciaReadline() {

    static Cliente* instancia = nullptr;

    return instancia;
}
// ==========================================
// CALLBACK READLINE
// ==========================================
void Cliente::callbackReadline(char* linea) {

    auto* instancia = instanciaReadline();

    if (instancia != nullptr) {

        instancia->recibirLinea(linea);

    } else {

        free(linea);
    }
}
// ==========================================
// RECIBIR LINEA DE LA TERMINAL
// ==========================================
void Cliente::recibirLinea(char* linea) {

    if (linea == nullptr) {

        finEntradaTerminal = true;

        return;
    }

    string comando(linea);

    if (!comando.empty()) {

        add_history(linea);

        comandosTerminal.push(std::move(comando));
    }

    free(linea);
}
// ==========================================
// PROCESAR EVENTOS DE LA TERMINAL
// ==========================================
void Cliente::procesarTerminal(FDEventFlags eventos) {

    if (eventos & EPOLLIN) {

        rl_callback_read_char();
    }

    while (!comandosTerminal.empty()) {

        string linea = std::move(comandosTerminal.front());

        comandosTerminal.pop();

        // Registrar comando recibido desde la terminal principal.
        logger->info("Se recibio comando '{}' desde terminal local", linea);

        procesandoComandoTerminal = true;

        // Salir desde la terminal principal.
        if (linea == "salir" || linea == "exit") {

            if (!RuningJobs.empty() || !trabajosEnCola.empty()) {

                mostrarMensajeRed("No puedes salir mientras existan "
                                  "jobs activos o en cola.");

            } else {

                ejecutando = false;
            }

            procesandoComandoTerminal = false;

            if (!ejecutando) {
                return;
            }

            continue;
        }

        // Procesar cualquier otro comando.
        string respuesta = procesarComando(linea);

        if (!respuesta.empty()) {

            mostrarMensajeRed(respuesta);
        }

        procesandoComandoTerminal = false;
    }

    if (finEntradaTerminal || (eventos & (EPOLLHUP | EPOLLERR))) {

        ejecutando = false;
    }
}
// ==========================================
// EJECUTAR JUAN
// ==========================================
int Cliente::ejecutar(int puerto) {

    ejecutando = true;

    finEntradaTerminal = false;

    procesandoComandoTerminal = false;

    // Comprobar que Readline no este siendo utilizado.
    if (instanciaReadline() != nullptr) {

        logger->error("Readline ya esta en uso");

        return 1;
    }

    // ==========================================
    // CREAR SERVIDOR TCP
    // ==========================================
    int servidor = crearServidor(puerto);

    if (servidor == -1) {

        return 1;
    }

    // Registrar servidor en EventLoop.
    auto eventoServidor =
        loop.add_fd_event(servidor, EPOLLIN, [this, servidor](FDEventFlags eventos) {
            if (eventos & EPOLLIN) {

                aceptarClientes(servidor);
            }

            if (eventos & (EPOLLERR | EPOLLHUP)) {

                logger->error("Error en servidor TCP");

                ejecutando = false;
            }
        });

    if (!eventoServidor) {

        logger->error("Error registrando servidor en EventLoop");

        close(servidor);

        return 1;
    }

    logger->info("Servidor TCP escuchando en puerto {}", puerto);

    // ==========================================
    // CONFIGURAR READLINE
    // ==========================================
    instanciaReadline() = this;

    rl_callback_handler_install("JUAN> ", &Cliente::callbackReadline);

    // Registrar entrada de la terminal.
    auto eventoTerminal = loop.add_fd_event(
        STDIN_FILENO, EPOLLIN, [this](FDEventFlags eventos) { procesarTerminal(eventos); });

    if (!eventoTerminal) {

        logger->error("Error registrando terminal en EventLoop");

        rl_callback_handler_remove();

        instanciaReadline() = nullptr;

        auto resultado = loop.remove_fd_event(*eventoServidor);

        if (!resultado) {

            logger->error("Error eliminando evento del servidor");
        }

        close(servidor);

        return 1;
    }

    // ==========================================
    // EVENT LOOP PRINCIPAL
    // ==========================================
    int codigoSalida = 0;

    while (ejecutando) {

        auto resultado = loop.run_once();

        if (!resultado) {

            logger->error("Error ejecutando EventLoop");

            codigoSalida = 1;

            break;
        }
    }

    // ==========================================
    // LIMPIEZA DE READLINE
    // ==========================================
    rl_callback_handler_remove();

    instanciaReadline() = nullptr;

    // ==========================================
    // ELIMINAR EVENTO DE TERMINAL
    // ==========================================
    auto resultadoTerminal = loop.remove_fd_event(*eventoTerminal);

    if (!resultadoTerminal) {

        logger->error("Error eliminando evento de terminal");
    }

    // ==========================================
    // ELIMINAR EVENTO DEL SERVIDOR
    // ==========================================
    auto resultadoServidor = loop.remove_fd_event(*eventoServidor);

    if (!resultadoServidor) {

        logger->error("Error eliminando evento del servidor");
    }

    // Cerrar conexiones TCP.
    cerrarClientes();

    close(servidor);

    // ==========================================
    // ELIMINAR TEMPORIZADORES PENDIENTES
    // ==========================================
    for (const auto& [id, handle] : temporizadoresCancelacion) {

        auto resultado = loop.remove_deadline_event(handle);

        if (!resultado) {

            logger->error("Error eliminando deadline del job {}", id);
        }
    }

    temporizadoresCancelacion.clear();

    // ==========================================
    // ELIMINAR EVENTOS PIDFD PENDIENTES
    // ==========================================
    for (const auto& [id, pidfd] : mapaIdPidfd) {

        auto it = handlesEventos.find(pidfd);

        if (it != handlesEventos.end()) {

            auto resultado = loop.remove_fd_event(it->second);

            if (!resultado) {

                logger->error("Error eliminando evento del job {}", id);
            }

            handlesEventos.erase(it);
        }

        close(pidfd);
    }

    mapaIdPidfd.clear();

    mapaIdPid.clear();

    mapaFdJob.clear();

    logger->info("JUAN finalizado");

    return codigoSalida;
}
void Cliente::guardarLanzamiento(JobID id) {

    sqlite3_stmt* stmt = nullptr;

    const char* sql = "UPDATE jobs SET status = ?, launched_at = ? "
                      "WHERE id = ?";

    if (sqlite3_prepare_v2(dbConn, sql, -1, &stmt, nullptr) != SQLITE_OK) {

        logger->error("Error preparando lanzamiento: {}", sqlite3_errmsg(dbConn));

        return;
    }

    sqlite3_bind_int(stmt, 1, LAUNCHED);

    sqlite3_bind_int64(stmt, 2, Timestamp::now().as_s64());

    sqlite3_bind_int64(stmt, 3, id);

    if (sqlite3_step(stmt) != SQLITE_DONE) {

        logger->error("Error guardando lanzamiento: {}", sqlite3_errmsg(dbConn));
    }

    sqlite3_finalize(stmt);
}
void Cliente::guardarFinalizacion(const Job& job) {

    sqlite3_stmt* stmt = nullptr;

    const char* sql = "UPDATE jobs SET status = ?, finished_at = ?, result = ? "
                      "WHERE id = ?";

    if (sqlite3_prepare_v2(dbConn, sql, -1, &stmt, nullptr) != SQLITE_OK) {

        logger->error("Error preparando finalizacion: {}", sqlite3_errmsg(dbConn));

        return;
    }

    sqlite3_bind_int(stmt, 1, job.status);

    sqlite3_bind_int64(stmt, 2, Timestamp::now().as_s64());

    if (job.result.has_value()) {
        sqlite3_bind_int(stmt, 3, *job.result);
    } else {
        sqlite3_bind_null(stmt, 3);
    }

    sqlite3_bind_int64(stmt, 4, job.id);

    if (sqlite3_step(stmt) != SQLITE_DONE) {

        logger->error("Error guardando finalizacion: {}", sqlite3_errmsg(dbConn));
    }

    sqlite3_finalize(stmt);
}
std::string Cliente::statusJob(JobID id) {

    auto jobIt = std::find_if(RuningJobs.begin(), RuningJobs.end(),
                              [id](const Job& job) { return job.id == id; });

    if (jobIt == RuningJobs.end()) {
        return "No existe un job en ejecucion con ese ID.\n";
    }

    auto pidIt = mapaIdPid.find(id);

    if (pidIt == mapaIdPid.end()) {
        return "No se encontro el PID del job.\n";
    }

    pid_t pid = pidIt->second;

    std::string respuesta;

    respuesta += "Estado del job:\n\n";
    respuesta += "ID: " + std::to_string(id) + "\n";
    respuesta += "PID: " + std::to_string(pid) + "\n";
    respuesta += "PGID: " + std::to_string(pid) + "\n";
    respuesta += "Comando: " + jobIt->command + "\n";

    if (jobIt->status == CANCELING) {
        respuesta += "Estado: cancelando\n";
    } else {
        respuesta += "Estado: en ejecucion\n";
    }

    respuesta += view_group(pid);

    return respuesta;
}