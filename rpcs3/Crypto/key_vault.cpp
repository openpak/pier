#include "utils.h"
#include "aes.h"
#include "key_vault.h"
#include "util/logs.hpp"

#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

LOG_CHANNEL(key_vault_log, "KEY_VAULT");

u8 SC_ISO_SERIES_KEY_1[PASSPHRASE_KEY_LEN]{};
u8 SC_ISO_SERIES_KEY_2[PASSPHRASE_KEY_LEN]{};
u8 SC_KEY_FOR_MASTER_1[PASSPHRASE_KEY_LEN]{};
u8 SC_KEY_FOR_MASTER_2[PASSPHRASE_KEY_LEN]{};
u8 SC_ISO_SERIES_INTERNAL_KEY_1[PASSPHRASE_KEY_LEN]{};
u8 SC_ISO_SERIES_INTERNAL_KEY_2[PASSPHRASE_KEY_LEN]{};
u8 SC_ISO_SERIES_INTERNAL_KEY_3[PASSPHRASE_KEY_LEN]{};
u8 PKG_AES_KEY_IDU[0x10]{};
u8 PKG_AES_KEY[0x10]{};
u8 PKG_AES_KEY2[0x10]{};
u8 PKG_AES_KEY_VITA_1[0x10]{};
u8 PKG_AES_KEY_VITA_2[0x10]{};
u8 PKG_AES_KEY_VITA_3[0x10]{};
u8 NP_IDPS[0x10]{};
u8 NP_KLIC_FREE[0x10]{};
u8 NP_OMAC_KEY_2[0x10]{};
u8 NP_OMAC_KEY_3[0x10]{};
u8 NP_KLIC_KEY[0x10]{};
u8 NP_RIF_KEY[0x10]{};
u8 NP_PSP_KEY_1[0x10]{};
u8 NP_PSP_KEY_2[0x10]{};
u8 NP_PSX_KEY[0x10]{};
u8 RAP_KEY[0x10]{};
u8 RAP_PBOX[0x10]{};
u8 RAP_E1[0x10]{};
u8 RAP_E2[0x10]{};
u8 SDAT_KEY[0x10]{};
u8 EDAT_KEY_0[0x10]{};
u8 EDAT_HASH_0[0x10]{};
u8 EDAT_KEY_1[0x10]{};
u8 EDAT_HASH_1[0x10]{};
u8 EDAT_IV[0x10]{};
u8 VSH_CURVE_P[0x14]{};
u8 VSH_CURVE_A[0x14]{};
u8 VSH_CURVE_B[0x14]{};
u8 VSH_CURVE_N[0x15]{};
u8 VSH_CURVE_GX[0x14]{};
u8 VSH_CURVE_GY[0x14]{};
u8 VSH_PUB[0x28]{};
u8 SCEPKG_RIV[0x10]{};
u8 SCEPKG_ERK[0x20]{};
u8 PUP_KEY[0x40]{};

namespace
{
	struct ExternalSelfEntry
	{
		u64 ver_start{};
		u64 ver_end{};
		u16 rev{};
		u32 type{};
		std::string erk;
		std::string riv;
		std::string pub;
		std::string priv;
		u32 ct{};
	};

	std::vector<ExternalSelfEntry> s_external_self_keys;
	std::once_flag s_keys_once;
	bool s_keys_loaded = false;

	std::string trim_copy(std::string_view sv)
	{
		const auto first = sv.find_first_not_of(" \t\r\n");
		if (first == std::string_view::npos) return {};
		const auto last = sv.find_last_not_of(" \t\r\n");
		return std::string(sv.substr(first, last - first + 1));
	}

	u32 parse_self_type(std::string_view sv)
	{
		if (sv == "LV0" || sv == "KEY_LV0") return KEY_LV0;
		if (sv == "LV1" || sv == "KEY_LV1") return KEY_LV1;
		if (sv == "LV2" || sv == "KEY_LV2") return KEY_LV2;
		if (sv == "APP" || sv == "KEY_APP") return KEY_APP;
		if (sv == "ISO" || sv == "KEY_ISO") return KEY_ISO;
		if (sv == "LDR" || sv == "KEY_LDR") return KEY_LDR;
		if (sv == "UNK7" || sv == "KEY_UNK7") return KEY_UNK7;
		if (sv == "NPDRM" || sv == "KEY_NPDRM") return KEY_NPDRM;
		return static_cast<u32>(std::strtoul(std::string(sv).c_str(), nullptr, 0));
	}

