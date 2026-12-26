#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <mstcpip.h>
#include <bcrypt.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>
#include <thread>
#include "GammaLink.h"
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "bcrypt.lib")

#ifndef SIO_UDP_CONNRESET
#define SIO_UDP_CONNRESET _WSAIOW(IOC_VENDOR, 12)
#endif

namespace GammaLink
{
using Bytes = std::vector<uint8_t>;
using Clock = std::chrono::steady_clock;

enum : uint32_t { Version = 1, Piece = 1100, Silence = 15000, Window = 512, Largest = 64u << 20 };
enum : uint8_t { Hello = 1, Welcome, Data, Bye };
enum : uint8_t { Sure = 1, SureEnd = 2, Loose = 3 };

static uint32_t now()
{
	static const auto start = Clock::now();
	return uint32_t(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count()) + 1;
}
static void chance(void* to, size_t size) { BCryptGenRandom(nullptr, PUCHAR(to), ULONG(size), BCRYPT_USE_SYSTEM_PREFERRED_RNG); }

struct Writer
{
	Bytes& to;
	template <class T> void put(const T& v) { const auto* p = reinterpret_cast<const uint8_t*>(&v); to.insert(to.end(), p, p + sizeof(T)); }
	void put(const void* p, size_t n) { to.insert(to.end(), static_cast<const uint8_t*>(p), static_cast<const uint8_t*>(p) + n); }
};
struct Reader
{
	const uint8_t* at; size_t left; bool good = true;
	template <class T> T get() { T v{}; if (left < sizeof(T)) { good = false; left = 0; return v; } memcpy(&v, at, sizeof(T)); at += sizeof(T); left -= sizeof(T); return v; }
	const uint8_t* get(size_t n) { if (left < n) { good = false; left = 0; return nullptr; } const uint8_t* p = at; at += n; left -= n; return p; }
};

// AES-GCM: what was not made with the key does not open
class Cipher
{
	BCRYPT_ALG_HANDLE kind = nullptr;
	BCRYPT_KEY_HANDLE key = nullptr;
public:
	~Cipher() { clear(); }
	void clear()
	{
		if (key) BCryptDestroyKey(key);
		if (kind) BCryptCloseAlgorithmProvider(kind, 0);
		key = nullptr, kind = nullptr;
	}
	bool set(const Key& k)
	{
		clear();
		if (BCryptOpenAlgorithmProvider(&kind, BCRYPT_AES_ALGORITHM, nullptr, 0) < 0) return false;
		if (BCryptSetProperty(kind, BCRYPT_CHAINING_MODE, PUCHAR(BCRYPT_CHAIN_MODE_GCM), sizeof(BCRYPT_CHAIN_MODE_GCM), 0) < 0) return false;
		return BCryptGenerateSymmetricKey(kind, &key, nullptr, 0, PUCHAR(k.bytes), sizeof(k.bytes), 0) >= 0;
	}
	bool run(bool close, const uint8_t* nonce, const uint8_t* from, size_t size, uint8_t* to, uint8_t* tag)
	{
		BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO info;
		BCRYPT_INIT_AUTH_MODE_INFO(info);
		info.pbNonce = PUCHAR(nonce), info.cbNonce = 12;
		info.pbTag = tag, info.cbTag = 16;
		ULONG done = 0;
		return (close ? BCryptEncrypt(key, PUCHAR(from), ULONG(size), &info, nullptr, 0, to, ULONG(size), &done, 0)
		              : BCryptDecrypt(key, PUCHAR(from), ULONG(size), &info, nullptr, 0, to, ULONG(size), &done, 0)) >= 0;
	}
};

struct Part { uint32_t number; uint8_t kind; Bytes data; uint32_t sent = 0; uint32_t times = 0; };

struct Peer
{
	uint32_t id = 0;
	Address at;
	uint64_t salt = 0;      // of the other side: one game that was started once
	uint32_t newest = 0;    // guard against packets that somebody repeats
	uint64_t seen = 0;
	bool ready = false;     // answered with our salt, so it is not a repeated hello
	uint32_t heard = 0, spoke = 0;
	float ping = 100, jitter = 50;
	uint32_t echo = 0, echoAt = 0;
	// reliable, out
	uint32_t next = 0;
	std::deque<Part> out;
	size_t bytes = 0;
	float window = 32;
	uint32_t slowed = 0;
	// reliable, in
	uint32_t expect = 0;
	std::map<uint32_t, Part> early;
	Bytes whole;
	bool owes = false;      // an acknowledgement
	// loose
	uint32_t looseNext = 0;
	std::map<uint32_t, std::map<uint16_t, Bytes>> loose; // long ones that have not come whole yet
	std::deque<Bytes> looseOut;
};

struct Line::Inside
{
	mutable std::mutex guard;
	std::thread worker;
	std::atomic<bool> stop{false};
	SOCKET s = INVALID_SOCKET;
	Cipher cipher;
	uint64_t salt = 0;
	uint32_t counter = 0;
	bool master = false;
	uint16_t bound = 0;
	uint32_t most = 29, lastId = 0, asked = 0, started = 0;
	Invite where;
	std::vector<std::unique_ptr<Peer>> peers;
	std::deque<Event> events;
	Weather bad;
	std::multimap<uint32_t, std::pair<Address, Bytes>> delayed;

