#ifndef xrLevelH
#define xrLevelH

#pragma once

struct xrGUID
{
	u64 g[2];

	ICF bool operator==(const xrGUID& o) const
	{
		return ((g[0] == o.g[0]) && (g[1] == o.g[1]));
	}

	ICF bool operator!=(const xrGUID& o) const
	{
		return !(*this == o);
	}

	ICF void LoadLTX(CInifile& ini, LPCSTR section, LPCSTR name)
	{
		string128 buff;

		g[0] = ini.r_u64(section, strconcat(sizeof(buff), buff, name, "_g0"));
		g[1] = ini.r_u64(section, strconcat(sizeof(buff), buff, name, "_g1"));
	}

	ICF void SaveLTX(CInifile& ini, LPCSTR section, LPCSTR name)
	{
		string128 buff;

		ini.w_u64(section, strconcat(sizeof(buff), buff, name, "_g0"), g[0]);
		ini.w_u64(section, strconcat(sizeof(buff), buff, name, "_g1"), g[1]);
	}
};

enum fsL_Chunks
{
	fsL_HEADER = 1,
	//*
	fsL_SHADERS = 2,
	//*
	fsL_VISUALS = 3,
	//*
	fsL_PORTALS = 4,
	//* - Portal polygons
	fsL_LIGHT_DYNAMIC = 6,
	//*
	fsL_GLOWS = 7,
	//* - All glows inside level
	fsL_SECTORS = 8,
	//* - All sectors on level
	fsL_VB = 9,
	//* - Static geometry
	fsL_IB = 10,
	//*
	fsL_SWIS = 11,
	//* - collapse info, usually for trees
	fsL_forcedword = 0xFFFFFFFF
};

enum fsESectorChunks
{
	fsP_Portals = 1,
	// - portal polygons
	fsP_Root,
	// - geometry root
	fsP_forcedword = u32(-1)
};

enum fsSLS_Chunks
{
	fsSLS_Description = 1,
	// Name of level
	fsSLS_ServerState,
	fsSLS_forcedword = u32(-1)
};

enum EBuildQuality
{
	ebqDraft = 0,
	ebqHigh,
	ebqCustom,
	ebq_force_u16 = u16(-1)
};

#pragma pack(push,8)
struct hdrLEVEL
{
	u16 XRLC_version;
	u16 XRLC_quality;
};

struct hdrCFORM
{
	u32 version;
	u32 vertcount;
	u32 facecount;
	Fbox aabb;
};

struct hdrNODES
{
	u32 version;
	u32 count;
	float size;
	float size_y;
	Fbox aabb;
	xrGUID guid;
};
#pragma pack(pop)

#pragma pack(push,1)
#pragma pack(1)
#ifndef _EDITOR
// In memory every number has its full size, so one map can cover the whole world.
// Files of version 10 (23 bytes for a node) are widened when they are read; version 11 is stored this way.
class NodePosition
{
	u32 m_xz;
	u16 m_y;

	ICF void xz(u32 value) { m_xz = value; }
	ICF void y(u16 value) { m_y = value; }

public:
	ICF u32 xz() const { return m_xz; }
	ICF u32 x(u32 row) const { return m_xz / row; }
	ICF u32 z(u32 row) const { return m_xz % row; }
	ICF u32 y() const { return m_y; }

	friend class CLevelGraph;
	friend struct CNodePositionCompressor;
	friend struct CNodePositionConverter;
};

struct NodeCompressed
{
private:
	u32 links[4];

	ICF void link(u8 link_index, u32 value) { links[link_index] = value; }

public:
	struct SCover
	{
		u16 cover0 : 4;
		u16 cover1 : 4;
		u16 cover2 : 4;
		u16 cover3 : 4;

		ICF u16 cover(u8 index) const
		{
			switch (index)
			{
			case 0:
				return (cover0);
			case 1:
				return (cover1);
			case 2:
				return (cover2);
			case 3:
				return (cover3);
			default:
				NODEFAULT;
			}
#ifdef DEBUG
            return (u8(-1));
#endif
		}
	};

	SCover high;
	SCover low;
	u16 plane;
	NodePosition p;

	ICF u32 link(u8 index) const { return links[index]; }

	friend class CLevelGraph;
	friend struct CNodeCompressed;
	friend class CNodeRenumberer;
	friend class CRenumbererConverter;
};
#endif

#ifdef AI_COMPILER
struct NodeCompressed6
{
public:
    u8 data[11];
private:

    ICF void link(u8 link_index, u32 value)
    {
        value &= 0x001fffff;
        switch (link_index)
        {
        case 0 :
        {
            value |= (*(u32*)data) & 0xffe00000;
            CopyMemory(data, &value, sizeof(u32));
            break;
        }
        case 1 :
        {
            value <<= 5;
            value |= (*(u32*)(data + 2)) & 0xfc00001f;
            CopyMemory(data + 2, &value, sizeof(u32));
            break;
        }
        case 2 :
        {
            value <<= 2;
            value |= (*(u32*)(data + 5)) & 0xff800003;
            CopyMemory(data + 5, &value, sizeof(u32));
            break;
        }
        case 3 :
        {
            value <<= 7;
            value |= (*(u32*)(data + 7)) & 0xf000007f;
            CopyMemory(data + 7, &value, sizeof(u32));
            break;
        }
        }
    }

    ICF void light(u8 value)
    {
        data[10] |= value << 4;
    }

public:
    u16 cover0 : 4;
    u16 cover1 : 4;
    u16 cover2 : 4;
    u16 cover3 : 4;
    u16 plane;
    NodePosition p;

    ICF u32 link(u8 index) const
    {
        switch (index)
        {
        case 0 :
            return ((*(u32*)data) & 0x001fffff);
        case 1 :
            return (((*(u32*)(data + 2)) >> 5) & 0x001fffff);
        case 2 :
            return (((*(u32*)(data + 5)) >> 2) & 0x001fffff);
        case 3 :
            return (((*(u32*)(data + 7)) >> 7) & 0x001fffff);
        default :
            NODEFAULT;
        }
#ifdef DEBUG
        return (0);
#endif
    }

    ICF u8 light() const
    {
        return (data[10] >> 4);
    }

    ICF u16 cover(u8 index) const
    {
        switch (index)
        {
        case 0 :
            return(cover0);
        case 1 :
            return(cover1);
        case 2 :
            return(cover2);
        case 3 :
            return(cover3);
        default :
            NODEFAULT;
        }
#ifdef DEBUG
        return (u8(-1));
#endif
    }

    friend class CLevelGraph;
    friend struct CNodeCompressed;
    friend class CNodeRenumberer;
}; // 2+5+2+11 = 20b
#endif

struct SNodePositionOld
{
	s16 x;
	u16 y;
	s16 z;
};
#pragma pack (pop)

#ifdef _EDITOR
typedef SNodePositionOld NodePosition;
#endif

const u32 XRCL_CURRENT_VERSION = 18; //17; // input
const u32 XRCL_PRODUCTION_VERSION = 14; // output
const u32 CFORM_CURRENT_VERSION = 4;
const u32 MAX_NODE_BIT_COUNT = 31;
const u32 XRAI_CURRENT_VERSION = 10;
const u32 XRAI_WIDE_VERSION = 11;

#endif // xrLevelH