	bool assign_named_array(std::string_view name, std::string_view hex)
	{
		struct Entry { std::string_view name; u8* ptr; usz len; };
		static const Entry table[] = {
			{"SC_ISO_SERIES_KEY_1", SC_ISO_SERIES_KEY_1, sizeof(SC_ISO_SERIES_KEY_1)},
			{"SC_ISO_SERIES_KEY_2", SC_ISO_SERIES_KEY_2, sizeof(SC_ISO_SERIES_KEY_2)},
			{"SC_KEY_FOR_MASTER_1", SC_KEY_FOR_MASTER_1, sizeof(SC_KEY_FOR_MASTER_1)},
			{"SC_KEY_FOR_MASTER_2", SC_KEY_FOR_MASTER_2, sizeof(SC_KEY_FOR_MASTER_2)},
			{"SC_ISO_SERIES_INTERNAL_KEY_1", SC_ISO_SERIES_INTERNAL_KEY_1, sizeof(SC_ISO_SERIES_INTERNAL_KEY_1)},
			{"SC_ISO_SERIES_INTERNAL_KEY_2", SC_ISO_SERIES_INTERNAL_KEY_2, sizeof(SC_ISO_SERIES_INTERNAL_KEY_2)},
			{"SC_ISO_SERIES_INTERNAL_KEY_3", SC_ISO_SERIES_INTERNAL_KEY_3, sizeof(SC_ISO_SERIES_INTERNAL_KEY_3)},
			{"PKG_AES_KEY_IDU", PKG_AES_KEY_IDU, sizeof(PKG_AES_KEY_IDU)},
			{"PKG_AES_KEY", PKG_AES_KEY, sizeof(PKG_AES_KEY)},
			{"PKG_AES_KEY2", PKG_AES_KEY2, sizeof(PKG_AES_KEY2)},
			{"PKG_AES_KEY_VITA_1", PKG_AES_KEY_VITA_1, sizeof(PKG_AES_KEY_VITA_1)},
			{"PKG_AES_KEY_VITA_2", PKG_AES_KEY_VITA_2, sizeof(PKG_AES_KEY_VITA_2)},
			{"PKG_AES_KEY_VITA_3", PKG_AES_KEY_VITA_3, sizeof(PKG_AES_KEY_VITA_3)},
			{"NP_IDPS", NP_IDPS, sizeof(NP_IDPS)},
			{"NP_KLIC_FREE", NP_KLIC_FREE, sizeof(NP_KLIC_FREE)},
			{"NP_OMAC_KEY_2", NP_OMAC_KEY_2, sizeof(NP_OMAC_KEY_2)},
			{"NP_OMAC_KEY_3", NP_OMAC_KEY_3, sizeof(NP_OMAC_KEY_3)},
			{"NP_KLIC_KEY", NP_KLIC_KEY, sizeof(NP_KLIC_KEY)},
			{"NP_RIF_KEY", NP_RIF_KEY, sizeof(NP_RIF_KEY)},
			{"NP_PSP_KEY_1", NP_PSP_KEY_1, sizeof(NP_PSP_KEY_1)},
			{"NP_PSP_KEY_2", NP_PSP_KEY_2, sizeof(NP_PSP_KEY_2)},
			{"NP_PSX_KEY", NP_PSX_KEY, sizeof(NP_PSX_KEY)},
			{"RAP_KEY", RAP_KEY, sizeof(RAP_KEY)},
			{"RAP_PBOX", RAP_PBOX, sizeof(RAP_PBOX)},
			{"RAP_E1", RAP_E1, sizeof(RAP_E1)},
			{"RAP_E2", RAP_E2, sizeof(RAP_E2)},
			{"SDAT_KEY", SDAT_KEY, sizeof(SDAT_KEY)},
			{"EDAT_KEY_0", EDAT_KEY_0, sizeof(EDAT_KEY_0)},
			{"EDAT_HASH_0", EDAT_HASH_0, sizeof(EDAT_HASH_0)},
			{"EDAT_KEY_1", EDAT_KEY_1, sizeof(EDAT_KEY_1)},
			{"EDAT_HASH_1", EDAT_HASH_1, sizeof(EDAT_HASH_1)},
			{"EDAT_IV", EDAT_IV, sizeof(EDAT_IV)},
			{"VSH_CURVE_P", VSH_CURVE_P, sizeof(VSH_CURVE_P)},
			{"VSH_CURVE_A", VSH_CURVE_A, sizeof(VSH_CURVE_A)},
			{"VSH_CURVE_B", VSH_CURVE_B, sizeof(VSH_CURVE_B)},
			{"VSH_CURVE_N", VSH_CURVE_N, sizeof(VSH_CURVE_N)},
			{"VSH_CURVE_GX", VSH_CURVE_GX, sizeof(VSH_CURVE_GX)},
			{"VSH_CURVE_GY", VSH_CURVE_GY, sizeof(VSH_CURVE_GY)},
			{"VSH_PUB", VSH_PUB, sizeof(VSH_PUB)},
			{"SCEPKG_RIV", SCEPKG_RIV, sizeof(SCEPKG_RIV)},
			{"SCEPKG_ERK", SCEPKG_ERK, sizeof(SCEPKG_ERK)},
			{"PUP_KEY", PUP_KEY, sizeof(PUP_KEY)},
		};
		for (const auto& e : table)
		{
			if (e.name == name && hex.size() >= e.len * 2)
			{
				hex_to_bytes(e.ptr, hex.substr(0, e.len * 2), 0);
				return true;
			}
		}
		return false;
	}