	bool open(uint16_t port, const Key& key)
	{
		WSADATA wsa;
		if (WSAStartup(MAKEWORD(2, 2), &wsa)) return false;
		s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
		if (s == INVALID_SOCKET || !cipher.set(key)) { shut(); return false; }
		BOOL no = FALSE; DWORD got = 0; u_long quiet = 1; int size = 1 << 20;
		WSAIoctl(s, SIO_UDP_CONNRESET, &no, sizeof(no), nullptr, 0, &got, nullptr, nullptr);
		ioctlsocket(s, FIONBIO, &quiet);
		setsockopt(s, SOL_SOCKET, SO_RCVBUF, (const char*)&size, sizeof(size));
		setsockopt(s, SOL_SOCKET, SO_SNDBUF, (const char*)&size, sizeof(size));
		sockaddr_in me = {};
		me.sin_family = AF_INET, me.sin_port = htons(port);
		int length = sizeof(me);
		if (bind(s, (sockaddr*)&me, sizeof(me)) || getsockname(s, (sockaddr*)&me, &length)) { shut(); return false; }
		bound = ntohs(me.sin_port);
		chance(&salt, sizeof(salt));
		counter = 0, stop = false, started = now();
		worker = std::thread([this] { work(); });
		return true;
	}

	void shut()
	{
		stop = true;
		if (worker.joinable()) worker.join();
		if (s != INVALID_SOCKET) { closesocket(s); s = INVALID_SOCKET; }
		WSACleanup();
		peers.clear(), events.clear(), delayed.clear();
		cipher.clear();
		bound = 0;
	}

	void raw(const Address& to, const Bytes& data)
	{
		sockaddr_in a = {};
		a.sin_family = AF_INET, a.sin_addr.s_addr = to.ip, a.sin_port = to.port;
		sendto(s, (const char*)data.data(), int(data.size()), 0, (sockaddr*)&a, sizeof(a));
	}

	void seal(const Address& to, const Bytes& plain)
	{
		Bytes data(12 + plain.size() + 16);
		memcpy(&data[0], &salt, 8);
		++counter;
		memcpy(&data[8], &counter, 4);
		if (!cipher.run(true, &data[0], plain.data(), plain.size(), &data[12], &data[12 + plain.size()])) return;
		if (bad.loss > 0 || bad.twice > 0 || bad.late)
		{
			auto roll = [] { return float(rand()) / RAND_MAX; };
			for (int n = roll() < bad.twice ? 2 : 1; n; --n)
				if (roll() >= bad.loss) delayed.emplace(now() + (bad.late ? rand() % bad.late : 0), std::make_pair(to, data));
			return;
		}
		raw(to, data);
	}

