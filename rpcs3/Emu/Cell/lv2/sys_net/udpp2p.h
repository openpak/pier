#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <optional>
#include <vector>

// Real lv2 UDPP2P framing (firmware 4.93 kernel: send FUN_0015fd68, receive FUN_0016063c,
// ioctl FUN_00160c80). Every DGRAM_P2P datagram on UDP 3658 starts with 0xff, then
// 0x80 | kind (| 0x40 when both vports fit a byte), then the source vport and the destination
// vport, one byte each when compact, else big-endian u16 each. Kind 3 is plain data; 4-6 are
// the keyed (signed or encrypted) variants and 7-10 the kernel's unreachable replies (no vports).
namespace udpp2p
{
	constexpr std::uint8_t kind_plain = 3;

	// lv2 4.93 UDPP2P ioctl commands (group 'P', FUN_00160c80).
	constexpr std::uint32_t ioctl_flush_peers     = 0x200050c8;
	constexpr std::uint32_t ioctl_set_global_key  = 0x802450c9;
	constexpr std::uint32_t ioctl_get_global_key  = 0xc02450ca;
	constexpr std::uint32_t ioctl_add_peer_key    = 0x802450cb;
	constexpr std::uint32_t ioctl_remove_peer_key = 0x802450cc;
	constexpr std::uint32_t ioctl_set_test_param  = 0x801050cd;
	constexpr std::uint32_t ioctl_get_test_param  = 0xc01050ce;
	constexpr std::uint32_t ioctl_set_alias_port  = 0x800250cf;
	constexpr std::uint32_t ioctl_get_alias_port  = 0xc00250d0;

	// Loopback relay framing between VSH and a native game child: "PIRL", peer IPv4 (network
	// order), peer port (network order), then the datagram.
	constexpr std::array<std::uint8_t, 4> relay_magic{'P', 'I', 'R', 'L'};
	constexpr std::size_t relay_header_size = 4 + 4 + 2;

	inline std::vector<std::uint8_t> relay_wrap(std::uint32_t ip_be, std::uint16_t port_be, const std::uint8_t* data, std::size_t size)
	{
		std::vector<std::uint8_t> out(relay_header_size + size);
		std::memcpy(out.data(), relay_magic.data(), relay_magic.size());
		std::memcpy(out.data() + 4, &ip_be, 4);
		std::memcpy(out.data() + 8, &port_be, 2);
		if (size)
			std::memcpy(out.data() + relay_header_size, data, size);
		return out;
	}

	struct relay_header
	{
		std::uint32_t ip_be;
		std::uint16_t port_be;
	};

	inline std::optional<relay_header> relay_parse(const std::uint8_t* data, std::size_t size)
	{
		if (size < relay_header_size || std::memcmp(data, relay_magic.data(), relay_magic.size()) != 0)
			return std::nullopt;
		relay_header out{};
		std::memcpy(&out.ip_be, data + 4, 4);
		std::memcpy(&out.port_be, data + 8, 2);
		return out;
	}

	// True when a PIRL relay datagram arrives from loopback (127.0.0.0/8) or the configured local bind IP.
	inline bool is_local_relay_ipv4(std::uint32_t ip_be, std::uint32_t local_bind_ip_be)
	{
		std::uint8_t first_octet = 0;
		std::memcpy(&first_octet, &ip_be, 1);
		if (first_octet == 127)
			return true;
		return local_bind_ip_be != 0 && ip_be == local_bind_ip_be;
	}

	struct header
	{
		std::uint8_t kind;
		std::uint16_t src_vport;
		std::uint16_t dst_vport;
		std::size_t size;
	};

	inline std::vector<std::uint8_t> frame(std::uint16_t src_vport, std::uint16_t dst_vport, const std::uint8_t* data, std::size_t size)
	{
		const bool compact = src_vport < 0x100 && dst_vport < 0x100;
		const std::size_t head = compact ? 4 : 6;
		std::vector<std::uint8_t> out(head + size);
		out[0] = 0xff;
		out[1] = 0x80 | (compact ? 0x40 : 0) | kind_plain;
		if (compact)
		{
			out[2] = static_cast<std::uint8_t>(src_vport);
			out[3] = static_cast<std::uint8_t>(dst_vport);
		}
		else
		{
			out[2] = src_vport >> 8, out[3] = src_vport & 0xff;
			out[4] = dst_vport >> 8, out[5] = dst_vport & 0xff;
		}
		if (size)
			std::memcpy(out.data() + head, data, size);
		return out;
	}

