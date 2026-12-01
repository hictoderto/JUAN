# JUAN — Job Utility And Network-runner

>  **Proyecto en proceso de desarrollo**

JUAN (**Job Utility And Network-runner**) es un proyecto desarrollado para la materia **Programación de Sistemas Avanzados 2026B**.

El proyecto tiene como objetivo desarrollar un sistema para **recibir, administrar, ejecutar y monitorear trabajos**, permitiendo su operación local y mediante una red privada.

Actualmente, JUAN se encuentra en una **etapa de desarrollo activo**. Ya cuenta con una implementación funcional para la ejecución y administración de trabajos locales y remotos, mientras que otras funcionalidades, pruebas, documentación y componentes del sistema continúan en desarrollo.

---

## Integrantes

* **Adrián Arturo García López**
* **Nicolás Tadeo Cáceres Pánuco**
* **Lara Romero Ramiro**

---

## Estado del proyecto

**Estado:** En desarrollo

Actualmente JUAN cuenta con una implementación funcional que permite:

* Crear y ejecutar trabajos como procesos independientes.
* Asignar un identificador único a cada trabajo.
* Asociar el identificador del trabajo con el PID del proceso Linux.
* Consultar los trabajos actualmente en ejecución.
* Consultar el estado general del sistema.
* Cancelar trabajos mediante su identificador.
* Detectar automáticamente cuando un proceso termina.
* Obtener el código de salida de un proceso.
* Diferenciar entre trabajos completados correctamente, fallidos y cancelados.
* Mantener información básica de los trabajos mediante SQLite.
* Mantener el servicio activo después de recibir comandos inválidos.

* Administrar una cola de hasta 5 trabajos y ejecutar hasta 5 simultáneamente.
* Atender clientes TCP mediante un protocolo versionado y restricciones de red.
* Monitorear CPU, memoria y grupos de procesos.
* Separar las salidas estándar y de error por trabajo.

La implementación continúa en desarrollo; quedan pendientes mejoras de configuración, recuperación y verificación.

---

# Requisitos

Para compilar y ejecutar la versión actual de JUAN se necesita un sistema Linux y contar con las siguientes herramientas:

* **CMake 3.15 o superior**
* **Compilador y biblioteca estándar compatibles con C++23 (`std::move_only_function`)**
* **Git**
* **Conexión a Internet durante la configuración inicial**, necesaria para obtener las dependencias del proyecto, incluyendo SQLite mediante el sistema de construcción utilizado.

### Dependencias principales

| Dependencia    | Uso                                           |
| -------------- | --------------------------------------------- |
| CMake          | Configuración y construcción del proyecto     |
| Compilador C++ | Compilación del código fuente                 |
| GNU Readline 8.3 | Consola interactiva |
| GoogleTest 1.16.0 | Pruebas unitarias |
| ncurses / tinfo | Dependencias de Readline |
| SQLite         | Persistencia de información de los trabajos   |
| POSIX/Linux    | Procesos, `fork`, `exec`, señales, epoll, pidfd y `waitid` |

> **Nota:** JUAN utiliza funcionalidades específicas de sistemas Linux/POSIX, por lo que la versión actual está destinada a ejecutarse en Linux.

---

# Instalación

## 1. Clonar el repositorio

Clona el repositorio:

```bash
git clone https://github.com/hictoderto/JUAN.git
```

Entra al directorio del proyecto:

```bash
cd JUAN
```

Para trabajar específicamente con la rama de desarrollo actual:

```bash
git checkout integracion-final
```

---

## 2. Verificar las herramientas necesarias

Comprueba que CMake esté instalado:

```bash
cmake --version
```

Comprueba que exista un compilador de C++:

```bash
g++ --version
```

También puede utilizarse otro compilador compatible con C++.

Verifica Git:

```bash
git --version
```

Si alguna de estas herramientas no está instalada, debe instalarse antes de continuar. En Debian/Ubuntu se puede utilizar `make install-deps` para instalar las dependencias del sistema. Comprueba que el compilador instalado soporte C++23 y que el kernel soporte pidfd.