	void begin(Bytes& plain, uint8_t kind) { plain.clear(); Writer{plain}.put(kind); }

	Peer* add(const Address& at, uint64_t theirs)
	{
		peers.push_back(std::make_unique<Peer>());
		Peer& p = *peers.back();
		p.id = ++lastId, p.at = at, p.salt = theirs, p.heard = now();
		return &p;
	}

	void lose(Peer& p)
	{
		if (p.ready) events.push_back({What::Left, p.id, {}});
		p.id = 0;
	}

	bool fresh(Peer& p, uint32_t number)
	{
		if (number > p.newest)
		{
			const uint32_t step = number - p.newest;
			p.seen = step >= 64 ? 0 : p.seen << step;
			p.seen |= 1, p.newest = number;
			return true;
		}
		const uint32_t back = p.newest - number;
		if (back >= 64 || (p.seen & (uint64_t(1) << back))) return false;
		p.seen |= uint64_t(1) << back;
		return true;
	}

	void flush(Peer& p, uint32_t t, bool ack)
	{
		const uint32_t wait = uint32_t(p.ping + 4 * p.jitter) + 25;
		Bytes plain;
		uint32_t flying = 0;
		auto head = [&]
		{
			begin(plain, Data);
			Writer w{plain};
			w.put(p.salt), w.put(t), w.put(p.echo), w.put(uint16_t(p.echo ? std::min(t - p.echoAt, 65535u) : 0)), w.put(p.expect);
			uint64_t have = 0;
			for (const auto& e : p.early) if (e.first - p.expect - 1 < 64) have |= uint64_t(1) << (e.first - p.expect - 1);
			w.put(have);
		};
		auto part = [&](uint8_t kind, uint32_t number, const Bytes& data)
		{
			if (plain.size() + data.size() + 7 > 1300) { seal(p.at, plain); head(); }
			Writer w{plain};
			w.put(kind), w.put(number), w.put(uint16_t(data.size())), w.put(data.data(), data.size());
		};
		head();
		const size_t empty = plain.size();
		bool said = false;
		for (Part& q : p.out)
		{
			if (flying >= uint32_t(p.window)) break;
			++flying;
			if (q.sent && t - q.sent < wait) continue;
			if (q.sent && t - p.slowed > wait) p.window = std::max(8.f, p.window * .7f), p.slowed = t; // the line is full
			q.sent = t, ++q.times;
			part(q.kind, q.number, q.data);
			said = true;
		}
		for (const Bytes& q : p.looseOut) part(Loose, 0, q), said = true;
		p.looseOut.clear();
		if (said || ack || p.owes || t - p.spoke > 250)
		{
			if (plain.size() >= empty) seal(p.at, plain);
			p.spoke = t, p.owes = false;
		}
	}

	void done(Peer& p, uint32_t number)
	{
		for (auto i = p.out.begin(); i != p.out.end() && i->number <= number; ++i)
			if (i->number == number)
			{
				p.bytes -= i->data.size();
				p.out.erase(i);
				p.window = std::min(float(Window), p.window + (p.window < 128 ? 1.f : 1.f / p.window * 8));
				return;
			}
	}

	void loose(Peer& p, Reader r)
	{
		const uint32_t id = r.get<uint32_t>();
		const uint16_t n = r.get<uint16_t>(), of = r.get<uint16_t>();
		if (!r.good || !of || n >= of) return;
		if (of == 1) { events.push_back({What::Message, p.id, Bytes(r.at, r.at + r.left)}); return; }
		auto& parts = p.loose[id];
		parts[n].assign(r.at, r.at + r.left);
		if (parts.size() < of)
		{
			if (p.loose.size() > 16) p.loose.erase(p.loose.begin());
			return;
		}
		Bytes all;
		for (auto& e : parts) all.insert(all.end(), e.second.begin(), e.second.end());
		p.loose.erase(id);
		events.push_back({What::Message, p.id, std::move(all)});
	}

