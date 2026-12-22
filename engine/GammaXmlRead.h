#pragma once
// Monolith passes each expanded XML document to Lua before it is used (DXML).
// xrXMLParser cannot depend on xrGame, so the game registers the callback.
// A null result keeps the original text.
class CXml;
typedef bool (*GammaXmlReadProc)(LPCSTR file, LPCSTR text, xr_string& result);
XRXMLPARSER_API void GammaSetXmlRead(GammaXmlReadProc callback);
