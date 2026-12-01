#ifndef JUAN_CLIENTE_H
#define JUAN_CLIENTE_H

#include "event_loop.h"
#include "job.h"
#include "logger.h"
#include "types.h"

#include <chrono>
#include <map>
#include <memory>
#include <queue>
#include <sqlite3.h>
#include <string>
#include <sys/types.h>
#include <unordered_map>
#include <vector>

namespace juan {

class Cliente {
  public:
    Cliente(sqlite3* dbConn, std::shared_ptr<Logger> logger, EventLoop& loop);

    // Evitar copiar o mover el objeto.
    Cliente(const Cliente&) = delete;
    Cliente& operator=(const Cliente&) = delete;
    Cliente(Cliente&&) = delete;
    Cliente& operator=(Cliente&&) = delete;

    int ejecutar(int puerto = 5050);

    std::string procesarComando(const std::string& comando);

  private:
    using Reloj = std::chrono::steady_clock;

    // Configuración.
    static constexpr int MAX_JOBS = 5;
    static constexpr int MAX_COLA = 5;
    static constexpr int TIMEOUT_CANCELACION_MS = 5000;

    // Dependencias.
    sqlite3* dbConn;
    std::shared_ptr<Logger> logger;
    EventLoop& loop;

    // Estado de los trabajos.
    std::queue<Job> trabajosEnCola;
    std::vector<Job> RuningJobs;

    std::map<JobID, pid_t> mapaIdPid;
    std::map<JobID, int> mapaIdPidfd;
    std::unordered_map<int, JobID> mapaFdJob;

    // Eventos y temporizadores.
    std::map<JobID, DeadlineEventHandle> temporizadoresCancelacion;

    std::unordered_map<int, FDEventHandle> handlesEventos;

    // Clientes TCP.
    std::unordered_map<int, ClienteTCP> clientes;

    // Terminal.
    std::queue<std::string> comandosTerminal;

    bool finEntradaTerminal = false;
    bool procesandoComandoTerminal = false;
    bool ejecutando = true;

    // Gestión de procesos.
    int abrirPidfd(pid_t pid);

    int enviarSenalPidfd(int pidfd, int senal);

    bool programarCancelacion(JobID id);

    bool cancelarEnCola(JobID id);

    void correr(Job nuevoJob);

    void procesarTerminacionPidfd(int pidfd);
    void finalizarJob(int pidfd);
    void guardarLanzamiento(JobID id);

    void guardarFinalizacion(const Job& job);
    std::string statusJob(JobID id);

    JobID registrarJobRed(const std::string& comando, s8 estado);

    // Gestión de red.
    int crearServidor(int puerto);

    void aceptarClientes(int servidor);

    void procesarEventoCliente(int fd, FDEventFlags eventos);

    // Gestión de terminal.
    void mostrarMensajeRed(const std::string& mensaje);

    void procesarTerminal(FDEventFlags eventos);

    void recibirLinea(char* texto);

    // Adaptador para Readline.
    static Cliente*& instanciaReadline();

    static void callbackReadline(char* texto);

    // Limpieza.
    void cerrarClientes();
};

} // namespace juan

#endif