	void whole(Peer& p, const Part& q)
	{
		p.whole.insert(p.whole.end(), q.data.begin(), q.data.end());
		if (p.whole.size() > Largest) { lose(p); return; }
		if (q.kind != SureEnd) return;
		events.push_back({What::Message, p.id, std::move(p.whole)});
		p.whole = {};
	}

	void hear(const Address& from, const uint8_t* data, size_t size)
	{
		if (size < 12 + 1 + 16) return;
		Bytes plain(size - 28);
		uint8_t tag[16];
		memcpy(tag, data + size - 16, 16);
		if (!cipher.run(false, data, data + 12, plain.size(), plain.data(), tag)) return;
		uint64_t theirs; uint32_t number;
		memcpy(&theirs, data, 8), memcpy(&number, data + 8, 4);
		if (theirs == salt) return;
		Peer* p = nullptr;
		for (auto& e : peers) if (e->id && e->salt == theirs) p = e.get();
		Reader r{plain.data(), plain.size()};
		const uint8_t kind = r.get<uint8_t>();
		const uint32_t t = now();
		if (kind == Hello && master)
		{
			if (r.get<uint32_t>() != Version || !r.good) return;
			if (!p)
			{
				uint32_t living = 0;
				for (auto& e : peers) living += e->id != 0;
				if (living >= most) return;
				p = add(from, theirs);
			}
			Bytes answer;
			begin(answer, Welcome);
			Writer{answer}.put(theirs);
			seal(from, answer);
			return;
		}
		if (kind == Welcome && !master)
		{
			if (r.get<uint64_t>() != salt || !r.good || !peers.empty()) return;
			p = add(from, theirs);
			p->ready = true, p->newest = number;
			events.push_back({What::Joined, p->id, {}});
			flush(*p, t, true);
			return;
		}
		if (!p || !fresh(*p, number)) return;
		if (kind == Bye) { if (r.get<uint64_t>() == salt) lose(*p); return; }
		if (kind != Data || r.get<uint64_t>() != salt) return;
		const uint32_t sent = r.get<uint32_t>(), echo = r.get<uint32_t>();
		const uint16_t held = r.get<uint16_t>();
		const uint32_t have = r.get<uint32_t>();
		uint64_t more = r.get<uint64_t>();
		if (!r.good) return;
		if (!p->ready) p->ready = true, events.push_back({What::Joined, p->id, {}});
		p->heard = t, p->at = from; // a friend may come to another address in the middle of the game
		p->echo = sent, p->echoAt = t;
		if (echo && t - echo < 60000)
		{
			const float way = std::max(0.f, float(t - echo) - held);
			p->jitter += (std::abs(way - p->ping) - p->jitter) * .15f, p->ping += (way - p->ping) * .1f;
		}
		while (!p->out.empty() && p->out.front().number < have) done(*p, p->out.front().number);
		for (uint32_t i = 0; more; ++i, more >>= 1) if (more & 1) done(*p, have + 1 + i);
		while (r.good && r.left)
		{
			const uint8_t what = r.get<uint8_t>();
			const uint32_t n = r.get<uint32_t>();
			const uint16_t length = r.get<uint16_t>();
			const uint8_t* body = r.get(length);
			if (!r.good || !p->id) return;
			if (what == Loose) { loose(*p, Reader{body, length}); continue; }
			if (what != Sure && what != SureEnd) return;
			p->owes = true;
			if (n < p->expect || n - p->expect > Window * 2 || p->early.count(n)) continue;
			p->early[n] = Part{n, what, Bytes(body, body + length)};
			while (p->id && !p->early.empty() && p->early.begin()->first == p->expect)
			{
				whole(*p, p->early.begin()->second);
				p->early.erase(p->early.begin());
				++p->expect;
			}
		}
	}

