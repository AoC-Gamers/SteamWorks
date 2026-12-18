#ifndef STEAMWORKS_LIFECYCLE_PROFILE_H_
#define STEAMWORKS_LIFECYCLE_PROFILE_H_

#include <cstddef>
#include <cstdint>
#include <cstring>
#include "swinitcallsite.h"
#if defined(__linux__) && defined(__i386__)
#include <link.h>
#include <dlfcn.h>
#endif

namespace steamworks {

constexpr const char* LifecycleProfileId = "l4d2-23990100-linux-x86";
constexpr const char* LifecycleInitSymbol = "SteamInternal_GameServer_Init";
constexpr const char* LifecycleShutdownSymbol = "SteamGameServer_Shutdown";
constexpr const char* LifecycleEngineBuildId = "b152439170af081a0d31fc357364a4cd4caa56ac";
constexpr const char* LifecycleEngineBuildId26770943 = "4b8e22a6fb77947ad41b05d74f2bcb5a7e0e2424";
constexpr const char* LifecycleSteamBuildId = "0d18f257d51538a7b34c594a31e042b04001fb1c";
enum class LifecycleEntry { Init, Shutdown };

// Historical labels for diagnostics only. Never select code or addresses by ID.
struct LifecycleProfile {
 const char* id;
 const char* engineBuildId;
};

inline const LifecycleProfile* FindReferenceProfile(bool linuxX86, const char* engine, const char* steam,
                                                      size_t engineCount, size_t steamCount)
{
 if (!linuxX86 || engineCount != 1 || steamCount != 1 || engine == nullptr || steam == nullptr
     || std::strcmp(steam, LifecycleSteamBuildId) != 0) return nullptr;

 static constexpr LifecycleProfile profiles[] = {
  {LifecycleProfileId, LifecycleEngineBuildId},
  {"l4d2-26770943-linux-x86", LifecycleEngineBuildId26770943},
 };
 for (const auto& profile : profiles) {
  if (std::strcmp(engine, profile.engineBuildId) == 0) return &profile;
 }
 return nullptr;
}

struct LifecycleModules {
 uintptr_t steamBase = 0;
 uintptr_t engineBase = 0;
 size_t engineCount = 0, steamCount = 0;
 char engineId[65] = {}, steamId[65] = {};
};

#if defined(__linux__) && defined(__i386__)
inline bool ProfileMappedRange(const dl_phdr_info* module, uintptr_t address, size_t size, bool executable)
{
 for (ElfW(Half) i = 0; i < module->dlpi_phnum; ++i) {
  const auto& ph = module->dlpi_phdr[i];
  if (ph.p_type != PT_LOAD || !(ph.p_flags & PF_R) || (executable && !(ph.p_flags & PF_X))) { continue; }
  if (ph.p_vaddr > UINTPTR_MAX - module->dlpi_addr) continue;
  uintptr_t begin = module->dlpi_addr + ph.p_vaddr;
  if (ph.p_memsz > UINTPTR_MAX - begin) continue;
  if (address >= begin && size <= ph.p_memsz && address - begin <= ph.p_memsz - size) { return true; }
 }
 return false;
}

inline void ProfileReadBuildId(const dl_phdr_info* module, char (&output)[65])
{
 for (ElfW(Half) i = 0; i < module->dlpi_phnum; ++i) {
  const auto& ph = module->dlpi_phdr[i];
  if (ph.p_type != PT_NOTE) { continue; }
  uintptr_t address = module->dlpi_addr + ph.p_vaddr;
  if (!ProfileMappedRange(module, address, ph.p_filesz, false)) { continue; }
  const auto* bytes = reinterpret_cast<const unsigned char*>(address);
  size_t offset = 0;
  while (offset <= ph.p_filesz && ph.p_filesz - offset >= sizeof(ElfW(Nhdr))) {
   ElfW(Nhdr) note;
   std::memcpy(&note, bytes + offset, sizeof(note)); offset += sizeof(note);
   size_t remaining = ph.p_filesz - offset;
   if (note.n_namesz > remaining) { return; }
   size_t nameSize = (static_cast<size_t>(note.n_namesz) + 3) & ~size_t(3);
   if (nameSize > remaining) { return; }
   const auto* name = bytes + offset; offset += nameSize;
   remaining = ph.p_filesz - offset;
   if (note.n_descsz > remaining) { return; }
   size_t descSize = (static_cast<size_t>(note.n_descsz) + 3) & ~size_t(3);
   if (descSize > remaining) { return; }
   if (note.n_type == NT_GNU_BUILD_ID && note.n_namesz == 4 && std::memcmp(name, "GNU\0", 4) == 0
       && note.n_descsz > 0 && note.n_descsz <= 32) {
    static const char hex[] = "0123456789abcdef";
    for (size_t n = 0; n < note.n_descsz; ++n) {
     output[n * 2] = hex[bytes[offset + n] >> 4];
     output[n * 2 + 1] = hex[bytes[offset + n] & 15];
    }
    output[note.n_descsz * 2] = '\0'; return;
   }
   offset += descSize;
  }
 }
}

inline int ProfileVisitModule(dl_phdr_info* module, size_t, void* data)
{
 auto& result = *static_cast<LifecycleModules*>(data);
 const char* path = module->dlpi_name;
 if (path == nullptr) { return 0; }
 const char* name = std::strrchr(path, '/'); name = name != nullptr ? name + 1 : path;
 if (std::strcmp(name, "engine_srv.so") == 0) {
  ++result.engineCount; ProfileReadBuildId(module, result.engineId);
  result.engineBase = module->dlpi_addr;
 } else if (std::strcmp(name, "libsteam_api.so") == 0) {
  ++result.steamCount; ProfileReadBuildId(module, result.steamId);
  result.steamBase = module->dlpi_addr;
 }
 return 0;
}
#endif

inline LifecycleModules FindLifecycleModules()
{
 LifecycleModules result;
#if defined(__linux__) && defined(__i386__)
 dl_iterate_phdr(ProfileVisitModule, &result);
#endif
 return result;
}

inline const char* LifecycleModuleLabel()
{
#if defined(__linux__) && defined(__i386__)
 const auto modules = FindLifecycleModules();
 if (modules.engineCount != 1 || modules.steamCount != 1) return nullptr;
 const auto* profile = FindReferenceProfile(true, modules.engineId, modules.steamId, modules.engineCount, modules.steamCount);
 return profile ? profile->id : "linux-x86-unrecognized-build";
#else
 return nullptr;
#endif
}

#if defined(__linux__) && defined(__i386__)
// Use the loader's resolved exports, including the exact entry address. Other
// consumers may already own the SDK init entry, so never follow or overwrite it.
inline bool IsLifecycleExport(const LifecycleModules& modules, void* address, const char* name)
{
 Dl_info info{};
 return modules.engineCount == 1 && modules.steamCount == 1 && address &&
        dladdr(address, &info) && reinterpret_cast<uintptr_t>(info.dli_fbase) == modules.steamBase &&
        info.dli_saddr == address && info.dli_sname && std::strcmp(info.dli_sname, name) == 0;
}

// Only the engine's i386 dynamic REL entries describe calls we can observe.
// glibc has already relocated DT_REL in the loaded module.
inline const Elf32_Rel* EngineRelocations(const dl_phdr_info* module, size_t& count)
{
 const Elf32_Phdr* dynamic = nullptr;
 for (size_t i = 0; i < module->dlpi_phnum; ++i) {
  const auto& ph = module->dlpi_phdr[i];
  if (ph.p_type != PT_DYNAMIC) continue;
  if (dynamic) return nullptr;
  dynamic = &ph;
 }
 if (!dynamic || dynamic->p_vaddr > UINTPTR_MAX - module->dlpi_addr) return nullptr;
 const uintptr_t start = module->dlpi_addr + dynamic->p_vaddr;
 if (!ProfileMappedRange(module, start, dynamic->p_memsz, false)) return nullptr;
 uintptr_t table = 0;
 size_t bytes = 0, stride = 0;
 for (size_t i = 0; i < dynamic->p_memsz / sizeof(Elf32_Dyn); ++i) {
  Elf32_Dyn item;
  std::memcpy(&item, reinterpret_cast<const void*>(start + i * sizeof(item)), sizeof(item));
  switch (item.d_tag) {
   case DT_REL: if (table) return nullptr; table = item.d_un.d_ptr; break;
   case DT_RELSZ: if (bytes) return nullptr; bytes = item.d_un.d_val; break;
   case DT_RELENT: if (stride) return nullptr; stride = item.d_un.d_val; break;
   case DT_NULL:
    if (!table || !bytes || stride != sizeof(Elf32_Rel) || bytes % stride ||
        table % alignof(Elf32_Rel) || !ProfileMappedRange(module, table, bytes, false)) return nullptr;
    count = bytes / stride;
    return reinterpret_cast<const Elf32_Rel*>(table);
  }
 }
 return nullptr;
}

inline void* FindEngineInitCall(const dl_phdr_info* module, uintptr_t target)
{
 static const unsigned char before[]={0x8b,0x83,0xb4,0,0,0,0x89,0x04,0x24};
 static const unsigned char after[]={0x84,0xc0,0x0f,0x84};
 size_t count = 0;
 const auto* relocations = EngineRelocations(module, count);
 if (!relocations) return nullptr;
 unsigned char* match = nullptr;
 for (size_t i = 0; i < count; ++i) {
  const auto& rel = relocations[i];
  if (ELF32_R_TYPE(rel.r_info) != R_386_PC32 || !ELF32_R_SYM(rel.r_info)) continue;
  if (rel.r_offset > UINTPTR_MAX - module->dlpi_addr || rel.r_offset < sizeof(before) + 1) continue;
  const uintptr_t address = module->dlpi_addr + rel.r_offset - 1;
  if (!ProfileMappedRange(module, address - sizeof(before), sizeof(before)+5+sizeof(after), true)) continue;
  auto* call = reinterpret_cast<unsigned char*>(address);
  if (call[0] != 0xe8 || InitCallSite::DecodeTarget(call) != target) continue;
  if (match || std::memcmp(call-sizeof(before), before, sizeof(before)) != 0 ||
      std::memcmp(call+5, after, sizeof(after)) != 0) return nullptr;
  match = call;
 }
 return match;
}
#endif

inline bool IsVerifiedLifecycleAddress(void* candidate, LifecycleEntry entry)
{
#if defined(__linux__) && defined(__i386__)
 const auto modules = FindLifecycleModules();
 if (!IsLifecycleExport(modules, candidate, entry == LifecycleEntry::Init ? LifecycleInitSymbol : LifecycleShutdownSymbol))
  return false;
 static const unsigned char init[] = {0x55,0x57,0x56,0x53,0xe8,0x42,0xaa,0xff,0xff};
 static const unsigned char shutdown[] = {0x57,0x56,0x53,0xe8,0xe3,0xa7,0xff,0xff};
 struct AddressCheck { uintptr_t base, address; size_t length; bool valid; };
 AddressCheck check{modules.steamBase, reinterpret_cast<uintptr_t>(candidate),
                    entry == LifecycleEntry::Init ? sizeof(init) : sizeof(shutdown), false};
 dl_iterate_phdr([](dl_phdr_info* module, size_t, void* data) -> int {
  auto& c = *static_cast<AddressCheck*>(data);
  if (module->dlpi_addr != c.base) return 0;
  c.valid = ProfileMappedRange(module, c.address, c.length, true);
  return 1;
 }, &check);
 return check.valid && std::memcmp(candidate, entry == LifecycleEntry::Init ? init : shutdown, check.length) == 0;
#else
 (void)candidate; (void)entry; return false;
#endif
}

inline void* VerifiedLifecycleInitCall(void* sdkInit)
{
#if defined(__linux__) && defined(__i386__)
 const auto modules = FindLifecycleModules();
 if (!IsLifecycleExport(modules, sdkInit, LifecycleInitSymbol)) return nullptr;
 struct Check {
  uintptr_t engine, steam, target;
  void* call;
  bool executable;
 } check{modules.engineBase, modules.steamBase, reinterpret_cast<uintptr_t>(sdkInit), nullptr, false};
 dl_iterate_phdr([](dl_phdr_info* module, size_t, void* data)->int {
  auto& c = *static_cast<Check*>(data);
  if (module->dlpi_addr == c.engine) c.call = FindEngineInitCall(module, c.target);
  if (module->dlpi_addr == c.steam) c.executable = ProfileMappedRange(module, c.target, 9, true);
  return 0;
 }, &check);
 return check.executable ? check.call : nullptr;
#else
 (void)sdkInit; return nullptr;
#endif
}

} // namespace steamworks
#endif