	void populate_self_arr(std::vector<SELF_KEY>& out, u32 target_type)
	{
		out.clear();
		for (const auto& e : s_external_self_keys)
		{
			if (e.type == target_type)
			{
				out.emplace_back(e.ver_start, e.ver_end, e.rev, e.type, e.erk, e.riv, e.pub, e.priv, e.ct);
			}
		}
	}
}

bool load_external_ps3_keys(const std::string& path)
{
	std::ifstream in(path);
	if (!in.is_open()) return false;
	s_external_self_keys.clear();
	std::string line;
	while (std::getline(in, line))
	{
		line = trim_copy(line);
		if (line.empty() || line[0] == '#') continue;
		if (line.rfind("SELF_KEY ", 0) == 0)
		{
			std::istringstream iss(line.substr(9));
			ExternalSelfEntry e;
			std::string type_s, vs, ve, rev_s, ct_s;
			if (iss >> type_s >> vs >> ve >> rev_s >> e.erk >> e.riv >> e.pub >> e.priv >> ct_s)
			{
				e.type = parse_self_type(type_s);
				e.ver_start = std::strtoull(vs.c_str(), nullptr, 16);
				e.ver_end = std::strtoull(ve.c_str(), nullptr, 16);
				e.rev = static_cast<u16>(std::strtoul(rev_s.c_str(), nullptr, 16));
				e.ct = static_cast<u32>(std::strtoul(ct_s.c_str(), nullptr, 0));
				s_external_self_keys.push_back(std::move(e));
			}
			continue;
		}
		const auto eq = line.find('=');
		if (eq != std::string::npos)
		{
			assign_named_array(trim_copy(line.substr(0, eq)), trim_copy(line.substr(eq + 1)));
		}
	}
	s_keys_loaded = true;
	return true;
}

void ensure_external_ps3_keys_loaded()
{
	std::call_once(s_keys_once, []() {
		std::vector<std::string> candidates;
		if (const char* env_p = std::getenv("OPENPAK_PS3_KEYS_FILE"); env_p && *env_p)
			candidates.emplace_back(env_p);
		candidates.emplace_back("ps3_keys.txt");
		if (const char* xdg = std::getenv("XDG_CONFIG_HOME"); xdg && *xdg)
			candidates.emplace_back(std::string(xdg) + "/rpcs3/ps3_keys.txt");
		if (const char* home = std::getenv("HOME"); home && *home)
			candidates.emplace_back(std::string(home) + "/.config/rpcs3/ps3_keys.txt");
		for (const auto& c : candidates)
		{
			if (std::filesystem::exists(c) && load_external_ps3_keys(c))
			{
				key_vault_log.notice("Loaded external PS3 keys from %s", c);
				return;
			}
		}
		key_vault_log.warning("External PS3 keys file (ps3_keys.txt) not found; configure OPENPAK_PS3_KEYS_FILE or ~/.config/rpcs3/ps3_keys.txt for encrypted SELF/PKG/EDAT decryption");
	});
}

