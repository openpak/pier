// lv2 UDPP2P framing, child relay framing and ioctl state: golden headers from the 4.93 kernel.
#include "../../rpcs3/Emu/Cell/lv2/sys_net/udpp2p.h"
#include <array>
#include <cstdlib>
#include <cstring>
#include <vector>

void check(bool result) { if (!result) std::abort(); }

int main()
{
	const std::uint8_t body[] = {0xaa, 0xbb};
	// VSH's signaling socket: 3658 vport 0xfffe on both ends, so the 2-byte form.
	auto big = udpp2p::frame(0xfffe, 0xfffe, body, 2);
	check(big == std::vector<std::uint8_t>{0xff, 0x83, 0xff, 0xfe, 0xff, 0xfe, 0xaa, 0xbb});
	auto h = udpp2p::parse(big.data(), big.size());
	check(h && h->kind == 3 && h->src_vport == 0xfffe && h->dst_vport == 0xfffe && h->size == 6);

	// Both vports below 0x100: compact, source first (librudp game socket: vport 1 -> 1).
	auto small = udpp2p::frame(1, 2, body, 2);
	check(small == std::vector<std::uint8_t>{0xff, 0xc3, 0x01, 0x02, 0xaa, 0xbb});
	h = udpp2p::parse(small.data(), small.size());
	check(h && h->src_vport == 1 && h->dst_vport == 2 && h->size == 4);

	// Mixed vport (< 0x100 and >= 0x100): must use full 6-byte form.
	auto mixed = udpp2p::frame(1, 0x0100, body, 2);
	check(mixed == std::vector<std::uint8_t>{0xff, 0x83, 0x00, 0x01, 0x01, 0x00, 0xaa, 0xbb});
	h = udpp2p::parse(mixed.data(), mixed.size());
	check(h && h->kind == 3 && h->src_vport == 1 && h->dst_vport == 0x0100 && h->size == 6);

	// A keyed kind parses (so it can be dropped), an unreachable reply has no vports.
	const std::uint8_t keyed[] = {0xff, 0xc4, 1, 1}, unreach[] = {0xff, 0x87};
	check(udpp2p::parse(keyed, 4)->kind == 4);
	check(udpp2p::parse(unreach, 2)->kind == 7);

	// RPCS3's own framing (little-endian vports) and truncated headers are not UDPP2P.
	const std::uint8_t rpcs3[] = {0x01, 0x00, 0x01, 0x00, 0x01, 0x00}, cut[] = {0xff, 0x83, 0xff};
	check(!udpp2p::parse(rpcs3, 6));
	check(!udpp2p::parse(cut, 3));
	check(!udpp2p::parse(small.data(), 1));

	// Loopback relay framing between VSH and a native game child.
	auto hello = udpp2p::relay_wrap(0, 0, nullptr, 0);
	check(hello.size() == udpp2p::relay_header_size);
	auto rh = udpp2p::relay_parse(hello.data(), hello.size());
	check(rh && rh->ip_be == 0 && rh->port_be == 0);

	const std::uint32_t ip_be = 0x0b00570a; // 10.87.0.11 in network byte order
	const std::uint16_t port_be = 0x4a0e;   // 3658 in network byte order
	auto relayed = udpp2p::relay_wrap(ip_be, port_be, small.data(), small.size());
	check(relayed.size() == udpp2p::relay_header_size + small.size());
	rh = udpp2p::relay_parse(relayed.data(), relayed.size());
	check(rh && rh->ip_be == ip_be && rh->port_be == port_be);
	check(std::memcmp(relayed.data() + udpp2p::relay_header_size, small.data(), small.size()) == 0);
	check(!udpp2p::relay_parse(small.data(), small.size()));
	check(!udpp2p::relay_parse(hello.data(), udpp2p::relay_header_size - 1));

	// lv2 UDPP2P ioctl state (alias port, global key, refcounted peers, test params, flush).
	udpp2p::ioctl_state state;
	check(state.get_alias_port() == 0);
	state.set_alias_port(3658);
	check(state.get_alias_port() == 3658);

	const std::array<std::uint8_t, 16> key1{1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
	const std::array<std::uint8_t, 16> key2{16, 15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1};
	std::array<std::uint8_t, 16> out{};

	state.set_global_key(key1.data());
	state.get_global_key(out.data());
	check(out == key1);
	check(state.peer_count() == 1); // 127.0.0.1:3658 loopback peer registered by 0x802450c9

	// Refcounted peer add/remove and ENOENT on unknown peer.
	check(!state.remove_peer(ip_be, 3658, key2.data()));
	state.add_peer(ip_be, 3658, 0, key2.data());
	state.add_peer(ip_be, 3658, 0, key2.data());
	check(state.peer_count() == 2);
	check(state.remove_peer(ip_be, 3658, key2.data())); // refs 2 -> 1
	check(state.peer_count() == 2);
	check(state.remove_peer(ip_be, 3658, key2.data())); // refs 1 -> erased
	check(state.peer_count() == 1);
	check(!state.remove_peer(ip_be, 3658, key2.data()));

	// Test params round-trip.
	state.set_test_param(key2.data());
	state.get_test_param(out.data());
	check(out == key2);

	// Flush clears all peers and global key.
	state.flush_peers();
	check(state.peer_count() == 0);
	state.get_global_key(out.data());
	check(out == std::array<std::uint8_t, 16>{});
}
