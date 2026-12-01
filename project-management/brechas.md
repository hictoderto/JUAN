# Brechas y riesgos

| Prioridad propuesta | Hallazgo | Acción | Casos |
|---|---|---|---|
| Crítica | INADDR_ANY y LAN fija | Bind privado y allowlist configurable | TC-011 |
| Crítica | EOF/error no termina hijos | Cierre y recolección de grupos | TC-009/020 |
| Alta | Reinicio solo advierte LAUNCHED | Reconciliar estados y pendientes | TC-007/022 |
| Alta | Límites y rutas fijos | Configuración externa | TC-002/013 |
| Alta | status ID solo activos | Consultar SQLite y filtros | TC-004 |
| Alta | Fallos fork/pidfd dejan fila activa | Persistir FAILED y respuesta coherente | TC-020 |
| Alta | Cancelación normal puede terminar como éxito | Definir transición terminal | TC-005/017 |
| Alta | Sin límite de salida/clientes | Backpressure | TC-016/024 |
| Alta | Comandos completos en log | Política de redacción | TC-027 |
| Media | Etiqueta SUCCEDED muestra corriedno | Corregir representación | TC-003 |
| Media | Sin consulta remota de salida | Interfaz de consulta | TC-006 |

No son Issues creados; asignar responsable, severidad y aprobación en GitHub.
