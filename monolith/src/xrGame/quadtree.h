////////////////////////////////////////////////////////////////////////////
//	Module 		: quadtree.h
//	Created 	: 23.03.2004
//  Modified 	: 23.03.2004
//	Author		: Dmitriy Iassenev
//	Description : Quadtree class
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "profiler.h"

template <typename _object_type>
class CQuadTree
{
public:
	struct CQuadNode
	{
		CQuadNode* m_neighbours[4];

		IC CQuadNode*& next()
		{
			return (m_neighbours[0]);
		}
	};

	struct CListItem
	{
		_object_type* m_object;
		CListItem* m_next;

		IC CListItem*& next()
		{
			return (m_next);
		}
	};

	// Grows by blocks, so a map of any size fits.
	template <typename T>
	struct CFixedStorage
	{
		xr_vector<T*> m_blocks;
		T* m_free;
		u32 m_block_size;

		IC CFixedStorage(u32 block_size) :
			m_free(0),
			m_block_size(block_size)
		{
			grow();
		}

		virtual ~CFixedStorage()
		{
			for (T*& block : m_blocks)
				xr_free(block);
		}

		IC void link(T* block)
		{
			for (u32 i = 0; i < m_block_size; ++i)
			{
				block[i].next() = m_free;
				m_free = block + i;
			}
		}

		IC void grow()
		{
			m_blocks.push_back(xr_alloc<T>(m_block_size));
			link(m_blocks.back());
		}

		IC T* get_object()
		{
			if (!m_free)
				grow();
			T* node = m_free;
			m_free = m_free->next();
			ZeroMemory(node, sizeof(T));
			return (node);
		}

		IC void clear()
		{
			m_free = 0;
			for (T* block : m_blocks)
				link(block);
		}

		IC void remove(T*& node)
		{
			node->next() = m_free;
			m_free = node;
			node = 0;
		}
	};

	typedef CFixedStorage<CQuadNode> CQuadNodeStorage;
	typedef CFixedStorage<CListItem> CListItemStorage;

protected:
	Fvector m_center;
	float m_radius;
	int m_max_depth;
	CQuadNode* m_root;
	CQuadNodeStorage* m_nodes;
	CListItemStorage* m_list_items;
	size_t m_leaf_count;

protected:
	IC u32 neighbour_index(const Fvector& position, Fvector& center, float distance) const;
	IC void nearest(const Fvector& position, float radius, xr_vector<_object_type*>& objects, CQuadNode* node,
	                Fvector center, float distance, int depth) const;
	IC _object_type* remove(const _object_type* object, CQuadNode*& node, Fvector center, float distance, int depth);
	IC void all(xr_vector<_object_type*>& objects, CQuadNode* node, int depth) const;

public:
	IC CQuadTree(const Fbox& box, float min_cell_size, u32 max_node_count, u32 max_list_item_count);
	virtual ~CQuadTree();
	IC void clear();
	IC void insert(_object_type* object);
	IC _object_type* remove(const _object_type* object);
	IC _object_type* find(const Fvector& position) const;
	IC void nearest(const Fvector& position, float radius, xr_vector<_object_type*>& objects, bool clear = true) const;
	IC void all(xr_vector<_object_type*>& objects, bool clear = true) const;
	IC size_t size() const;
	IC bool empty() const;
};

#include "quadtree_inline.h"