	void work()
	{
		uint8_t buffer[2048];
		while (!stop)
		{
			fd_set set;
			FD_ZERO(&set);
			FD_SET(s, &set);
			timeval pause = {0, 4000};
			select(0, &set, nullptr, nullptr, &pause);
			std::lock_guard<std::mutex> lock(guard);
			for (int i = 0; i < 2000; ++i)
			{
				sockaddr_in a = {};
				int length = sizeof(a);
				const int size = recvfrom(s, (char*)buffer, sizeof(buffer), 0, (sockaddr*)&a, &length);
				if (size <= 0) break;
				hear({a.sin_addr.s_addr, a.sin_port}, buffer, size_t(size));
			}
			const uint32_t t = now();
			while (!delayed.empty() && delayed.begin()->first <= t) { raw(delayed.begin()->second.first, delayed.begin()->second.second); delayed.erase(delayed.begin()); }
			if (!master && peers.empty() && t - asked > 300)
			{
				asked = t;
				Bytes hello;
				begin(hello, Hello);
				Writer{hello}.put(uint32_t(Version));
				if (where.home.ip) seal(where.home, hello);
				if (where.wide.ip && (where.wide.ip != where.home.ip || where.wide.port != where.home.port)) seal(where.wide, hello);
				if (t - started > Silence) { started = t; events.push_back({What::Left, 0, {}}); } // nobody answers
			}
			for (auto& p : peers)
			{
				if (!p->id) continue;
				if (t - p->heard > (p->ready ? Silence : 5000u)) { lose(*p); continue; }
				if (p->ready) flush(*p, t, false);
			}
			peers.erase(std::remove_if(peers.begin(), peers.end(), [](const auto& p) { return !p->id; }), peers.end());
		}
		std::lock_guard<std::mutex> lock(guard);
		for (auto& p : peers) if (p->id)
		{
			Bytes bye;
			begin(bye, Bye);
			Writer{bye}.put(p->salt);
			for (int i = 0; i < 3; ++i) { seal(p->at, bye); }
		}
		for (auto& e : delayed) raw(e.second.first, e.second.second);
	}

