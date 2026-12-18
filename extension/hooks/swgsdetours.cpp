/*
    This file is part of SourcePawn SteamWorks.

    SourcePawn SteamWorks is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, as per version 3 of the License.

    SourcePawn SteamWorks is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with SourcePawn SteamWorks.  If not, see <http://www.gnu.org/licenses/>.
	
	Author: Kyle Sanderson (KyleS).
*/

#include "swgsdetours.h"
#include "../core/swdebug.h"
#include "../core/swlifecycleprofile.h"

#include <cstdio>
#include <cstdlib>

static_assert(sizeof(uint32) == 4 && sizeof(uint16) == 2 && sizeof(EServerMode) == 4, "Lifecycle argument widths must match the validated i386 ABI");

void SteamWorksGSDetours::ReportLifecycleBindingFailure(const char* key, const char* reason)
{
#ifdef _WIN32
	constexpr char context[] = "windows, steam_api.dll";
#else
	constexpr char context[] = "linux, libsteam_api.so";
#endif
	char message[384];
	std::snprintf(message, sizeof(message), "Steam lifecycle \"%s\" [%s]: %s",
		key, context, reason);
	if (!m_diagnostic[0])
		std::snprintf(m_diagnostic, sizeof(m_diagnostic), "%s", message);
	META_CONPRINTF("[SteamWorks] %s\n", message);
	g_pSM->LogError(myself, "%s", message);
}

DETOUR_DECL_STATIC0(SteamAPIShutdown, void)
{
	steamworks::debug::Log(steamworks::debug::Lifecycle, "shutdown_begin");
	g_SteamWorks.RuntimeStopped();
	g_pSM->LogMessage(myself, "Steam lifecycle shutdown observed: consumers stopped");

	steamworks::debug::Log(steamworks::debug::Lifecycle, "steam_shutdown_call");
	DETOUR_STATIC_CALL(SteamAPIShutdown)(); /* We're not a monster. */
	steamworks::debug::Log(steamworks::debug::Lifecycle, "steam_shutdown_return");
	if (g_SteamWorks.pClientLifecycle != nullptr) { g_SteamWorks.pClientLifecycle->GameServerStopped(); }
	steamworks::debug::Log(steamworks::debug::Lifecycle, "shutdown_end");
}

DETOUR_DECL_STATIC6(SteamGameServer_InitLegacyDetour, bool, uint32, unIP, uint16, usSteamPort, uint16, usGamePort, uint16, usQueryPort, EServerMode, eServerMode, const char *, pchVersionString)
{
	++steamworks::debug::LifecycleCycle();
	steamworks::debug::Log(steamworks::debug::Lifecycle, "steam_init_call");
	bool bRet = DETOUR_STATIC_CALL(SteamGameServer_InitLegacyDetour)(unIP, usSteamPort, usGamePort, usQueryPort, eServerMode, pchVersionString);
	
	steamworks::debug::Log(steamworks::debug::Lifecycle, "steam_init_return", "result=%d", bRet ? 1 : 0);
	if (bRet) { g_SteamWorks.RuntimeStarted(); }
	steamworks::debug::Log(steamworks::debug::Lifecycle, "init_end", "result=%d", bRet ? 1 : 0);
	g_pSM->LogMessage(myself, "Steam lifecycle init observed: result=%d", bRet ? 1 : 0);

	return bRet;
}

