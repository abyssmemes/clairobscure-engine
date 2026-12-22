// Included in xrGame/ScriptXMLInit.cpp. Script access to XML nodes and the
// DXML callback, with the names and results used by Monolith.
#include "ai_space.h"
#include "script_engine.h"
#include "../xrXMLParser/GammaXmlRead.h"
namespace GammaXmlLua {
static bool enter(CUIXml& xml, XML_NODE* node)
{
    if (node) xml.SetLocalRoot(node);
    return node != nullptr;
}
static bool read(LPCSTR file, LPCSTR text, xr_string& result)
{
    if (!g_ai_space || !FS.path_exist("$gre_gamma$")) return false;
    luabind::functor<LPCSTR> callback;
    if (!ai().script_engine().functor("_G.COnXmlRead", callback)) return false;
    LPCSTR changed = callback(file, text);
    if (!changed) return false;
    result = changed;
    return true;
}
}
void GammaInstallXmlRead() { GammaSetXmlRead(&GammaXmlLua::read); }
void CScriptXmlInit::ParseDirFile(LPCSTR dir, LPCSTR file) { m_xml.Load(CONFIG_PATH, dir, file); }
bool CScriptXmlInit::NodeExist(LPCSTR path, int index) { return m_xml.NavigateToNode(path, index) != nullptr; }
int CScriptXmlInit::GetNodesNum(LPCSTR path, int index, LPCSTR tag) { return m_xml.GetNodesNum(path, index, tag); }
bool CScriptXmlInit::NavigateToNode(LPCSTR path, int index) { return GammaXmlLua::enter(m_xml, m_xml.NavigateToNode(path, index)); }
bool CScriptXmlInit::NavigateToNode_ByAttribute(LPCSTR tag, LPCSTR attribute, LPCSTR value)
{ return GammaXmlLua::enter(m_xml, m_xml.NavigateToNodeWithAttribute(tag, attribute, value)); }
bool CScriptXmlInit::NavigateToNode_ByPath(LPCSTR path, int index, LPCSTR tag, LPCSTR attribute, LPCSTR pattern)
{ return GammaXmlLua::enter(m_xml, m_xml.SearchForAttribute(path, index, tag, attribute, pattern)); }
void CScriptXmlInit::NavigateToRoot() { m_xml.SetLocalRoot(m_xml.GetRoot()); }
LPCSTR CScriptXmlInit::ReadValue(LPCSTR path, int index) { return m_xml.Read(path, index, ""); }
LPCSTR CScriptXmlInit::ReadAttribute(LPCSTR path, int index, LPCSTR attribute) { return m_xml.ReadAttrib(path, index, attribute, ""); }
