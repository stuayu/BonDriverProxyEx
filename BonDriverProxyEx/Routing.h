// Publish names and type based tuner routing.
// Pure logic (no sockets, no driver loading). This file is kept ASCII only so that
// it compiles the same way with any source code page.
#ifndef __BDPEX_ROUTING_H__
#define __BDPEX_ROUTING_H__

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

namespace route {

typedef std::basic_string<TCHAR> tstr;

enum Kind : unsigned {
	KIND_GR = 1,
	KIND_BS = 2,
	KIND_CS = 4,
	KIND_ISDBC = 8,
	KIND_J83B = 16,
};

struct KindName { const char *name; unsigned bit; };
static const KindName KIND_NAMES[] = {
	{ "GR", KIND_GR }, { "BS", KIND_BS }, { "CS", KIND_CS }, { "ISDBC", KIND_ISDBC }, { "J83B", KIND_J83B },
};

inline char upperAscii(char c) { return (c >= 'a' && c <= 'z') ? (char)(c - 'a' + 'A') : c; }

inline bool equalsNoCase(const char *a, const char *b)
{
	for (; *a && *b; ++a, ++b)
		if (upperAscii(*a) != upperAscii(*b))
			return false;
	return *a == *b;
}

// "GR,BS" -> bit mask. ";" or "#" starts a comment (Windows keeps it in the value). Words that are not a kind are appended to *unknown.
inline unsigned parseKinds(const char *s, std::string *unknown = nullptr)
{
	unsigned mask = 0;
	std::string word;
	for (;; ++s)
	{
		const bool end = (*s == '\0' || *s == ';' || *s == '#');
		if (*s == ',' || end)
		{
			if (!word.empty())
			{
				unsigned bit = 0;
				for (const auto &k : KIND_NAMES)
					if (equalsNoCase(word.c_str(), k.name))
						bit = k.bit;
				if (bit)
					mask |= bit;
				else if (unknown)
					*unknown += (unknown->empty() ? "" : ",") + word;
				word.clear();
			}
			if (end)
				return mask;
		}
		else if (*s != ' ' && *s != '\t')
			word += *s;
	}
}

inline std::string kindsText(unsigned mask)
{
	std::string s;
	for (const auto &k : KIND_NAMES)
		if (mask & k.bit)
			s += (s.empty() ? "" : ",") + std::string(k.name);
	return s.empty() ? "none" : s;
}

// Full width ASCII to half width, ASCII to upper case, spaces removed.
inline tstr normalize(const tstr &s)
{
	tstr r;
	for (TCHAR c : s)
	{
		unsigned u = (unsigned)c;
		if (u >= 0xFF01 && u <= 0xFF5E)
			u -= 0xFEE0;
		if (u == ' ' || u == 0x3000 || u == '\t')
			continue;
		if (u >= 'a' && u <= 'z')
			u = u - 'a' + 'A';
		r += (TCHAR)u;
	}
	return r;
}

inline bool contains(const tstr &s, const TCHAR *word) { return s.find(word) != tstr::npos; }

// Kinds guessed from a tuning space name. 0 = unknown.
inline unsigned detectSpace(const tstr &name)
{
	const tstr n = normalize(name);
	if (contains(n, _T("J83")) || contains(n, _T("J.83")) || contains(n, _T("SPHD")) ||
		contains(n, _T("\u30D7\u30EC\u30DF\u30A2\u30E0")))						// premium
		return KIND_J83B;
	if (contains(n, _T("ISDB-C")) || contains(n, _T("ISDBC")) ||
		contains(n, _T("\u30C8\u30E9\u30F3\u30B9\u30E2\u30B8\u30E5")))			// trans-modulation
		return KIND_ISDBC;
	if (contains(n, _T("CATV")))
		return 0;	// may be pass-through terrestrial or ISDB-C: needs [TYPE]
	unsigned mask = 0;
	if (contains(n, _T("BS")))
		mask |= KIND_BS;
	if (contains(n, _T("CS")) || contains(n, _T("110")))
		mask |= KIND_CS;
	if (mask)
		return mask;
	if (contains(n, _T("\u5730\u30C7\u30B8")) || contains(n, _T("\u5730\u4E0A")) ||	// chi-deji, chijou
		contains(n, _T("UHF")) || n == _T("GR"))
		return KIND_GR;
	return 0;
}

// type = kinds given by [TYPE] (0 = automatic)
inline unsigned spaceKinds(const tstr &name, unsigned type)
{
	const unsigned found = detectSpace(name);
	if (type == 0)
		return found;
	if (found)
		return found & type;
	if ((type & (type - 1)) == 0)
		return type;	// the tuner has one kind only
	if ((type & KIND_ISDBC) && contains(normalize(name), _T("CATV")))
		return KIND_ISDBC;
	return 0;
}

struct Space {
	tstr name;
	std::vector<tstr> channels;
	unsigned kinds = 0;
};

struct Group {
	char *key = nullptr;	// key of the physical BonDriver group
	unsigned type = 0;		// [TYPE] (0 = automatic)
	unsigned kinds = 0;		// union of the space kinds
	std::vector<Space> spaces;

