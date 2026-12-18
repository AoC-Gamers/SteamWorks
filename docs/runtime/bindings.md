# Diagnóstico de enlaces de Steam

| Entrada | Proveedor | Función afectada |
| --- | --- | --- |
| `SteamInternal_GameServer_Init` | API de Steam y punto de llamada en el motor | Observación de la inicialización del servidor de juego. |
| `SteamGameServer_Shutdown` | API de Steam | Observación de cierre y retirada de consumidores. |
| `SteamInternal_CreateInterface` | API de Steam | Fábrica de interfaces cuando el proceso aún no expone el cliente Steam. |
| `LibSteamAPI` y versiones de interfaces | Keys de `steamworks.txt`, opcional | Ruta del proveedor y selección de las versiones admitidas de interfaz. |

## Verificación en Linux x86

SteamWorks exige una sola instancia de `engine_srv.so` y otra de
`libsteam_api.so`. Los identificadores GNU de compilación sirven para reconocer
las versiones de referencia en el registro. Una pareja desconocida o sin
identificadores puede cargar y genera un aviso en la consola cuando los
enlaces han superado las comprobaciones.

1. SourceMod abre el proveedor y resuelve los dos exports. El cargador de Linux
   debe atribuir cada dirección al inicio del símbolo esperado en ese proveedor.
   Ambas direcciones deben estar en segmentos legibles y ejecutables.
2. Para el inicio, SteamWorks consulta las reubicaciones dinámicas `DT_REL`
   del motor. Requiere una única llamada directa `R_386_PC32` con el contexto
   esperado y el destino exacto de `SteamInternal_GameServer_Init`. La entrada
   compartida permanece bajo el control de sus consumidores, incluido SourceTV-Support.
3. Para el cierre, SteamWorks comprueba el prólogo de `SteamGameServer_Shutdown`
   que admite el mecanismo de retirada. El desplazamiento dentro de la biblioteca
   puede cambiar. Un prólogo incompatible impide la carga.
4. Si falla la preparación o activación, SteamWorks revierte la instalación.
   El diagnóstico de consola identifica la etapa o el export afectado.
   `sm exts list` conserva el primer error.

Tras actualizar Valve, comprueba la inicialización, la reconexión a Steam y el
cierre en un servidor de pruebas. Las comprobaciones de enlaces no garantizan
que una versión nueva conserve el comportamiento de las interfaces.
Consulta el [contrato de ciclo de vida](lifecycle.md) y la
[compatibilidad](compatibility.md).

En SRCDS Linux x86 build `10097`, se comprobó la carga con los exports del
proveedor original. Una biblioteca sin los exports de ciclo de vida provocó
un mensaje por export y el rechazo de carga de la extensión.
