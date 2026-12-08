# Diagnóstico de enlaces de Steam

| Entrada | Proveedor | Función afectada |
| --- | --- | --- |
| `SteamInternal_GameServer_Init` | API de Steam y punto de llamada en el motor | Observación de la inicialización del servidor de juego. |
| `SteamGameServer_Shutdown` | API de Steam | Observación de cierre y retirada de consumidores. |
| `SteamInternal_CreateInterface` | API de Steam | Fábrica de interfaces cuando el proceso aún no expone el cliente Steam. |
| `LibSteamAPI` y versiones de interfaces | Keys de `steamworks.txt`, opcional | Ruta del proveedor y selección de las versiones admitidas de interfaz. |

El diagnóstico de ciclo de vida en consola distingue un perfil binario
desconocido, una biblioteca que no abre, un export ausente y una dirección o
prólogo que difiere del perfil. Cuando los exports están presentes pero el
perfil no valida sus enlaces, la extensión informa el fallo de carga. El primer
error se conserva en
`sm exts list`. Consulta el [contrato de ciclo de vida](lifecycle.md) y la
[compatibilidad](compatibility.md).

En SRCDS Linux x86 build `10097`, se comprobó la carga con los exports del
proveedor original. Una biblioteca sin los exports de ciclo de vida provocó
un mensaje por export y el rechazo de carga de la extensión.
