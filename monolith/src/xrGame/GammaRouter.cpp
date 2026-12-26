#ifndef GAMMA_ALONE
#include "stdafx.h"
#endif
#include "GammaRouter.h"
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <winhttp.h>
#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <set>
#include <thread>
#include <vector>
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "winhttp.lib")

namespace GammaRouter
{
namespace
{
struct Work
{
	std::mutex lock;
	std::condition_variable wake;
	Answer answer;
	uint16_t port = 0;
	std::string known;
	bool stop = false, done = false;
};
std::shared_ptr<Work> now;

struct Place { std::string host, path; uint16_t port = 80; bool good = false; };
Place parts(const std::string& url)
{
	Place p;
	if (_strnicmp(url.c_str(), "http://", 7)) return p;
	const size_t slash = url.find('/', 7), end = slash == std::string::npos ? url.size() : slash;
	p.host = url.substr(7, end - 7), p.path = slash == std::string::npos ? "/" : url.substr(slash);
	const size_t colon = p.host.find(':');
	if (colon != std::string::npos) p.port = uint16_t(atoi(p.host.c_str() + colon + 1)), p.host.resize(colon);
	p.good = !p.host.empty() && p.port;
	return p;
}
std::wstring wide(const std::string& s) { return std::wstring(s.begin(), s.end()); }

struct Handle { HINTERNET h; ~Handle() { if (h) WinHttpCloseHandle(h); } };
// The answer of the router; code: of HTTP, 0 when nobody answers
std::string ask(const Place& at, const std::string& action, const std::string& body, int& code)
{
	code = 0;
	std::string out;
	Handle session{WinHttpOpen(L"ClairObscure", WINHTTP_ACCESS_TYPE_NO_PROXY, nullptr, nullptr, 0)};
	if (!session.h) return out;
	WinHttpSetTimeouts(session.h, 2000, 2000, 3000, 4000);
	Handle line{WinHttpConnect(session.h, wide(at.host).c_str(), at.port, 0)};
	if (!line.h) return out;
	Handle request{WinHttpOpenRequest(line.h, body.empty() ? L"GET" : L"POST", wide(at.path).c_str(), nullptr, nullptr, nullptr, 0)};
	if (!request.h) return out;
	DWORD never = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
	WinHttpSetOption(request.h, WINHTTP_OPTION_REDIRECT_POLICY, &never, sizeof(never));
	const std::wstring head = body.empty() ? L"" : L"Content-Type: text/xml; charset=\"utf-8\"\r\nSOAPAction: \"" + wide(action) + L"\"\r\n";
	if (!WinHttpSendRequest(request.h, head.empty() ? nullptr : head.c_str(), DWORD(head.size()), body.empty() ? nullptr : (void*)body.data(), DWORD(body.size()), DWORD(body.size()), 0) ||
		!WinHttpReceiveResponse(request.h, nullptr)) return out;
	DWORD status = 0, size = sizeof(status);
	WinHttpQueryHeaders(request.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &size, nullptr);
	code = int(status);
	char part[4096];
	for (DWORD n = 0; out.size() < 512 * 1024 && WinHttpReadData(request.h, part, sizeof(part), &n) && n;) out.append(part, n);
	return out;
}
std::string inside(const std::string& xml, const char* tag, size_t from = 0, size_t to = std::string::npos)
{
	const std::string a = std::string("<") + tag + ">", b = std::string("</") + tag + ">";
	const size_t i = xml.find(a, from);
	if (i == std::string::npos || i >= to) return "";
	const size_t j = xml.find(b, i);
	return j == std::string::npos ? "" : xml.substr(i + a.size(), j - i - a.size());
}

struct Service { Place at; std::string type; };
bool service(const std::string& description, Service& s)
{
	const Place home = parts(description);
	int code;
	if (!home.good) return false;
	const std::string xml = ask(home, "", "", code);
	if (code != 200) return false;
	for (const char* kind : {"WANIPConnection:", "WANPPPConnection:"})
		for (size_t i = 0; (i = xml.find("<service>", i)) != std::string::npos; ++i)
		{
			const size_t end = xml.find("</service>", i);
			s.type = inside(xml, "serviceType", i, end);
			if (s.type.find(kind) == std::string::npos || s.type.size() > 100) continue;
			const std::string url = inside(xml, "controlURL", i, end);
			s.at = home; // the router is talked to where it answered, whatever the page says
			const Place p = parts(url);
			s.at.path = p.good ? p.path : url.empty() || url[0] == '/' ? url : "/" + url;
			if (p.good && p.host == home.host) s.at.port = p.port;
			if (!s.at.path.empty()) return true;
		}
	return false;
}
std::string call(const Service& s, const char* action, const std::string& what, int& code)
{
	return ask(s.at, s.type + "#" + action,
		"<?xml version=\"1.0\"?>\r\n<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\"><s:Body><u:" +
		std::string(action) + " xmlns:u=\"" + s.type + "\">" + what + "</u:" + action + "></s:Body></s:Envelope>\r\n", code);
}

bool at_home(uint32_t ip) // host order
{
	return ip >> 24 == 10 || ip >> 20 == 0xAC1 || ip >> 16 == 0xC0A8 || ip >> 22 == 0x191 || ip >> 24 == 127 || ip >> 16 == 0xA9FE || !ip;
}
// Everybody in the house who calls themselves a gateway
std::vector<std::string> look_around(const Work& w)
{
	std::vector<std::string> found;
	const SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
	if (s == INVALID_SOCKET) return found;
	DWORD wait = 300;
	setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char*)&wait, sizeof(wait));
	sockaddr_in all = {};
	all.sin_family = AF_INET, all.sin_port = htons(1900), all.sin_addr.s_addr = htonl(0xEFFFFFFA);
	std::set<std::string> seen;
	for (int go = 0; go < 9 && !w.stop; ++go)
	{
		if (go % 3 == 0)
			for (const char* kind : {"device:InternetGatewayDevice:1", "device:InternetGatewayDevice:2", "service:WANIPConnection:1"})
			{
				const std::string q = std::string("M-SEARCH * HTTP/1.1\r\nHOST: 239.255.255.250:1900\r\nMAN: \"ssdp:discover\"\r\nMX: 1\r\nST: urn:schemas-upnp-org:") + kind + "\r\n\r\n";
				sendto(s, q.data(), int(q.size()), 0, (sockaddr*)&all, sizeof(all));
			}
		for (;;)
		{
			char text[2048];
			sockaddr_in from = {};
			int length = sizeof(from);
			const int n = recvfrom(s, text, sizeof(text) - 1, 0, (sockaddr*)&from, &length);
			if (n <= 0) break;
			text[n] = 0;
			for (const char* l = text; l; l = strchr(l, '\n'), l = l ? l + 1 : nullptr)
			{
				if (_strnicmp(l, "location:", 9)) continue;
				l += 9;
				while (*l == ' ') ++l;
				const std::string url(l, strcspn(l, "\r\n "));
				char ip[32];
				inet_ntop(AF_INET, &from.sin_addr, ip, sizeof(ip));
				// only a neighbour that speaks for itself
				if (at_home(ntohl(from.sin_addr.s_addr)) && parts(url).host == ip && seen.insert(url).second) found.push_back(url);
			}
		}
		if (!found.empty() && go > 1) break;
	}
	closesocket(s);
	return found;
}
std::string my_address(const Place& router)
{
	std::string out;
	const SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
	sockaddr_in to = {};
	to.sin_family = AF_INET, to.sin_port = htons(router.port);
	inet_pton(AF_INET, router.host.c_str(), &to.sin_addr);
	int length = sizeof(to);
	char ip[32];
	if (!connect(s, (sockaddr*)&to, sizeof(to)) && !getsockname(s, (sockaddr*)&to, &length) && inet_ntop(AF_INET, &to.sin_addr, ip, sizeof(ip))) out = ip;
	closesocket(s);
	return out;
}

