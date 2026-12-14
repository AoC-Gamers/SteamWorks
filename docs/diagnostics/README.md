# Diagnóstico

`steamworks_debug` es una máscara, desactivada por defecto:

| Bit | Categoría |
|---|---|
| 1 | Lifecycle |
| 2 | Interfaces |
| 4 | Hooks |
| 8 | Autenticación |

`steamworks_debug 12` combina hooks y autenticación; 15 selecciona todas.
Actívala solo durante la observación y vuelve a cero al terminar. El backend
escribe en el directorio de logs SourceMod con rotación limitada; revisa eventos,
capacidad disponible y generación, sin registrar tickets, claves o IDs personales.
Apagar el debug evita abrir/formatear un log; no suprime validaciones funcionales.

Con `steamworks_debug 1`, el archivo `logs/steamworks/debug.log` registra el
ciclo de vida. Para observar una reinicialización, activar la máscara antes de
cambiar el mapa. Cada fila incluye la sesión de la extensión (`session`), el
intento de inicialización (`cycle`), tiempo Unix en milisegundos (`unix_ms`) y
reloj monotónico en microsegundos (`mono_us`). Calcular duraciones dentro de la
misma sesión. El cierre corresponde al ciclo que termina. La siguiente llamada
a Steam incrementa el ciclo incluso si la traza estaba apagada.

- `shutdown_begin` y `shutdown_end` delimitan el cierre. Las marcas
  `steam_shutdown_call` y `steam_shutdown_return` rodean la llamada original.
- `steam_init_call` y `steam_init_return` delimitan el inicio de Steam.
  Un resultado positivo permite reactivar los consumidores. Cada
  `consumer_started` indica que su llamada de inicio retornó. La marca
  `runtime_start_end` indica que terminó esa secuencia.
- `steam_connected`, `steam_connect_failed` y `steam_disconnected` registran
  la llegada del callback incluso sin receptores SourcePawn. Los dos últimos
  incluyen el código de resultado. El fallo incluye también `retry`.
  `generation` describe el registro de callbacks local en ese momento.
  El SDK no identifica el intento que originó cada aviso.

Un inicio correcto puede preceder a la confirmación de conexión. La retirada
de callbacks durante el cierre puede impedir observar una desconexión.
La activación posterior a un evento no reconstruye su historial.

Distingue entrada al hook, despacho del forward, resultado agregado y callback
posterior: ninguno por sí solo acredita todos los pasos de autenticación.
Los eventos de resolución describen la interfaz obtenida, no una aceptación
universal de sus métodos. Errores de perfil o detours no se solucionan habilitando
un JSON documental.

`test-debug-log.sh` valida máscara, rotación, reactivación y fallo de I/O con
dobles. Los probes de fuentes son herramientas diagnósticas, no extensiones para
instalar. Consulta [problemas conocidos](troubleshooting.md).