SteamWorksGSDetours::SteamWorksGSDetours()
{
	const char* moduleLabel = steamworks::LifecycleModuleLabel();
	if (moduleLabel == nullptr) {
		ReportLifecycleBindingFailure("engine/Steam modules", "expected one engine_srv.so and one libsteam_api.so on Linux x86");
		return;
	}
	if (g_SteamWorks.pSWGameServer == nullptr) {
		ReportLifecycleBindingFailure("GameServer resolver", "resolver is unavailable");
		return;
	}

	const char* pLibSteamPath = g_SteamWorks.pSWGameServer->GetLibraryPath();
	m_library = libsys->OpenLibrary(pLibSteamPath, nullptr, 0);
	if (!m_library) {
		ReportLifecycleBindingFailure("LibSteamAPI", "could not open the configured library");
		return;
	}
	void* pSteamInitAddress = m_library->GetSymbolAddress(steamworks::LifecycleInitSymbol);
	void* pSteamShutdownAddress = m_library->GetSymbolAddress(steamworks::LifecycleShutdownSymbol);
	if (pSteamInitAddress == nullptr || pSteamShutdownAddress == nullptr) {
		if (!pSteamInitAddress)
			ReportLifecycleBindingFailure(steamworks::LifecycleInitSymbol, "export not found in the loaded library");
		if (!pSteamShutdownAddress)
			ReportLifecycleBindingFailure(steamworks::LifecycleShutdownSymbol, "export not found in the loaded library");
		Shutdown();
		return;
	}
	void* initCall = steamworks::VerifiedLifecycleInitCall(pSteamInitAddress);
	const bool shutdownMatches = steamworks::IsVerifiedLifecycleAddress(pSteamShutdownAddress, steamworks::LifecycleEntry::Shutdown);
	if (!initCall || !shutdownMatches) {
		if (!initCall)
			ReportLifecycleBindingFailure(steamworks::LifecycleInitSymbol, "expected a unique compatible engine call to the loaded Steam export");
		if (!shutdownMatches)
			ReportLifecycleBindingFailure(steamworks::LifecycleShutdownSymbol, "unexpected export owner, address or shutdown prologue");
		Shutdown();
		return;
	}

	ISourcePawnEngine* engine = g_pSM->GetScriptingEngine();
	if (engine == nullptr) {
		Shutdown();
		ReportLifecycleBindingFailure("SourcePawn engine", "scripting engine is unavailable");
		return;
	}

	CDetourManager::Init(engine, nullptr);
	m_pShutdownDetour = DETOUR_CREATE_STATIC_FIXED(SteamAPIShutdown, pSteamShutdownAddress);
	if (m_pShutdownDetour == nullptr) {
		Shutdown();
		ReportLifecycleBindingFailure(steamworks::LifecycleShutdownSymbol, "could not create detour");
		return;
	}

	if (!m_initCall.Prepare(initCall, pSteamInitAddress, GET_STATIC_CALLBACK(SteamGameServer_InitLegacyDetour))) {
		Shutdown();
		ReportLifecycleBindingFailure(steamworks::LifecycleInitSymbol, "could not prepare call observer");
		return;
	}
	SteamGameServer_InitLegacyDetour_Actual = reinterpret_cast<decltype(SteamGameServer_InitLegacyDetour_Actual)>(pSteamInitAddress);
	if (!m_initCall.Enable()) {
		Shutdown();
		ReportLifecycleBindingFailure(steamworks::LifecycleInitSymbol, "could not enable call observer");
		return;
	}
	// Shared SDK init entry belongs to its existing consumers, e.g. SourceTVSupport.
	if (!m_pShutdownDetour->EnableDetour()) {
		ReportLifecycleBindingFailure(steamworks::LifecycleShutdownSymbol, "could not enable detour");
		Shutdown();
		return;
	}
	if (std::strcmp(moduleLabel, "linux-x86-unrecognized-build") == 0)
		META_CONPRINTF("[SteamWorks] %s\n", "Unrecognized build. Lifecycle bindings passed compatibility checks. Verify Steam initialization and shutdown.");
	g_pSM->LogMessage(myself, "Steam lifecycle profile installed: %s", moduleLabel);
}

SteamWorksGSDetours::~SteamWorksGSDetours()
{
	if (!Shutdown()) {
		// SourceMod cannot veto unload here. A live hook must not call an unmapped extension.
		g_pSM->LogError(myself, "Cannot unload SteamWorks while a lifecycle hook may still call the extension");
		std::abort();
	}
}

bool SteamWorksGSDetours::Shutdown()
{
	if (!m_initCall.Restore()) {
		ReportLifecycleBindingFailure(steamworks::LifecycleInitSymbol, "could not restore the observed call; retaining hook resources");
		return false;
	}
	m_initCall.Reset();
	SteamGameServer_InitLegacyDetour_Actual = nullptr;
	if (m_pShutdownDetour && !m_pShutdownDetour->Destroy()) {
		ReportLifecycleBindingFailure(steamworks::LifecycleShutdownSymbol, "could not remove detour; retaining hook resources");
		return false;
	}
	m_pShutdownDetour = nullptr;
	SteamAPIShutdown_Actual = nullptr;
	if (m_library != nullptr) { m_library->CloseLibrary(); m_library = nullptr; }
	return true;
}