void work(std::shared_ptr<Work> w)
{
	const auto say = [&](State s, const std::string& ip = "", uint16_t port = 0) { std::lock_guard<std::mutex> l(w->lock); w->answer = {s, ip, port}; };
	WSADATA wsa;
	WSAStartup(MAKEWORD(2, 2), &wsa);
	Service s;
	bool there = false;
	if (!w->known.empty()) there = service(w->known, s);
	else for (const std::string& url : look_around(*w)) if (!there) there = service(url, s);
	uint16_t outside = 0;
	if (!there) say(State::NoRouter);
	else
	{
		const std::string me = my_address(s.at);
		int code = 0;
		const std::string ip = inside(call(s, "GetExternalIPAddress", "", code), "NewExternalIPAddress");
		in_addr a = {};
		const bool own = inet_pton(AF_INET, ip.c_str(), &a) == 1 && !at_home(ntohl(a.s_addr));
		const auto put = [&](uint16_t port, int seconds) {
			call(s, "AddPortMapping", "<NewRemoteHost></NewRemoteHost><NewExternalPort>" + std::to_string(port) + "</NewExternalPort><NewProtocol>UDP</NewProtocol><NewInternalPort>" +
				std::to_string(w->port) + "</NewInternalPort><NewInternalClient>" + me + "</NewInternalClient><NewEnabled>1</NewEnabled><NewPortMappingDescription>Clair Obscure</NewPortMappingDescription><NewLeaseDuration>" +
				std::to_string(seconds) + "</NewLeaseDuration>", code);
			return code == 200;
		};
		int lease = 3600;
		// Behind a second router the port helps nobody, so it is not opened at all
		if (own && !me.empty()) for (uint16_t i = 0; i < 4 && !outside && !w->stop; ++i)
		{
			const uint16_t port = uint16_t(w->port + i * 7);
			if (put(port, lease)) outside = port;
			else if (put(port, 0)) outside = port, lease = 0; // routers that only know "for ever"
		}
		say(!own ? State::Behind : outside ? State::Open : State::Refused, own ? ip : "", outside);
		if (outside)
		{
			std::unique_lock<std::mutex> l(w->lock);
			while (!w->stop)
				if (!w->wake.wait_for(l, std::chrono::minutes(25), [&] { return w->stop; }) && lease) l.unlock(), put(outside, lease), l.lock();
			l.unlock();
			call(s, "DeletePortMapping", "<NewRemoteHost></NewRemoteHost><NewExternalPort>" + std::to_string(outside) + "</NewExternalPort><NewProtocol>UDP</NewProtocol>", code);
		}
	}
	WSACleanup();
	{ std::lock_guard<std::mutex> l(w->lock); w->done = true; }
	w->wake.notify_all();
}
}

void open(uint16_t port, const char* description)
{
	close();
	now = std::make_shared<Work>();
	now->port = port, now->known = description ? description : "", now->answer.state = State::Asking;
	std::thread(work, now).detach();
}
void close()
{
	if (!now) return;
	std::unique_lock<std::mutex> l(now->lock);
	now->stop = true;
	now->wake.notify_all();
	if (now->answer.state == State::Open) now->wake.wait_for(l, std::chrono::seconds(3), [] { return now->done; });
	l.unlock();
	now.reset();
}
Answer answer()
{
	if (!now) return {};
	std::lock_guard<std::mutex> l(now->lock);
	return now->answer;
}
}