SELF_KEY::SELF_KEY(u64 ver_start, u64 ver_end, u16 rev, u32 type, std::string_view e, std::string_view r, std::string_view pb, std::string_view pr, u32 ct)
{
	version_start = ver_start;
	version_end   = ver_end;
	revision      = rev;
	self_type     = type;
	hex_to_bytes(erk, e, 0);
	hex_to_bytes(riv, r, 0);
	hex_to_bytes(pub, pb, 0);
	hex_to_bytes(priv, pr, 0);
	curve_type = ct;
}

KeyVault::KeyVault()
{
	ensure_external_ps3_keys_loaded();
	std::memcpy(klicensee_key, NP_KLIC_FREE, sizeof(klicensee_key));
}

void KeyVault::LoadSelfLV0Keys() { ensure_external_ps3_keys_loaded(); populate_self_arr(sk_LV0_arr, KEY_LV0); }
void KeyVault::LoadSelfLDRKeys() { ensure_external_ps3_keys_loaded(); populate_self_arr(sk_LDR_arr, KEY_LDR); }
void KeyVault::LoadSelfLV1Keys() { ensure_external_ps3_keys_loaded(); populate_self_arr(sk_LV1_arr, KEY_LV1); }
void KeyVault::LoadSelfLV2Keys() { ensure_external_ps3_keys_loaded(); populate_self_arr(sk_LV2_arr, KEY_LV2); }
void KeyVault::LoadSelfISOKeys() { ensure_external_ps3_keys_loaded(); populate_self_arr(sk_ISO_arr, KEY_ISO); }
void KeyVault::LoadSelfAPPKeys() { ensure_external_ps3_keys_loaded(); populate_self_arr(sk_APP_arr, KEY_APP); }
void KeyVault::LoadSelfNPDRMKeys() { ensure_external_ps3_keys_loaded(); populate_self_arr(sk_NPDRM_arr, KEY_NPDRM); }
void KeyVault::LoadSelfUNK7Keys() { ensure_external_ps3_keys_loaded(); populate_self_arr(sk_UNK7_arr, KEY_UNK7); }

SELF_KEY KeyVault::GetSelfLV0Key() const
{
	return sk_LV0_arr.empty() ? SELF_KEY(0, 0, 0, 0, "", "", "", "", 0) : sk_LV0_arr[0];
}

SELF_KEY KeyVault::GetSelfLDRKey() const
{
	return sk_LDR_arr.empty() ? SELF_KEY(0, 0, 0, 0, "", "", "", "", 0) : sk_LDR_arr[0];
}

SELF_KEY KeyVault::GetSelfLV1Key(u64 version) const
{
	SELF_KEY key(0, 0, 0, 0, "", "", "", "", 0);
	for (uint i = 0; i < sk_LV1_arr.size(); i++)
	{
		if (version >= sk_LV1_arr[i].version_start && version <= sk_LV1_arr[i].version_end) { key = sk_LV1_arr[i]; break; }
	}
	return key;
}

SELF_KEY KeyVault::GetSelfLV2Key(u64 version) const
{
	SELF_KEY key(0, 0, 0, 0, "", "", "", "", 0);
	for (uint i = 0; i < sk_LV2_arr.size(); i++)
	{
		if (version >= sk_LV2_arr[i].version_start && version <= sk_LV2_arr[i].version_end) { key = sk_LV2_arr[i]; break; }
	}
	return key;
}

SELF_KEY KeyVault::GetSelfISOKey(u16 revision, u64 version) const
{
	SELF_KEY key(0, 0, 0, 0, "", "", "", "", 0);
	for (uint i = 0; i < sk_ISO_arr.size(); i++)
	{
		if ((version >= sk_ISO_arr[i].version_start && version <= sk_ISO_arr[i].version_end) && (sk_ISO_arr[i].revision == revision)) { key = sk_ISO_arr[i]; break; }
	}
	return key;
}