---

# Compilación

La compilación se realiza utilizando CMake.

Desde la raíz del repositorio:

```bash
cmake -S . -B build
```

Posteriormente:

```bash
cmake --build build
```

Si la compilación termina correctamente, se generará el ejecutable de JUAN dentro del directorio:

```text
build/juan
```

---

# Ejecución

Para iniciar JUAN:

```bash
./build/juan
```

Al ejecutarse correctamente se mostrará algo similar a:

```text
JUAN iniciado. PID: 12345
JUAN>
```

JUAN permanecerá ejecutándose y esperará comandos desde la terminal.

---

# Uso

JUAN utiliza una interfaz interactiva basada en comandos.

Los comandos disponibles actualmente son:

| Comando            | Descripción                                                         |
| ------------------ | ------------------------------------------------------------------- |
| `ayuda`            | Muestra los comandos disponibles                                    |
| `help`             | Alias de `ayuda`                                                    |
| `status`           | Muestra el estado general de JUAN y la cantidad de trabajos activos |
| `correr <comando>` | Ejecuta un comando de Linux como un nuevo trabajo                   |
| `status <id>` | Consulta un trabajo activo y sus recursos |
| `corriendo` | Muestra los trabajos activos y su consumo de recursos |
| `cola` | Muestra los trabajos en espera |
| `jobs` | Muestra trabajos activos y en cola |
| `log [cantidad]` | Consulta el log general (solo local; por defecto 20 líneas) |
| `cancelar <id>`    | Solicita la cancelación de un trabajo mediante su ID                |
| `salir`            | Finaliza JUAN si no hay trabajos activos ni en cola; en TCP desconecta al cliente             |
| `exit`             | Alias de `salir`                                                    |

---

## Mostrar ayuda

Para consultar los comandos disponibles:

```text
JUAN> ayuda
```

Ejemplo:

```text
Comandos disponibles (resumen):
  ayuda / help
  status / status <id>
  correr <comando>
  corriendo / cola / jobs
  cancelar <id>
  log [cantidad]
  salir / exit
```

---

# Ejecutar un trabajo

Para ejecutar un comando de Linux se utiliza:

```text
correr <comando>
```

Por ejemplo:

```text
JUAN> correr sleep 30
```

JUAN crea un proceso independiente y asigna un identificador al trabajo:

```text
Job creado.
ID: 1
```

En este ejemplo:

* `1` es el **ID del Job asignado por JUAN**.
* El PID asignado por Linux se puede consultar mediante `corriendo` o `status 1`.
* `sleep 30` es el comando solicitado.

El ID del Job y el PID son identificadores diferentes.

---

# Consultar trabajos

Para consultar los trabajos actualmente activos:

```text
JUAN> jobs
```

Ejemplo:

```text
Jobs activos:

ID: 1 | PID: 15234 | Comando: sleep 30 | Estado: lanzado
ID: 2 | PID: 15235 | Comando: sleep 60 | Estado: lanzado
```

El estado se muestra mediante texto. Los estados definidos en `job.h` son los siguientes; la versión actual conserva LAUNCHED durante la ejecución y no establece RUNNING de forma efectiva.

Actualmente se utilizan los siguientes estados:

```text
QUEUED
LAUNCHED
RUNNING
SUCCEDED
REJECTED
CANCELING
CANCELED
FAILED
```

---

# Consultar el estado de JUAN

Para consultar el estado general del sistema:

```text
JUAN> status
```

Ejemplo:

```text
JUAN funcionando...
Jobs activos: 2/5
```

La implementación actual permite un máximo de:

```text
5 jobs activos y 5 trabajos en cola
```

---

# Cancelar un trabajo

Para cancelar un trabajo se utiliza su identificador:

```text
JUAN> cancelar 1
```

Si está en cola, JUAN lo retira y registra CANCELED. Si está activo, envía SIGTERM al grupo de procesos y pasa a CANCELING. Después de 5000 ms escala a SIGKILL si corresponde. El resultado final depende de cómo termine el proceso; una salida normal puede conservar SUCCEDED o FAILED.