	void classify()
	{
		kinds = 0;
		for (auto &s : spaces)
		{
			s.kinds = spaceKinds(s.name, type);
			kinds |= s.kinds;
		}
	}
};

struct Candidate {
	char *key;
	unsigned space, channel;
};

struct VChannel {
	tstr name;
	std::vector<Candidate> candidates;	// in the order they should be tried
};

struct VSpace {
	tstr name;
	unsigned kinds = 0;
	std::vector<VChannel> channels;
};

struct Table {
	std::vector<VSpace> spaces;
	const VChannel *find(unsigned space, unsigned channel) const
	{
		if (space >= spaces.size() || channel >= spaces[space].channels.size())
			return nullptr;
		return &spaces[space].channels[channel];
	}
};

inline int bitCount(unsigned v)
{
	int n = 0;
	for (; v; v &= v - 1)
		++n;
	return n;
}

// groups: in ini order. The first group having a kind supplies the channel list of that
// kind; other groups are matched by channel name. Tuners with fewer kinds are tried first.
inline Table buildTable(const std::vector<const Group *> &groups, unsigned publish)
{
	Table table;
	std::vector<const Group *> order(groups);
	std::stable_sort(order.begin(), order.end(),
		[](const Group *a, const Group *b) { return bitCount(a->kinds) < bitCount(b->kinds); });

	unsigned covered = 0;
	for (const Group *ref : groups)
	{
		const unsigned mine = ref->kinds & publish & ~covered;
		covered |= mine;
		for (size_t si = 0; si < ref->spaces.size(); ++si)
		{
			const Space &rs = ref->spaces[si];
			const unsigned bits = rs.kinds & mine;
			if (!bits)
				continue;
			VSpace vs;
			vs.name = rs.name;
			vs.kinds = bits;
			for (size_t ci = 0; ci < rs.channels.size(); ++ci)
			{
				VChannel vc;
				vc.name = rs.channels[ci];
				const tstr want = normalize(vc.name);
				for (const Group *g : order)
				{
					if (g == ref)
					{
						vc.candidates.push_back({ g->key, (unsigned)si, (unsigned)ci });
						continue;
					}
					bool done = false;
					for (size_t s = 0; !done && s < g->spaces.size(); ++s)
					{
						if (!(g->spaces[s].kinds & bits))
							continue;
						const auto &chs = g->spaces[s].channels;
						for (size_t c = 0; c < chs.size(); ++c)
						{
							if (normalize(chs[c]) != want)
								continue;
							vc.candidates.push_back({ g->key, (unsigned)s, (unsigned)c });
							done = true;
							break;
						}
					}
				}
				vs.channels.push_back(vc);
			}
			table.spaces.push_back(vs);
		}
	}
	// stable order for clients: GR, BS, CS, ISDB-C, J.83B
	std::stable_sort(table.spaces.begin(), table.spaces.end(),
		[](const VSpace &a, const VSpace &b) { return (a.kinds & (0u - a.kinds)) < (b.kinds & (0u - b.kinds)); });
	return table;
}

}	// namespace route

#endif	// __BDPEX_ROUTING_H__
