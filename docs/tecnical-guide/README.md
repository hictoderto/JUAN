# Guía técnica
Base: `7c8ce1b8901b7b240f78c86e3ec1e50d6b0bbd8e`. Inspección estática, no ejecución.

## Arquitectura y flujo
```mermaid
flowchart TD
 T[Readline local] --> C[Cliente]
 N[Socket TCP] --> C
 E[EventLoop / epoll] --> T
 E --> N
 C --> Q[Cola FIFO y activos]
 C --> D[(SQLite)]
 C --> P[fork / shell / grupo de procesos]
 P --> O[stdout y stderr separados]
 P --> F[pidfd]
 F --> E
 C --> L[Logger]
```
`main.cpp` inicializa logger, directorios, DB, sesión y EventLoop; `Cliente` encapsula estado, mapas, callbacks, cola y conexiones. Un bucle multiplexa terminal, sockets, pidfd y plazos; los hijos ejecutan en paralelo. No hay un hilo por cliente. El parser valida sintaxis pero se ejecuta la cadena original mediante `/bin/sh -c`; no es un sandbox. IPC mediante TCP, señales y notificación por descriptores. `resource_usage` proporciona métricas de recursos; `consulta_log` lee el log local. `database`, `juan_session`, `result`, `timestamp` y `logger` soportan infraestructura.

## Estados y persistencia
| Estado | Valor | Uso observado |
|---|---:|---|
| QUEUED | 0 | Pendiente |
| LAUNCHED | 1 | Activo registrado |
| RUNNING | 2 | Declarado; no se observa transición efectiva |
| SUCCEDED | 3 | Éxito (ortografía interna) |
| REJECTED | -1 | Declarado; saturación devuelve error sin insertar |
| CANCELING | -2 | Cancelación en memoria |
| CANCELED | -3 | Cancelado |
| FAILED | -4 | Error |

Inserción con ID SQLite y `queued_at`; lanzamiento con `launched_at`; finalización con `finished_at` y `result` (0 éxito, no cero error, negativo señal). Tabla STRICT `jobs(id INTEGER PRIMARY KEY, command TEXT NOT NULL, status INTEGER NOT NULL, queued_at INTEGER, launched_at INTEGER, finished_at INTEGER, result INTEGER)`. Cancelación en cola actualiza estado y tiempo. El arranque solo advierte sobre LAUNCHED; no reencola ni marca terminal. No hay política de retención automática. Riesgo de divergencia memoria/DB si falla escritura. No hay migración explícita de esquemas antiguos.

## Señales y recursos
`fork`, `setpgid`, `dup2`, `execl`; `pidfd_open` y `waitid(P_PIDFD, WEXITED|WNOHANG)` supervisan al líder. Cancelación usa `kill(-pgid,SIGTERM)` y deadline de 5000 ms para SIGKILL al grupo. Si el líder termina durante cancelación se difiere recolección hasta el plazo. Una salida normal del líder durante cancelación puede clasificarse como éxito/error en vez de CANCELED. En finalización se retiran eventos, se cierra pidfd, se borran mapas y se inicia siguiente pendiente. Fallos de fork/pidfd/registro pueden dejar fila LAUNCHED. EOF/error de servicio cierra descriptores sin garantizar terminación/recolección de hijos.

## Protocolo
TCP IPv4 no bloqueante, puerto 5050. Saludo `JUAN/1\n`; cliente `HELLO JUAN/1\n`; respuesta `OK JUAN/1\n` y prompt. Versión incompatible: `ERROR UNSUPPORTED_PROTOCOL\n` y cierre. Comandos delimitados por LF, acepta CRLF, ignora líneas vacías. Buffer de entrada máximo 8192 bytes acumulados; lecturas de 1024 bytes; envíos parciales conservan sufijo, `MSG_NOSIGNAL`, manejo EINTR/EAGAIN. Respuestas textuales multilínea con prompt, sin longitud ni ID de solicitud. No hay deduplicación ni límite explícito de salida/clientes. Línea incompleta al desconectar no se procesa; una línea completa puede ejecutarse aunque se pierda la respuesta. `log` restringido a local. `salir` remoto solo cierra conexión.

## Configuración y amenazas
| Parámetro | Actual | Ubicación |
|---|---|---|
| Activos | 5 | inc/cliente.h |
| Cola | 5 | inc/cliente.h |
| Cancelación | 5000 ms | inc/cliente.h |
| Puerto | 5050 | src/main.cpp |
| Bind | INADDR_ANY | src/cliente.cpp |
| LAN | 192.168.1.0/24 + 127.0.0.1 | src/cliente.cpp, src/seguridad_red.cpp |
| Datos | directorio actual | src/main.cpp |

Sin configuración externa. El filtro IP no sustituye autenticación; todo cliente permitido ejecuta comandos con permisos del servicio. Amenazas: acceso indebido, fuga de comandos en logs, agotamiento de sockets/memoria, procesos que escapan de grupo, caída durante persistencia. Mitigaciones propuestas: bind privado configurable, firewall, usuario dedicado, límites de clientes/salida, política de logs y recuperación, pruebas de cierre. No exponer públicamente.

## Construcción
C++23, CMake declarado >=3.15 (compatibilidad efectiva por comprobar), Readline 8.3, SQLite amalgamation 3530400, GoogleTest 1.16.0, ncurses; advertencias -Wall -Wextra -pedantic. CMake descarga dependencias. Diez tests definidos para Job y parser. No se verificó compilación ni ausencia de warnings.

Fuentes: [main](https://github.com/hictoderto/JUAN/blob/7c8ce1b8901b7b240f78c86e3ec1e50d6b0bbd8e/src/main.cpp), [Cliente](https://github.com/hictoderto/JUAN/blob/7c8ce1b8901b7b240f78c86e3ec1e50d6b0bbd8e/src/cliente.cpp), [EventLoop](https://github.com/hictoderto/JUAN/blob/7c8ce1b8901b7b240f78c86e3ec1e50d6b0bbd8e/src/event_loop.cpp), [Job](https://github.com/hictoderto/JUAN/blob/7c8ce1b8901b7b240f78c86e3ec1e50d6b0bbd8e/inc/job.h), [protocolo](https://github.com/hictoderto/JUAN/blob/7c8ce1b8901b7b240f78c86e3ec1e50d6b0bbd8e/src/protocolo.cpp), [CMake](https://github.com/hictoderto/JUAN/blob/7c8ce1b8901b7b240f78c86e3ec1e50d6b0bbd8e/CMakeLists.txt).
