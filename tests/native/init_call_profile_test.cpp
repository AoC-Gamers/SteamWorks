// Exercise the actual admission code with synthetic loaded ELF metadata.
#include <link.h>
#include <dlfcn.h>
static int FixtureAddress(const void*, Dl_info*);
#define dladdr FixtureAddress
static int IterateFixture(int (*)(dl_phdr_info*,size_t,void*),void*);
#define dl_iterate_phdr IterateFixture
#include "../../extension/core/swlifecycleprofile.h"
#undef dl_iterate_phdr
#undef dladdr
#include <sys/mman.h>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
static dl_phdr_info modules[2];
static Elf32_Phdr segments[2][3];
static int duplicate=-1;
static void* initExport;
static void* shutdownExport;
static bool foreign=false;
static int FixtureAddress(const void* candidate, Dl_info* info)
{
 if(candidate!=initExport && candidate!=shutdownExport) return 0;
 info->dli_fbase=reinterpret_cast<void*>(modules[foreign?0:1].dlpi_addr);
 info->dli_saddr=const_cast<void*>(candidate);
 info->dli_sname=candidate==initExport ? steamworks::LifecycleInitSymbol : steamworks::LifecycleShutdownSymbol;
 return 1;
}
static int checks=0;
static void Check(bool ok,const char* reason){++checks;if(!ok){std::fprintf(stderr,"FAIL: %s\n",reason);std::exit(1);}}
static int IterateFixture(int (*visit)(dl_phdr_info*,size_t,void*),void* context)
{
 for(auto& m:modules)if(visit(&m,sizeof(m),context))return 0;
 if(duplicate>=0)visit(&modules[duplicate],sizeof(modules[0]),context);
 return 0;
}
static void Setup(int index,const char* name,const char* id,size_t size)
{
 auto* mem=static_cast<unsigned char*>(mmap(nullptr,size,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0));
 Check(mem!=MAP_FAILED,"allocate bounded ELF fixture");
 auto& m=modules[index];m.dlpi_addr=reinterpret_cast<uintptr_t>(mem);m.dlpi_name=name;m.dlpi_phdr=segments[index];m.dlpi_phnum=2;
 auto& load=segments[index][0];load.p_type=PT_LOAD;load.p_memsz=size;load.p_flags=PF_R|PF_X;
 auto& note=segments[index][1];note.p_type=PT_NOTE;note.p_vaddr=0x100;note.p_filesz=36;
 Elf32_Nhdr header={4,20,NT_GNU_BUILD_ID};std::memcpy(mem+0x100,&header,sizeof(header));std::memcpy(mem+0x10c,"GNU\0",4);
 for(size_t i=0;i<20;++i){char byte[3]={id[2*i],id[2*i+1],0};mem[0x110+i]=static_cast<unsigned char>(std::strtoul(byte,nullptr,16));}
}
static void CheckProfile(const char* engineId, uintptr_t initCallRva, const char* expectedProfile, uintptr_t exportRva=0x1b430)
{
 using namespace steamworks;
 Setup(0,"/fixture/engine_srv.so",engineId,0x210000);
 Setup(1,"/fixture/libsteam_api.so",LifecycleSteamBuildId,0x20000);
 auto* call=reinterpret_cast<unsigned char*>(modules[0].dlpi_addr+initCallRva);
 auto* target=reinterpret_cast<unsigned char*>(modules[1].dlpi_addr+exportRva);
 initExport=target;
 auto* shutdown=target+0x260;
 shutdownExport=shutdown;
 const unsigned char prefix[]={0x57,0x56,0x53,0xe8,0xe3,0xa7,0xff,0xff};
 std::memcpy(shutdown,prefix,sizeof(prefix));
 modules[0].dlpi_phnum=3;
 auto& dynamic=segments[0][2];
 dynamic.p_type=PT_DYNAMIC;dynamic.p_vaddr=0x200;dynamic.p_memsz=4*sizeof(Elf32_Dyn);
 auto* table=reinterpret_cast<Elf32_Dyn*>(modules[0].dlpi_addr+dynamic.p_vaddr);
 auto* rel=reinterpret_cast<Elf32_Rel*>(modules[0].dlpi_addr+0x300);
 table[0].d_tag=DT_REL;table[0].d_un.d_ptr=reinterpret_cast<uintptr_t>(rel);
 table[1].d_tag=DT_RELSZ;table[1].d_un.d_val=sizeof(*rel);
 table[2].d_tag=DT_RELENT;table[2].d_un.d_val=sizeof(*rel);
 table[3].d_tag=DT_NULL;
 rel[0].r_info=ELF32_R_INFO(1,R_386_PC32);rel[0].r_offset=initCallRva+1;
 const unsigned char before[]={0x8b,0x83,0xb4,0,0,0,0x89,0x04,0x24};
 const unsigned char after[]={0x84,0xc0,0x0f,0x84};
 std::memcpy(call-9,before,9);std::memcpy(call+5,after,4);call[0]=0xe8;
 uint32_t relative=static_cast<uint32_t>(reinterpret_cast<uintptr_t>(target)-reinterpret_cast<uintptr_t>(call)-5u);std::memcpy(call+1,&relative,4);
 const char* profile=LifecycleModuleLabel();
 Check(profile && std::strcmp(profile,expectedProfile)==0,"matched engine profile reported");
 Check(VerifiedLifecycleInitCall(target)==call,"exact mapped pair/call/destination admitted");
 segments[0][0].p_flags=PF_X;
 Check(!VerifiedLifecycleInitCall(target),"unreadable metadata rejected");
 segments[0][0].p_flags=PF_R|PF_X;
 auto tableAddress=table[0].d_un.d_ptr;
 table[0].d_un.d_ptr=tableAddress+1;
 Check(!VerifiedLifecycleInitCall(target),"misaligned relocation table");
 table[0].d_un.d_ptr=tableAddress;
 rel[0].r_offset=UINT32_MAX;
 Check(!VerifiedLifecycleInitCall(target),"overflowing relocation offset");
 rel[0].r_offset=initCallRva+1;
 Check(IsVerifiedLifecycleAddress(shutdown,LifecycleEntry::Shutdown),"verified shutdown export");
 shutdown[0]^=1;
 Check(!IsVerifiedLifecycleAddress(shutdown,LifecycleEntry::Shutdown),"changed shutdown prefix");
 shutdown[0]^=1;
 Check(!IsVerifiedLifecycleAddress(shutdown+1,LifecycleEntry::Shutdown),"interior shutdown address");
 foreign=true;
 Check(!VerifiedLifecycleInitCall(target) && !IsVerifiedLifecycleAddress(shutdown,LifecycleEntry::Shutdown),"foreign exports");
 foreign=false;
 rel[1]=rel[0];table[1].d_un.d_val=2*sizeof(*rel);
 Check(!VerifiedLifecycleInitCall(target),"ambiguous init relocation");
 table[1].d_un.d_val=sizeof(*rel);
 rel[0].r_info=ELF32_R_INFO(1,R_386_RELATIVE);
 Check(!VerifiedLifecycleInitCall(target),"wrong relocation type");
 rel[0].r_info=ELF32_R_INFO(1,R_386_PC32);
 table[2].d_un.d_val=0;
 Check(!VerifiedLifecycleInitCall(target),"invalid relocation stride");
 table[2].d_un.d_val=sizeof(*rel);
 table[1].d_un.d_val=0xfffffff8;
 Check(!VerifiedLifecycleInitCall(target),"out of bounds relocation table");
 table[1].d_un.d_val=sizeof(*rel);
 dynamic.p_memsz-=sizeof(Elf32_Dyn);
 Check(!VerifiedLifecycleInitCall(target),"unterminated dynamic table");
 dynamic.p_memsz+=sizeof(Elf32_Dyn);
 target[0]=0xe9;Check(VerifiedLifecycleInitCall(target)==call,"SDK consumer patch is untouched and does not invalidate independent caller");
 target[0]=0xff;target[1]=0x25;Check(VerifiedLifecycleInitCall(target)==call,"no interpretation or chaining of SDK patch opcode");
 Check(VerifiedLifecycleInitCall(target+1)==nullptr,"different export RVA rejected");
 for(int offset:{-9,-1,0,1,4,5,8}){
  call[offset]^=1;Check(VerifiedLifecycleInitCall(target)==nullptr,"mutated caller context/opcode/destination rejected");call[offset]^=1;
 }
 segments[0][0].p_flags=PF_R;Check(VerifiedLifecycleInitCall(target)==nullptr,"non-executable caller rejected");segments[0][0].p_flags|=PF_X;
 segments[1][0].p_flags=PF_R;Check(VerifiedLifecycleInitCall(target)==nullptr,"non-executable SDK destination rejected");segments[1][0].p_flags|=PF_X;
 auto size=segments[0][0].p_memsz;segments[0][0].p_memsz=initCallRva+8;Check(VerifiedLifecycleInitCall(target)==nullptr,"truncated caller mapping rejected before reads");segments[0][0].p_memsz=size;
 auto* identity=reinterpret_cast<unsigned char*>(modules[1].dlpi_addr+0x110);*identity^=1;
 Check(VerifiedLifecycleInitCall(target)==call,"compatible SDK with new ID and shared init entry");
 Check(IsVerifiedLifecycleAddress(shutdown,LifecycleEntry::Shutdown),"compatible shutdown with new ID");
 call[1]^=1;
 Check(!VerifiedLifecycleInitCall(target),"unknown build with altered destination rejected");
 call[1]^=1;*identity^=1;
 segments[1][1].p_filesz=0;
 Check(VerifiedLifecycleInitCall(target)==call,"build notes are optional");
 segments[1][1].p_filesz=36;
 for (int i : {0,1}) {
  duplicate=i;
  Check(!LifecycleModuleLabel() && !VerifiedLifecycleInitCall(target) &&
        !IsVerifiedLifecycleAddress(shutdown,LifecycleEntry::Shutdown),"ambiguous engine or provider rejected");
  duplicate=-1;
 }
 Check(VerifiedLifecycleInitCall(target)==call,"valid state recovers without activation bypass");
 for(auto& m:modules)Check(munmap(reinterpret_cast<void*>(m.dlpi_addr),m.dlpi_phdr[0].p_memsz)==0,"ELF fixture released");
}

int main()
{
 static_assert(sizeof(void*)==4,"x86 admission fixture");
 CheckProfile("b152439170af081a0d31fc357364a4cd4caa56ac",0x2018eb,"l4d2-23990100-linux-x86");
 CheckProfile("4b8e22a6fb77947ad41b05d74f2bcb5a7e0e2424",0x201aab,"l4d2-26770943-linux-x86");
 CheckProfile("1111111111111111111111111111111111111111",0x123b,"linux-x86-unrecognized-build",0x1450);
 std::printf("PASS: %d x86 init caller admission checks (production profile, synthetic ELF mappings)\n",checks);
}