	// Empty when the datagram is not lv2 UDPP2P (RPCS3's own P2PS/vport-0 framing).
	inline std::optional<header> parse(const std::uint8_t* data, std::size_t size)
	{
		// ponytail: the kernel also accepts bit 7 clear with an explicit u16 length; lv2's own
		// sender always sets bit 7, so that form is treated as foreign framing.
		if (size < 2 || data[0] != 0xff || !(data[1] & 0x80))
			return std::nullopt;

		const std::uint8_t kind = data[1] & 0xf;
		if (kind >= 7 && kind <= 10)
			return header{kind, 0, 0, size};
		if (kind < 3 || kind > 6)
			return std::nullopt;

		if (data[1] & 0x40)
		{
			if (size < 4)
				return std::nullopt;
			return header{kind, data[2], data[3], 4};
		}

		if (size < 6)
			return std::nullopt;
		return header{kind, static_cast<std::uint16_t>(data[2] << 8 | data[3]), static_cast<std::uint16_t>(data[4] << 8 | data[5]), 6};
	}

	// Per-console lv2 UDPP2P kernel state manipulated by group-'P' ioctls (FUN_00160c80).
	class ioctl_state
	{
	public:
		struct peer_entry
		{
			std::uint32_t ipv4_be = 0;
			std::uint16_t port = 0;
			std::uint16_t alias_port = 0;
			std::array<std::uint8_t, 16> key{};
			std::uint32_t refs = 0;
		};

		void flush_peers()
		{
			std::lock_guard lock(m_mutex);
			m_peers.clear();
			m_has_global_key = false;
			m_global_key.fill(0);
		}

		void set_global_key(const std::uint8_t key[16])
		{
			std::lock_guard lock(m_mutex);
			std::memcpy(m_global_key.data(), key, 16);
			m_has_global_key = true;
			// lv2 0x802450c9 also registers a loopback peer entry at 127.0.0.1:3658.
			const std::uint8_t loopback[4] = {127, 0, 0, 1};
			std::uint32_t loopback_be = 0;
			std::memcpy(&loopback_be, loopback, 4);
			add_peer_locked(loopback_be, 3658, 0, key);
		}

		void get_global_key(std::uint8_t out[16]) const
		{
			std::lock_guard lock(m_mutex);
			std::memcpy(out, m_global_key.data(), 16);
		}

		void add_peer(std::uint32_t ipv4_be, std::uint16_t port, std::uint16_t peer_alias, const std::uint8_t key[16])
		{
			std::lock_guard lock(m_mutex);
			add_peer_locked(ipv4_be, port, peer_alias, key);
		}

		// Returns false when no peer context exists for (ipv4_be, port) (lv2 ENOENT).
		bool remove_peer(std::uint32_t ipv4_be, std::uint16_t port, const std::uint8_t key[16])
		{
			std::lock_guard lock(m_mutex);
			for (auto it = m_peers.begin(); it != m_peers.end(); ++it)
			{
				if (it->ipv4_be == ipv4_be && it->port == port)
				{
					if (std::memcmp(it->key.data(), key, 16) == 0)
					{
						if (it->refs <= 1)
							m_peers.erase(it);
						else
							--it->refs;
					}
					return true;
				}
			}
			return false;
		}

		void set_test_param(const std::uint8_t in[16])
		{
			std::lock_guard lock(m_mutex);
			std::memcpy(m_test_param.data(), in, 16);
		}

		void get_test_param(std::uint8_t out[16]) const
		{
			std::lock_guard lock(m_mutex);
			std::memcpy(out, m_test_param.data(), 16);
		}

		void set_alias_port(std::uint16_t port)
		{
			std::lock_guard lock(m_mutex);
			m_alias_port = port;
		}

		std::uint16_t get_alias_port() const
		{
			std::lock_guard lock(m_mutex);
			return m_alias_port;
		}

		std::size_t peer_count() const
		{
			std::lock_guard lock(m_mutex);
			return m_peers.size();
		}

	private:
		void add_peer_locked(std::uint32_t ipv4_be, std::uint16_t port, std::uint16_t peer_alias, const std::uint8_t key[16])
		{
			for (auto& peer : m_peers)
			{
				if (peer.ipv4_be == ipv4_be && peer.port == port)
				{
					if (std::memcmp(peer.key.data(), key, 16) == 0)
					{
						++peer.refs;
					}
					else
					{
						std::memcpy(peer.key.data(), key, 16);
						peer.alias_port = peer_alias;
						peer.refs = 1;
					}
					return;
				}
			}

			peer_entry entry{};
			entry.ipv4_be = ipv4_be;
			entry.port = port;
			entry.alias_port = peer_alias;
			std::memcpy(entry.key.data(), key, 16);
			entry.refs = 1;
			m_peers.push_back(entry);
		}

		mutable std::mutex m_mutex;
		std::uint16_t m_alias_port = 0;
		bool m_has_global_key = false;
		std::array<std::uint8_t, 16> m_global_key{};
		std::array<std::uint8_t, 16> m_test_param{};
		std::vector<peer_entry> m_peers;
	};
} // namespace udpp2p
