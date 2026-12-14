/**
 * vim: set ts=4 :
 * =============================================================================
 * SourceMod
 * Copyright (C) 2004-2007 AlliedModders LLC.  All rights reserved.
 * =============================================================================
 *
 * This program is free software; you can redistribute it and/or modify it under
 * the terms of the GNU General Public License, version 3.0, as published by the
 * Free Software Foundation.
 * 
 * This program is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
 * FOR A PARTICULAR PURPOSE.  See the GNU General Public License for more
 * details.
 *
 * You should have received a copy of the GNU General Public License along with
 * this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 * As a special exception, AlliedModders LLC gives you permission to link the
 * code of this program (as well as its derivative works) to "Half-Life 2," the
 * "Source Engine," the "SourcePawn JIT," and any Game MODs that run on software
 * by the Valve Corporation.  You must obey the GNU General Public License in
 * all respects for all other code used.  Additionally, AlliedModders LLC grants
 * this exception to all derivative works.  AlliedModders LLC defines further
 * exceptions, found in LICENSE.txt (as of this writing, version JULY-31-2007),
 * or <http://www.sourcemod.net/license.php>.
 *
 * Version: $Id: detourhelpers.h 248 2008-08-27 00:56:22Z pred $
 */

#ifndef _INCLUDE_SOURCEMOD_DETOURHELPERS_H_
#define _INCLUDE_SOURCEMOD_DETOURHELPERS_H_

#include <cstdint>
#include <cstring>

#if defined PLATFORM_POSIX
#include <sys/mman.h>
#include <unistd.h>
#endif

struct patch_t
{
	patch_t() : patch{}, bytes(0) {}
	unsigned char patch[20];
	size_t bytes;
};

inline bool SaveRestorePatch(const unsigned char *address, size_t bytes, patch_t &restore)
{
	if (bytes == 0 || bytes > sizeof(restore.patch))
	{
		return false;
	}
	for (size_t i = 0; i < bytes; ++i)
	{
		restore.patch[i] = address[i];
	}
	restore.bytes = bytes;
	return true;
}

inline bool ApplyPatch(void *address, const patch_t &patch)
{
	if (address == nullptr || patch.bytes == 0 || patch.bytes > sizeof(patch.patch))
	{
		return false;
	}

#if defined PLATFORM_POSIX
	const long pageSize = sysconf(_SC_PAGESIZE);
	if (pageSize <= 0) { return false; }
	const uintptr_t begin = reinterpret_cast<uintptr_t>(address);
	const size_t offset = begin % static_cast<size_t>(pageSize);
	void *page = reinterpret_cast<void *>(begin - offset);
	if (mprotect(page, offset + patch.bytes, PROT_READ | PROT_WRITE | PROT_EXEC) != 0)
	{
		return false;
	}
#elif defined PLATFORM_WINDOWS
	DWORD previousProtection;
	if (!VirtualProtect(address, patch.bytes, PAGE_EXECUTE_READWRITE, &previousProtection))
	{
		return false;
	}
#else
	return false;
#endif

	std::memcpy(address, patch.patch, patch.bytes);
	return true;
}

#endif //_INCLUDE_SOURCEMOD_DETOURHELPERS_H_