---

# Detección de trabajos terminados

JUAN utiliza `EventLoop` basado en epoll y registra un pidfd por proceso. Cuando el descriptor indica la terminación, recupera el resultado mediante:

```cpp
waitid(P_PIDFD, pidfd, &info, WEXITED | WNOHANG);
```

Esto evita bloquear la atención de otros comandos. Un código de salida 0 indica éxito; un código distinto de 0 indica fallo. Las terminaciones por señal se registran con el valor negativo de la señal. JUAN actualiza SQLite, libera los recursos del trabajo y atiende la cola.

---

# Ejecución de comandos

Los trabajos se ejecutan mediante un proceso hijo creado utilizando:

```cpp
fork()
```

El proceso hijo ejecuta posteriormente el comando mediante:

```cpp
execl("/bin/sh", "sh", "-c", comando.c_str(), nullptr);
```

Esto permite que JUAN pueda ejecutar comandos de Linux como:

```text
correr ls
correr pwd
correr echo Hola
correr sleep 10
```

La salida estándar y la salida de error se redirigen a archivos independientes por ID:

```text
logs/job_output/<id>.log
logs/job_error/<id>.log
```

Por ejemplo:

```text
correr echo Hola
```

generará la salida correspondiente en el archivo del ID asignado:

```text
logs/job_output/<id>.log
```

---

# Conexión mediante red privada

JUAN escucha en TCP, puerto 5050, sobre todas las interfaces IPv4. El filtro fijo permite localhost y la red 192.168.1.0/24. Utilizar únicamente una red privada aislada y una cuenta sin privilegios.

```bash
nc 127.0.0.1 5050
```

El servidor envía `JUAN/1`. El cliente debe responder `HELLO JUAN/1` seguido de un salto de línea; el servidor responde `OK JUAN/1` y presenta el prompt remoto. Los comandos se envían por líneas. `log` es exclusivo de la consola local y `salir` en red solo desconecta al cliente.

---

# Base de datos

JUAN utiliza **SQLite** para almacenar información relacionada con los trabajos.

Durante la ejecución se crea el archivo:

```text
data.db
```

La tabla utilizada actualmente es:

```sql
jobs
```

y contiene información como:

* ID del trabajo.
* Comando.
* Estado.
* Marca de tiempo de entrada en cola.
* Tiempo de lanzamiento.
* Tiempo de finalización.
* Resultado.

La estructura actual es:

```text
jobs
├── id
├── command
├── status
├── queued_at
├── launched_at
├── finished_at
└── result
```

---

# Arquitectura básica

La implementación actual utiliza varios componentes de Linux y C++ para administrar los trabajos.

```text
                    JUAN
                     │
                     ▼
              ┌─────────────┐
              │   Comando   │
              │  del usuario│
              └──────┬──────┘
                     │
                     ▼
              ┌─────────────┐
              │     Job     │
              │             │
              │ JobID       │
              │ command     │
              │ status      │
              │ result      │
              └──────┬──────┘
                     │
                     ▼
                 fork()
                     │
              ┌──────┴──────┐
              │             │
              ▼             ▼
          JUAN padre     Proceso hijo
              │             │
              │             ▼
              │          exec()
              │             │
              │             ▼
              │        Comando Linux
              │
              ▼
         Cliente
              │
              │ JobID → PID / pidfd
              │
              ▼
      EventLoop / pidfd
              │
              ▼
       waitid() / SQLite
```

---

# Estructura del repositorio

La estructura definida para el proyecto es:

