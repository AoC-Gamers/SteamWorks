#include "detours_test_host.h"
#include <type_traits>

static_assert(!std::is_copy_constructible<SteamWorksGSDetours>::value, "Detour ownership cannot be copied");
static_assert(!std::is_copy_assignable<SteamWorksGSDetours>::value, "Detour ownership cannot be duplicated");

int main()
{
	int scenarios = 0;
 for (int scenario=0; scenario<16; ++scenario) {
  ResetFixture();
  if(scenario==1)detourState.failShutdownCreation=true;
  if(scenario==2)detourState.failInitCreation=true;
  if(scenario==3)detourState.shutdownExport=false;
  if(scenario==4)detourState.initExport=false;
  if(scenario==5)detourState.library=false;
  if(scenario==6)detourState.engine=false;
  if(scenario==7)g_SteamWorks.pSWGameServer=nullptr;
  if(scenario==8)detourState.validAddress=false;
  if(scenario==9){detourState.shutdownSignature=true;detourState.initSignature=true;}
  if(scenario==10)g_SteamWorks.pSWGameData=nullptr;
  if(scenario==11)detourState.config=false;
  if(scenario==12){detourState.shutdownSignature=true;detourState.initSignature=true;detourState.library=false;}
  if(scenario==13){detourState.shutdownExport=false;detourState.initExport=false;}
  if(scenario==14)detourState.failInitEnable=true;
  if(scenario==15)detourState.failShutdownEnable=true;
  bool success=scenario==0 || (scenario>=9 && scenario<=11);
  {
   SteamWorksGSDetours owner;
   Require(owner.IsInstalled()==success,"readiness requires complete verified pair");
   Require(detourState.enables==(success?2:scenario==15?1:0),"shutdown activation failure rolls back the installed init observer");
   const size_t expectedErrors = success ? 0u : (scenario == 8 || scenario == 13 ? 2u : 1u);
   Require(detourState.errors.size() == expectedErrors, "diagnostic for each failed binding");
   if (scenario == 13) {
    Require(detourState.console.size() == 2, "both missing exports reach the console");
    Require(std::string(owner.Diagnostic()).find("SteamInternal_GameServer_Init") != std::string::npos, "first missing export remains in the load error");
    Require(detourState.console[0].find("SteamInternal_GameServer_Init") != std::string::npos, "init export named");
    Require(detourState.console[1].find("SteamGameServer_Shutdown") != std::string::npos, "shutdown export named");
   }
   if (scenario == 15) {
    Require(std::string(owner.Diagnostic()).find("SteamGameServer_Shutdown") != std::string::npos,
            "failed shutdown activation names the affected export");
   }
   Require(detourState.live==(success?2:0),"partial failure rolls back patches");
   if(scenario==7)Require(detourState.libraryOpens==0,"missing resolver stops before opening module");
   if(scenario==8)Require(detourState.creates==0,"unverified address rejected before creating patch");
   if(scenario==9)Require(detourState.exportReads==2,"gamedata signatures cannot bypass approved exports");
   if(success)Require(detourState.libraryCloses==0,"owned module retained while trampoline is live");
   Require(owner.Shutdown(),"safe shutdown succeeds");
   Require(!owner.IsInstalled() && detourState.live==0,"shutdown clears pair and readiness");
   Require(SteamAPIShutdown_Actual==nullptr && SteamGameServer_InitLegacyDetour_Actual==nullptr,"no stale trampoline pointers");
   Require(detourState.libraryCloses==((scenario!=7 && detourState.library)?1:0),"owned module reference balanced");
   int closes=detourState.libraryCloses,destroys=detourState.destroys;
   owner.Shutdown();Require(detourState.libraryCloses==closes && detourState.destroys==destroys,"cleanup repeat does not free twice");
  }
  ++scenarios;
 }

	ResetFixture();
	{
		SteamWorksGSDetours owner;
		detourState.failInitRestore = true;
		Require(!owner.Shutdown() && owner.IsInstalled(), "init restore failure leaves both active lifecycle hooks intact");
		Require(SteamAPIShutdown_Actual && SteamGameServer_InitLegacyDetour_Actual && detourState.libraryCloses == 0,
		        "init restore failure retains original call targets and owned library");
		detourState.failInitRestore = false;
		Require(owner.Shutdown() && detourState.libraryCloses == 1, "retry restores both hooks before closing library");
	}
	++scenarios;

	ResetFixture();
	{
		SteamWorksGSDetours owner;
		detourState.failShutdownDestroy = true;
		Require(!owner.Shutdown() && !owner.IsInstalled(), "shutdown restore failure after init removal rejects pair readiness");
		Require(detourState.live == 1 && SteamAPIShutdown_Actual && detourState.libraryCloses == 0,
		        "failed shutdown removal retains its trampoline and owned library");
		detourState.failShutdownDestroy = false;
		Require(owner.Shutdown() && !SteamAPIShutdown_Actual && detourState.live == 0 && detourState.libraryCloses == 1,
		        "retry releases shutdown trampoline and library after restoration");
	}
	++scenarios;

	ResetFixture();
	detourState.failInitCreation = true;
	{ SteamWorksGSDetours failed; }
	Require(detourState.live == 0 && SteamAPIShutdown_Actual == nullptr, "failed owner left no resources");
	detourState.failInitCreation = false;
	{ SteamWorksGSDetours retry; Require(detourState.live == 2, "fresh owner can create pair after failed attempt"); }
	Require(detourState.live == 0 && detourState.destroys == 3, "retry and prior partial pair each released once");
	++scenarios;

	for (int scenario = 0; scenario < 8; ++scenario) {
		ResetFixture();
		SteamGameServer_InitLegacyDetour_Actual = &OriginalInit;
		if (scenario == 0 || scenario == 5 || scenario == 6) { detourState.initResult = false; }
		if (scenario == 2) { gameServer.server = nullptr; }
		if (scenario == 3 || scenario == 5) { g_SteamWorks.pSWGameServer = nullptr; }
		if (scenario == 4 || scenario == 6) { g_SteamWorks.pGSHooks = nullptr; }
		Require(InvokeInit() == detourState.initResult, "original init result preserved");
		if (scenario == 7) { Require(InvokeInit(), "repeated original call result preserved"); }
		const int repeats = scenario == 7 ? 2 : 1;
		Require(detourState.originalInitCalls == repeats, "original init called exactly once per wrapper invocation");
		Require(detourState.interfaceReads == ((scenario == 1 || scenario == 2 || scenario == 7) ? repeats : 0), "failed init never acquires interface");
		Require(detourState.addHooks == ((scenario == 1 || scenario == 7) ? repeats : 0), "only successful init with valid interface requests hooks");
		Require(detourState.errors.empty(), "wrapper does not emit recurring diagnostics");
		++scenarios;
	}

	for (int scenario = 0; scenario < 3; ++scenario) {
		ResetFixture();
		SteamAPIShutdown_Actual = &OriginalShutdown;
		if (scenario == 1) { g_SteamWorks.pGSHooks = nullptr; }
		if (scenario == 2) { g_SteamWorks.pSWGameServer = nullptr; }
		SteamAPIShutdown();
		Require(detourState.originalShutdownCalls == 1, "original shutdown called once");
		const std::vector<std::string> expected = scenario == 0
			? std::vector<std::string>{"remove-hooks", "reset", "original-shutdown", "host-stopped"}
			: scenario == 1 ? std::vector<std::string>{"reset", "original-shutdown", "host-stopped"}
			: std::vector<std::string>{"remove-hooks", "original-shutdown", "host-stopped"};
		Require(detourState.events == expected, "shutdown stops owned hooks without reacquisition before original");
		++scenarios;
	}
	ResetFixture();
	std::printf("PASS: %d detour owner/wrapper scenarios (simulated factory, patches and host; no ABI claim)\n", scenarios);
	return 0;
}