	void say(Peer& p, const uint8_t* data, size_t size, bool reliable)
	{
		if (!p.ready) return;
		if (reliable)
		{
			size_t at = 0;
			do
			{
				const size_t n = std::min<size_t>(Piece, size - at);
				p.out.push_back({p.next++, uint8_t(at + n == size ? SureEnd : Sure), Bytes(data + at, data + at + n)});
				p.bytes += n, at += n;
			}
			while (at < size);
			return;
		}
		const size_t of = std::max<size_t>(1, (size + Piece - 1) / Piece);
		if (of > 60000) return;
		const uint32_t id = ++p.looseNext;
		for (size_t n = 0; n < of; ++n)
		{
			Bytes part;
			Writer w{part};
			w.put(id), w.put(uint16_t(n)), w.put(uint16_t(of)), w.put(data + n * Piece, std::min<size_t>(Piece, size - n * Piece));
			p.looseOut.push_back(std::move(part));
		}
	}
};

Line::Line() : in(new Inside) {}
Line::~Line() { close(); }
bool Line::host(uint16_t port, const Key& key, uint32_t most)
{
	close();
	in->master = true, in->most = most;
	return in->open(port, key);
}
bool Line::join(const Invite& where)
{
	close();
	in->master = false, in->where = where, in->asked = 0;
	return in->open(0, where.key);
}
void Line::close() { if (open()) in->shut(); }
bool Line::open() const { return in->s != INVALID_SOCKET; }
bool Line::hosting() const { return open() && in->master; }
uint16_t Line::port() const { return in->bound; }
void Line::send(uint32_t peer, const void* data, size_t size, bool reliable)
{
	std::lock_guard<std::mutex> lock(in->guard);
	for (auto& p : in->peers) if (p->id && (!peer || p->id == peer)) in->say(*p, static_cast<const uint8_t*>(data), size, reliable);
}
void Line::poll(const std::function<void(Event&)>& take)
{
	std::deque<Event> now;
	{
		std::lock_guard<std::mutex> lock(in->guard);
		now.swap(in->events);
	}
	for (Event& e : now) take(e);
}
uint32_t Line::ping(uint32_t peer) const
{
	std::lock_guard<std::mutex> lock(in->guard);
	for (auto& p : in->peers) if (p->id == peer) return uint32_t(p->ping);
	return 0;
}
size_t Line::waiting(uint32_t peer) const
{
	std::lock_guard<std::mutex> lock(in->guard);
	for (auto& p : in->peers) if (p->id == peer) return p->bytes;
	return 0;
}
void Line::drop(uint32_t peer)
{
	std::lock_guard<std::mutex> lock(in->guard);
	for (auto& p : in->peers) if (p->id == peer)
	{
		Bytes bye;
		in->begin(bye, Bye);
		Writer{bye}.put(p->salt);
		in->seal(p->at, bye);
		in->lose(*p);
	}
}
void Line::weather(const Weather& w) { std::lock_guard<std::mutex> lock(in->guard); in->bad = w; }

Key fresh_key() { Key k; chance(k.bytes, sizeof(k.bytes)); return k; }

Address home_address() // the one this computer would use to go outside; nothing is sent
{
	Address a;
	WSADATA wsa;
	if (WSAStartup(MAKEWORD(2, 2), &wsa)) return a;
	const SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
	sockaddr_in to = {};
	to.sin_family = AF_INET, to.sin_port = htons(9), to.sin_addr.s_addr = htonl(0xC0000201); // 192.0.2.1, an address for documents
	int length = sizeof(to);
	if (s != INVALID_SOCKET && !connect(s, (sockaddr*)&to, sizeof(to)) && !getsockname(s, (sockaddr*)&to, &length)) a.ip = to.sin_addr.s_addr;
	if (s != INVALID_SOCKET) closesocket(s);
	WSACleanup();
	return a;
}

static const char letters[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789"; // without those that look alike
std::string Invite::text() const
{
	Bytes b;
	Writer w{b};
	w.put(wide.ip), w.put(wide.port), w.put(home.ip), w.put(home.port), w.put(key.bytes, 16);
	uint8_t sum = 0x5A;
	for (uint8_t c : b) sum = uint8_t((sum << 1 | sum >> 7) ^ c);
	b.push_back(sum);
	std::string out;
	uint32_t have = 0, bits = 0;
	for (uint8_t c : b)
		for (have = have << 8 | c, bits += 8; bits >= 5; bits -= 5) out += letters[have >> (bits - 5) & 31];
	if (bits) out += letters[have << (5 - bits) & 31];
	return out;
}
bool Invite::read(const char* text)
{
	Bytes b;
	uint32_t have = 0, bits = 0;
	for (; text && *text; ++text)
	{
		const char c = *text >= 'a' && *text <= 'z' ? char(*text - 32) : *text;
		if (c == '-' || c == ' ' || c == '\r' || c == '\n' || c == '\t') continue;
		const char* at = strchr(letters, c);
		if (!at) return false;
		have = have << 5 | uint32_t(at - letters), bits += 5;
		if (bits >= 8) b.push_back(uint8_t(have >> (bits - 8))), bits -= 8;
	}
	if (b.size() != 29) return false;
	uint8_t sum = 0x5A;
	for (size_t i = 0; i < 28; ++i) sum = uint8_t((sum << 1 | sum >> 7) ^ b[i]);
	if (sum != b[28]) return false;
	Reader r{b.data(), 28};
	wide.ip = r.get<uint32_t>(), wide.port = r.get<uint16_t>(), home.ip = r.get<uint32_t>(), home.port = r.get<uint16_t>();
	memcpy(key.bytes, r.get(16), 16);
	return true;
}
}