```text
JUAN/
│
├── README.md
│
├── src/
│   └── Código de producción
│
├── inc/
│   └── Headers del proyecto
│
├── docs/
│   ├── user-guide/
│   │   └── Guía de instalación y operación
│   │
│   ├── technical-guide/
│   │   └── Documentación técnica
│   │
│   ├── decisions/
│   │   └── Architecture Decision Records (ADR)
│   │
│   ├── ai-usage/
│   │   └── Registro del uso de herramientas de IA
│   │
│   ├── change-requests/
│   │   └── Solicitudes de cambio
│   │
│   └── incidents/
│       └── Registro de incidentes
│
├── verif/
│   ├── verification-plan/
│   │   └── Plan y matriz de trazabilidad
│   │
│   ├── test-cases/
│   │   └── Casos de prueba TC-XXX
│   │
│   ├── scripts/
│   │   └── Automatización de pruebas
│   │
│   ├── test-data/
│   │   └── Datos controlados
│   │
│   └── results/
│       └── Evidencia de ejecuciones
│
├── project-management/
│   └── Planificación, roles, minutas y acuerdos
│
└── .github/
    └── ISSUE_TEMPLATE/
        └── Plantillas de Issues
```

---

# Limitaciones actuales

La versión actual todavía se encuentra en desarrollo.

* El límite de concurrencia, la cola, el puerto y las redes autorizadas están definidos en código.
* La operación remota no cuenta con autenticación ni cifrado; no debe exponerse a Internet.
* La recuperación al reiniciar detecta trabajos inconclusos mediante advertencias, pero no reconcilia todos los estados.
* La consulta de historial de trabajos terminados todavía requiere integración con SQLite.
* El estado RUNNING no se establece de forma efectiva.
* El cierre por EOF o fallo requiere mejoras para garantizar la limpieza de grupos de procesos.
* Quedan pruebas de estrés, recuperación, instalación limpia y comunicación entre dos equipos por LAN.

Estas limitaciones serán atendidas conforme avance el proyecto.

---

# Pruebas y verificación

El proyecto cuenta con un directorio destinado a las pruebas y verificaciones:

```text
verif/
```

Las pruebas automatizadas se encuentran en:

```text
verif/scripts/
```

Para realizar una compilación y verificación del proyecto puede utilizarse el script correspondiente:

```bash
bash verif/scripts/verif_runs.sh
```

También se pueden ejecutar las pruebas unitarias con `ctest --test-dir build --output-on-failure`.

En la verificación del 30 de noviembre de 2026 (commit `7c8ce1b`), la compilación directa con GCC 14.2 fue exitosa y las 10 pruebas unitarias pasaron. De los 29 casos de verificación, 6 pasaron, 3 fallaron y 20 quedaron pendientes o parciales. La construcción limpia con CMake y la aceptación siguen pendientes.

Los resultados y evidencias de las pruebas se almacenan en:

```text
verif/results/
```

---

# Desarrollo

Para contribuir al desarrollo del proyecto se recomienda crear una rama para cada funcionalidad o cambio:

```bash
git checkout -b nombre-de-la-funcionalidad
```

Después de realizar los cambios:

```bash
git add .
git commit -m "Descripción del cambio"
git push origin nombre-de-la-funcionalidad
```

La rama de integración revisada es:

```text
integracion-final
```

---

# Tecnologías utilizadas

* **C++**
* **CMake**
* **SQLite**
* **Linux / POSIX**
* **Git / GitHub**

Entre las funcionalidades POSIX utilizadas actualmente se encuentran:

* `fork()`
* `execl()`
* `waitid()`
* `pidfd_open()`
* `epoll`
* `setpgid()`
* `socket()`
* `kill()`
* `SIGTERM`
* `read()`
* `fcntl()`
* `O_NONBLOCK`

---

# Objetivo del proyecto

JUAN busca evolucionar desde una implementación local de ejecución y administración de trabajos hacia un sistema capaz de:

1. Recibir trabajos.
2. Asignar identificadores únicos.
3. Administrar estados.
4. Ejecutar trabajos de forma independiente.
5. Consultar su estado.
6. Cancelarlos.
7. Registrar sus resultados.
8. Mantener información persistente.
9. Automatizar su verificación.
10. Permitir la operación mediante una red privada.

>  **El proyecto continúa en desarrollo. La documentación y las funcionalidades se actualizarán conforme avance la implementación.**

