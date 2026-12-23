////////////////////////////////////////////////////////////////////////////
//	Module 		: sound_collection_storage.cpp
//	Created 	: 13.10.2005
//  Modified 	: 13.10.2005
//	Author		: Dmitriy Iassenev
//	Description : sound collection storage
////////////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include "sound_collection_storage.h"
#include "object_broker.h"

CSoundCollectionStorage* g_sound_collection_storage = 0;

class collection_predicate
{
private:
	typedef CSoundCollectionStorage::CSoundCollectionParams CSoundCollectionParams;
	typedef CSoundCollectionStorage::SOUND_COLLECTION_PAIR SOUND_COLLECTION_PAIR;

private:
	const CSoundCollectionParams* m_params;

public:
	IC collection_predicate(const CSoundCollectionParams& params)
	{
		m_params = &params;
	}

	IC bool operator()(const SOUND_COLLECTION_PAIR& pair) const
	{
		return (*m_params == pair.first);
	}
};

CSoundCollectionStorage::~CSoundCollectionStorage()
{
	delete_data(m_objects);
}

const CSoundCollectionStorage::SOUND_COLLECTION_PAIR&
CSoundCollectionStorage::object(const CSoundCollectionParams& params)
{
	const size_t key = size_t(params.m_sound_prefix._get()) * 31 + size_t(params.m_sound_player_prefix._get());
	const auto same = m_places.equal_range(key);
	for (auto i = same.first; i != same.second; ++i)
		if (collection_predicate(params)(m_objects[i->second])) return m_objects[i->second];

	m_places.emplace(key, u32(m_objects.size()));

	m_objects.push_back(std::make_pair(params, xr_new<CSoundCollection>(params)));
	return (m_objects.back());
}