SELF_KEY KeyVault::GetSelfAPPKey(u16 revision) const
{
	SELF_KEY key(0, 0, 0, 0, "", "", "", "", 0);
	for (uint i = 0; i < sk_APP_arr.size(); i++)
	{
		if (sk_APP_arr[i].revision == revision) { key = sk_APP_arr[i]; break; }
	}
	return key;
}

SELF_KEY KeyVault::GetSelfUNK7Key(u64 version) const
{
	SELF_KEY key(0, 0, 0, 0, "", "", "", "", 0);
	for (uint i = 0; i < sk_UNK7_arr.size(); i++)
	{
		if (version >= sk_UNK7_arr[i].version_start && version <= sk_UNK7_arr[i].version_end) { key = sk_UNK7_arr[i]; break; }
	}
	return key;
}

SELF_KEY KeyVault::GetSelfNPDRMKey(u16 revision) const
{
	SELF_KEY key(0, 0, 0, 0, "", "", "", "", 0);
	for (uint i = 0; i < sk_NPDRM_arr.size(); i++)
	{
		if (sk_NPDRM_arr[i].revision == revision) { key = sk_NPDRM_arr[i]; break; }
	}
	return key;
}

SELF_KEY KeyVault::FindSelfKey(u32 type, u16 revision, u64 version)
{
	SELF_KEY key(0, 0, 0, 0, "", "", "", "", 0);
	key_vault_log.trace("FindSelfKey: Type:0x%x, Revision:0x%x, Version:0x%x", type, revision, version);
	switch (type)
	{
	case KEY_LV0: LoadSelfLV0Keys(); key = GetSelfLV0Key(); break;
	case KEY_LV1: LoadSelfLV1Keys(); key = GetSelfLV1Key(version); break;
	case KEY_LV2: LoadSelfLV2Keys(); key = GetSelfLV2Key(version); break;
	case KEY_APP: LoadSelfAPPKeys(); key = GetSelfAPPKey(revision); break;
	case KEY_ISO: LoadSelfISOKeys(); key = GetSelfISOKey(revision, version); break;
	case KEY_LDR: LoadSelfLDRKeys(); key = GetSelfLDRKey(); break;
	case KEY_UNK7: LoadSelfUNK7Keys(); key = GetSelfUNK7Key(version); break;
	case KEY_NPDRM: LoadSelfNPDRMKeys(); key = GetSelfNPDRMKey(revision); break;
	default: break;
	}
	return key;
}

void KeyVault::SetKlicenseeKey(const u8* key)
{
	std::memcpy(klicensee_key, key, 0x10);
}

const u8* KeyVault::GetKlicenseeKey() const
{
	return klicensee_key;
}

void rap_to_rif(const unsigned char* rap, unsigned char* rif)
{
	ensure_external_ps3_keys_loaded();
	int i;
	int round;
	aes_context aes;
	unsigned char key[0x10]{};
	unsigned char iv[0x10]{};
	aes_setkey_dec(&aes, RAP_KEY, 128);
	aes_crypt_cbc(&aes, AES_DECRYPT, 0x10, iv, rap, key);
	for (round = 0; round < 5; ++round)
	{
		for (i = 0; i < 16; ++i)
		{
			const int p = RAP_PBOX[i];
			key[p] ^= RAP_E1[p];
		}
		for (i = 15; i >= 1; --i)
		{
			const int p = RAP_PBOX[i];
			const int pp = RAP_PBOX[i - 1];
			key[p] ^= key[pp];
		}
		int o = 0;
		for (i = 0; i < 16; ++i)
		{
			const int p = RAP_PBOX[i];
			const unsigned char kc = key[p] - o;
			const unsigned char ec2 = RAP_E2[p];
			if (o != 1 || kc != 0xFF)
			{
				o = kc < ec2 ? 1 : 0;
				key[p] = kc - ec2;
			}
			else if (kc == 0xFF)
			{
				key[p] = kc - ec2;
			}
			else
			{
				key[p] = kc;
			}
		}
	}
	memcpy(rif, key, 0x10);
}
