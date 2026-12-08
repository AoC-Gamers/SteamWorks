/**
* vim: set ts=4 :
* =============================================================================
* SourceMod
* Copyright (C) 2004-2008 AlliedModders LLC.  All rights reserved.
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
* Version: $Id: detours.cpp 248 2008-08-27 00:56:22Z pred $
*/

#include "detours.h"
#include <asm/asm.h>

ISourcePawnEngine *CDetourManager::spengine = NULL;
IGameConfig *CDetourManager::gameconf = NULL;

void CDetourManager::Init(ISourcePawnEngine *spengine, IGameConfig *gameconf)
{
	CDetourManager::spengine = spengine;
	CDetourManager::gameconf = gameconf;
}

CDetour *CDetourManager::CreateDetour(void *callbackfunction, void **trampoline, const char *signame)
{
	CDetour *detour = new CDetour(callbackfunction, trampoline, signame);
	if (detour)
	{
		if (!detour->Init(spengine, gameconf))
		{
			delete detour;
			return NULL;
		}

		return detour;
	}

	return NULL;
}

CDetour *CDetourManager::CreateDetour(void *callbackfunction, void **trampoline, void *address)
{
	CDetour *detour = new CDetour(callbackfunction, trampoline, address);
	if (detour)
	{
		if (!detour->Init(spengine, gameconf))
		{
			delete detour;
			return NULL;
		}

		return detour;
	}

	return NULL;
}

CDetour::CDetour(void *callbackfunction, void **trampoline, const char *signame)
{
	detoured = false;
	detour_address = NULL;
	detour_trampoline = NULL;
	this->signame = signame;
	this->address = NULL;
	this->detour_callback = callbackfunction;
	spengine = NULL;
	gameconf = NULL;
	this->trampoline = trampoline;
}

CDetour::CDetour(void *callbackfunction, void **trampoline, void *pAddress)
{
	detoured = false;
	detour_address = NULL;
	detour_trampoline = NULL;
	this->signame = NULL;
	this->address = pAddress;
	this->detour_callback = callbackfunction;
	spengine = NULL;
	gameconf = NULL;
	this->trampoline = trampoline;
}

bool CDetour::Init(ISourcePawnEngine *spengine, IGameConfig *gameconf)
{
	this->spengine = spengine;
	this->gameconf = gameconf;

	return CreateDetour();
}

bool CDetour::Destroy()
{
	if (!DeleteDetour()) { return false; }
	delete this;
	return true;
}

bool CDetour::IsEnabled() const
{
	return detoured && std::memcmp(detour_address, installed_patch.patch, installed_patch.bytes) == 0;
}

bool CDetour::CreateDetour()
{
	if (signame != NULL && !gameconf->GetMemSig(signame, &detour_address))
	{
		g_pSM->LogError(myself, "Could not locate %s - Disabling detour", signame);
		return false;
	}
	else if (address != NULL)
	{
		detour_address = address;
	}

	if (!detour_address)
	{
		g_pSM->LogError(myself, "Sigscan for %s failed - Disabling detour to prevent crashes", signame);
		return false;
	}

	static_assert(sizeof(void*) == 4, "SteamWorks detours require an x86 build");
	installed_patch.bytes = 2 + sizeof(detour_callback);
	installed_patch.patch[0] = 0xFF;
	installed_patch.patch[1] = 0x25;
	const auto callbackSlot = &detour_callback;
	std::memcpy(installed_patch.patch + 2, &callbackSlot, sizeof(callbackSlot));

	const int restore_bytes = copy_bytes((unsigned char *)detour_address, NULL, installed_patch.bytes);
	/* Reject failed/oversized decoding before copying into the fixed backup. */
	if (restore_bytes < static_cast<int>(installed_patch.bytes) || !SaveRestorePatch((unsigned char *)detour_address,
		static_cast<size_t>(restore_bytes), detour_restore))
	{
		g_pSM->LogError(myself, "Detour restore bytes exceed backup capacity or decoding failed - Disabling detour");
		return false;
	}

	JitWriter wr;
	JitWriter *jit = &wr;
	jit_uint32_t CodeSize = 0;
	
	wr.outbase = NULL;
	wr.outptr = NULL;

jit_rewind:

	/* Patch old bytes in */
	if (wr.outbase != NULL)
	{
		copy_bytes((unsigned char *)detour_address, (unsigned char*)wr.outptr, detour_restore.bytes);
	}
	wr.outptr += detour_restore.bytes;

	/* Return to the original function */
	jitoffs_t call = IA32_Jump_Imm32(jit, 0);
	IA32_Write_Jump32_Abs(jit, call, (unsigned char *)detour_address + detour_restore.bytes);

	if (wr.outbase == NULL)
	{
		CodeSize = wr.get_outputpos();
		wr.outbase = (jitcode_t)spengine->AllocatePageMemory(CodeSize);
		if (wr.outbase == nullptr) { return false; }
		spengine->SetReadWrite(wr.outbase);
		wr.outptr = wr.outbase;
		detour_trampoline = wr.outbase;
		goto jit_rewind;
	}

	spengine->SetReadExecute(wr.outbase);

	*trampoline = detour_trampoline;

	return true;
}

bool CDetour::DeleteDetour()
{
	if (!DisableDetour()) { return false; }
	if (detour_trampoline)
	{
		spengine->FreePageMemory(detour_trampoline);
		detour_trampoline = nullptr;
		*trampoline = nullptr;
	}
	return true;
}

bool CDetour::EnableDetour()
{
	if (detoured) { return IsEnabled(); }
	if (std::memcmp(detour_address, detour_restore.patch, detour_restore.bytes) != 0 ||
		!ApplyPatch(detour_address, installed_patch)) { return false; }
	detoured = true;
	return true;
}

bool CDetour::DisableDetour()
{
	if (!detoured) { return true; }
	if (!IsEnabled()) { return false; }

	// Restore the bytes this detour wrote. The rest of the backup is for the trampoline.
	patch_t restore = detour_restore;
	restore.bytes = installed_patch.bytes;
	if (!ApplyPatch(detour_address, restore)) { return false; }
	detoured = false;
	return true;
}
