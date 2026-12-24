#include "stdafx.h"
#pragma hdrstop

using namespace std;

XRCORE_API smem_container* g_pSharedMemoryContainer = NULL;

smem_value* smem_container::dock(u32 dwCRC, u32 dwLength, void* ptr)
{
	VERIFY(dwCRC && dwLength && ptr);

	cs.Enter();
	smem_value* result = 0;

	const u64 key = (u64(dwCRC) << 32) | dwLength;
	const auto same = container.equal_range(key);
	for (auto it = same.first; it != same.second; ++it)
		if (0 == memcmp(it->second->value, ptr, dwLength))
		{
			result = it->second;
			break;
		}

	// if not found - create new entry
	if (0 == result)
	{
		result = (smem_value*)Memory.mem_alloc(4 * sizeof(u32) + dwLength
#ifdef DEBUG_MEMORY_NAME
                                               , "storage: smem"
#endif // DEBUG_MEMORY_NAME
		);
		result->dwReference = 0;
		result->dwCRC = dwCRC;
		result->dwLength = dwLength;
		CopyMemory(result->value, ptr, dwLength);
		container.emplace(key, result);
	}

	// exit
	cs.Leave();
	return result;
}

void smem_container::clean()
{
	cs.Enter();
	for (cdb::iterator it = container.begin(); it != container.end();)
		if (0 == it->second->dwReference)
		{
			xr_free(it->second);
			it = container.erase(it);
		}
		else ++it;
	cs.Leave();
}

void smem_container::dump()
{
	cs.Enter();
	cdb::iterator it = container.begin();
	cdb::iterator end = container.end();
	FILE* F = fopen("x:\\$smem_dump$.txt", "w");
	for (; it != end; it++)
		fprintf(F, "%4u : crc[%6x], %u bytes\n", it->second->dwReference, it->second->dwCRC, it->second->dwLength);
	fclose(F);
	cs.Leave();
}

u32 smem_container::stat_economy()
{
	cs.Enter();
	cdb::iterator it = container.begin();
	cdb::iterator end = container.end();
	s64 counter = 0;
	counter -= sizeof(*this);
	counter -= sizeof(cdb::allocator_type);
	const int node_size = 20;
	for (; it != end; it++)
	{
		counter -= 16;
		counter -= node_size;
		counter += s64((s64(it->second->dwReference) - 1) * s64(it->second->dwLength));
	}
	cs.Leave();

	return u32(s64(counter) / s64(1024));
}

smem_container::~smem_container()
{
	clean();
}
