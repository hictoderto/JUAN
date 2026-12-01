# Guía de usuario
## Instalación e inicio
Seguir la construcción del README raíz. Iniciar desde un directorio de trabajo nuevo y escribible con `./build/juan` desde la raíz (o ruta absoluta al binario desde un directorio aislado). El puerto 5050 debe estar libre. No usar root. Se crean `data.db`, `juan_log`, `logs/job_output` y `logs/job_error` en el directorio actual.

## Operación
| Comando | Comportamiento |
|---|---|
| ayuda / help | Lista comandos |
| correr <cmd> | Valida sintaxis, registra ID y ejecuta o encola |
| status | Salud básica, clientes, recursos y ocupación |
| status <id> | Solo trabajos activos y recursos del grupo |
| corriendo | Trabajos activos |
| cola | Trabajos pendientes |
| jobs | Activos y pendientes, no historial completo |
| cancelar <id> | Retira de cola o solicita SIGTERM al grupo y escalamiento a los 5 s |
| log [cantidad] | Últimas líneas del log general; 20 por defecto, 1–1000; solo local |
| salir / exit | Local: exige cola y activos vacíos; remoto: desconecta cliente |

Ejemplo: `correr echo hola`, anotar ID devuelto; consultar `logs/job_output/<id>.log` desde otra terminal. Para stderr usar `logs/job_error/<id>.log`. No existe comando remoto de recuperación de esos archivos. Para revisar historial local, si está instalado sqlite3 CLI: `sqlite3 -readonly data.db 'SELECT * FROM jobs;'`.

## Red privada
En una red de laboratorio autorizada, conectar con `nc 127.0.0.1 5050` (netcat es herramienta externa). Esperar `JUAN/1`, escribir `HELLO JUAN/1` y esperar `OK JUAN/1` y prompt `JUAN-RED> `. Después enviar comandos por línea. Desde otro equipo usar la IP privada del servidor solo si el cliente pertenece a la subred fija autorizada. No abrir puertos públicos. El saludo no autentica usuarios.

## Diagnóstico
Puerto ocupado: comprobar `ss -ltn` y detener la instancia propia anterior. Error de protocolo: usar versión 1. Cola llena: esperar finalización o cancelar un pendiente. ID inválido: comprobar `corriendo` y `cola`. Si falla la compilación, revisar soporte real de C++23. No cerrar por Ctrl+D con trabajos activos; la limpieza de hijos no está garantizada. Tras un reinicio consultar la base y log; los trabajos interrumpidos no se reconcilian automáticamente.
