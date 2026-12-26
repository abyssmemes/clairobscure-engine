#pragma once
// The line between the games of friends: UDP with a key. Knows nothing about the game.
// Reliable messages come always and in order, the others are quick, may be lost or come in another order. Whoever has no key is not heard at all.
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace GammaLink
{
struct Key { uint8_t bytes[16] = {}; };
struct Address { uint32_t ip = 0; uint16_t port = 0; }; // as the network writes them

// What is sent to a friend: where to come and the key
struct Invite
{
	Address wide, home; // the address for the whole world and the one inside the house
	Key key;
	std::string text() const;
	bool read(const char* text);
};

enum class What { Joined, Left, Message };
struct Event { What what; uint32_t peer; std::vector<uint8_t> data; };

struct Weather { float loss = 0, twice = 0; uint32_t late = 0; }; // a bad line, for checks only

class Line
{
public:
	Line();
	~Line();
	bool host(uint16_t port, const Key& key, uint32_t most = 29); // port 0: any free one, most: guests
	bool join(const Invite& where);
	void close();
	bool open() const;
	bool hosting() const;
	uint16_t port() const;
	void send(uint32_t peer, const void* data, size_t size, bool reliable); // peer 0: everybody
	void poll(const std::function<void(Event&)>& take); // in the thread of the game
	uint32_t ping(uint32_t peer) const; // ms
	size_t waiting(uint32_t peer) const; // bytes of reliable messages that have not arrived yet
	void drop(uint32_t peer);
	void weather(const Weather& w);

private:
	struct Inside;
	std::unique_ptr<Inside> in;
};

Key fresh_key();
Address home_address();
}
