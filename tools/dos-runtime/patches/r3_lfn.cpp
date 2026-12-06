/*
 *  r3i6nos: the long file name calls (INT 21h AH=71h) for folders mounted from the host ([dos] r3_lfn).
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  Long paths are turned into the short ones Staging's own directory cache already gives such files, and the work is done by
 *  Staging's ordinary DOS functions; only what must carry a long name (creating, renaming) touches the host here. Mounted local
 *  folders only (not images, CDs or overlays). Names are ASCII; nothing can climb above the mounted folder.
 */

#include "r3_lfn.h"

#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <string>
#include <typeinfo>
#include <vector>

#include "callback.h"
#include "cross.h"
#include "dos_inc.h"
#include "drives.h"
#include "mem.h"
#include "regs.h"
#include "string_utils.h"

bool r3_lfn_enabled = false;

namespace {

constexpr uint16_t ErrFunction = 1, ErrNoFile = 2, ErrNoPath = 3, ErrDenied = 5, ErrHandle = 6, ErrNoMore = 18, ErrExists = 80;

struct Entry {
	std::string long_name;
	std::string short_name;
	struct stat info = {};
};

std::string upper(std::string text)
{
	for (auto& c : text) {
		if (c >= 'a' && c <= 'z') {
			c = static_cast<char>(c - 'a' + 'A');
		}
	}
	return text;
}

// Everything in a folder, each with the short name the directory cache gives it. The folder is given twice, ending in a slash: as the
// cache spells it (short names below the mounted folder) and as the host does
std::vector<Entry> entries(localDrive& drive, const std::string& cached, const std::string& folder)
{
	std::vector<std::string> shorts;
	char path[CROSS_LEN];
	safe_strcpy(path, cached.c_str());
	uint16_t id = 0;
	if (!drive.dirCache.FindFirst(path, id)) {
		return {};
	}
	char* found = nullptr;
	while (drive.dirCache.FindNext(id, found)) {
		shorts.emplace_back(found);
	}
	std::vector<Entry> out;
	for (const auto& short_name : shorts) {
		Entry entry;
		entry.short_name = short_name;
		if (short_name == "." || short_name == "..") {
			entry.long_name = short_name;
		} else {
			const std::string asked    = cached + short_name;
			const std::string expanded = drive.dirCache.GetExpandNameAndNormaliseCase(asked.c_str());
			const auto slash           = expanded.find_last_of(CROSS_FILESPLIT);
			entry.long_name = slash == std::string::npos ? expanded : expanded.substr(slash + 1);
		}
		if (stat((folder + entry.long_name).c_str(), &entry.info) == 0) {
			out.push_back(entry);
		}
	}
	return out;
}

bool find_name(localDrive& drive, const std::string& cached, const std::string& folder, const std::string& name, Entry& found)
{
	const auto wanted = upper(name);
	const auto all    = entries(drive, cached, folder);
	// the long name first: a short name may look like another file's long one
	for (const auto& e : all) {
		if (upper(e.long_name) == wanted) {
			found = e;
			return true;
		}
	}
	for (const auto& e : all) {
		if (upper(e.short_name) == wanted) {
			found = e;
			return true;
		}
	}
	return false;
}

bool name_allowed(const std::string& name, const bool wildcards)
{
	if (name.empty() || name.size() > 250 || name == "." || name == "..") {
		return false;
	}
	for (const unsigned char c : name) {
		if (c < 32 || c > 126 || std::strchr("\\/:\"<>|", c) || (!wildcards && (c == '*' || c == '?'))) {
			return false;
		}
	}
	return name.back() != ' ' && (wildcards || name.back() != '.');
}

// Whether a name is already a plain DOS name, so that DOS's own calls make it
bool is_short(const std::string& name)
{
	const auto dot  = name.find('.');
	const auto base = name.substr(0, dot);
	const auto ext  = dot == std::string::npos ? std::string() : name.substr(dot + 1);
	if (base.empty() || base.size() > 8 || ext.size() > 3 || ext.find('.') != std::string::npos) {
		return false;
	}
	return name.find_first_of(" +,;=[]") == std::string::npos && upper(name) == name;
}

struct Path {
	localDrive* drive = nullptr;
	char letter       = 'C';
	std::string folder;     // host folder of the last part, ending in a slash
	std::string cached;     // the same as the directory cache spells it
	std::string dos_folder; // its short DOS path without the drive: "" or "A\B"
	std::string long_folder;
	std::string leaf;       // the last part as asked; empty for the root
	bool found = false;
	Entry entry;

	std::string dos() const // the short path DOS's own functions take
	{
		std::string out = std::string(1, letter) + ":\\" + dos_folder;
		if (!leaf.empty()) {
			if (!dos_folder.empty()) {
				out += "\\";
			}
			out += found ? entry.short_name : leaf;
		}
		return out;
	}
	std::string host() const { return folder + (found ? entry.long_name : leaf); }
};

// Walk a DOS path with long parts. Every part but the last must exist; wildcards are taken only in the last.
uint16_t resolve(const std::string& asked, Path& out, const bool wildcards = false)
{
	std::string rest = asked;
	uint8_t number   = DOS_GetDefaultDrive();
	if (rest.size() >= 2 && rest[1] == ':') {
		const auto c = upper(rest.substr(0, 1))[0];
		if (c < 'A' || c > 'Z') {
			return ErrNoPath;
		}
		number = static_cast<uint8_t>(c - 'A');
		rest   = rest.substr(2);
	}
	if (number >= DOS_DRIVES || !Drives[number]) {
		return ErrNoPath;
	}
	const auto drive = Drives[number];
	if (typeid(*drive) != typeid(localDrive)) {
		return ErrFunction; // images, CDs and overlays keep to short names
	}
	out.drive  = static_cast<localDrive*>(drive);
	out.letter = static_cast<char>('A' + number);

	std::vector<std::string> parts;
	const auto push = [&](const std::string& text) {
		size_t from = 0;
		while (from <= text.size()) {
			auto to = text.find_first_of("\\/", from);
			if (to == std::string::npos) {
				to = text.size();
			}
			const auto part = text.substr(from, to - from);
			if (part == "..") {
				if (!parts.empty()) {
					parts.pop_back(); // never above the root of the mounted folder
				}
			} else if (!part.empty() && part != ".") {
				parts.push_back(part);
			}
			from = to + 1;
		}
	};
	if (rest.empty() || (rest[0] != '\\' && rest[0] != '/')) {
		push(out.drive->curdir);
	}
	push(rest);

	std::string folder = out.drive->GetBasedir();
	if (folder.empty() || folder.back() != CROSS_FILESPLIT) {
		folder += CROSS_FILESPLIT;
	}
	std::string cached = folder;
	for (size_t i = 0; i < parts.size(); ++i) {
		const bool last = i + 1 == parts.size();
		if (!name_allowed(parts[i], wildcards && last)) {
			return last ? ErrNoFile : ErrNoPath;
		}
		if (last) {
			out.leaf  = parts[i];
			out.found = parts[i].find_first_of("*?") == std::string::npos &&
			            find_name(*out.drive, cached, folder, parts[i], out.entry);
			break;
		}
		Entry entry;
		if (!find_name(*out.drive, cached, folder, parts[i], entry) || !S_ISDIR(entry.info.st_mode)) {
			return ErrNoPath;
		}
		folder += entry.long_name;
		folder += CROSS_FILESPLIT;
		cached += entry.short_name;
		cached += CROSS_FILESPLIT;
		out.dos_folder += (out.dos_folder.empty() ? "" : "\\") + entry.short_name;
		out.long_folder += (out.long_folder.empty() ? "" : "\\") + entry.long_name;
	}
	out.folder = folder;
	out.cached = cached;
	return 0;
}

std::string guest_string(const uint16_t segment, const uint16_t offset)
{
	char text[300];
	MEM_StrCopy(PhysicalMake(segment, offset), text, sizeof(text) - 1);
	return text;
}

void guest_write(const uint16_t segment, const uint16_t offset, const std::string& text)
{
	MEM_BlockWrite(PhysicalMake(segment, offset), text.c_str(), text.size() + 1);
}

void succeed()
{
	CALLBACK_SCF(false);
}

void fail(const uint16_t code)
{
	DOS_SetError(code);
	reg_ax = code;
	CALLBACK_SCF(true);
}

void dos_result(const bool worked)
{
	if (worked) {
		succeed();
	} else {
		fail(dos.errorcode);
	}
}

void dos_time(const time_t when, uint16_t& time_out, uint16_t& date_out)
{
	struct tm broken = {};
	localtime_r(&when, &broken);
	if (broken.tm_year < 80) {
		time_out = 0;
		date_out = (1 << 5) | 1;
		return;
	}
	time_out = static_cast<uint16_t>((broken.tm_hour << 11) | (broken.tm_min << 5) | (broken.tm_sec / 2));
	date_out = static_cast<uint16_t>(((broken.tm_year - 80) << 9) | ((broken.tm_mon + 1) << 5) | broken.tm_mday);
}

// A search's time field: DOS's two words (SI=1), or 100 ns units since 1601 (SI=0)
void put_time(const PhysPt at, const time_t when, const bool dos_format)
{
	if (dos_format) {
		uint16_t t = 0, d = 0;
		dos_time(when, t, d);
		mem_writed(at, static_cast<uint32_t>(t) | (static_cast<uint32_t>(d) << 16));
		mem_writed(at + 4, 0);
	} else {
		const uint64_t value = (static_cast<uint64_t>(when) + 11644473600ULL) * 10000000ULL;
		mem_writed(at, static_cast<uint32_t>(value));
		mem_writed(at + 4, static_cast<uint32_t>(value >> 32));
	}
}

uint8_t attributes(const struct stat& info)
{
	uint8_t out = S_ISDIR(info.st_mode) ? 0x10 : 0x20;
	if (!(info.st_mode & S_IWUSR)) {
		out |= 0x01;
	}
	return out;
}

bool matches(const char* pattern, const char* name)
{
	while (*pattern) {
		if (*pattern == '*') {
			while (*pattern == '*') {
				++pattern;
			}
			if (!*pattern) {
				return true;
			}
			// "*.*" and "*." also take names without a dot
			if (*pattern == '.' && !std::strchr(name, '.')) {
				++pattern;
				while (*pattern == '*') {
					++pattern;
				}
				return !*pattern;
			}
			for (; *name; ++name) {
				if (matches(pattern, name)) {
					return true;
				}
			}
			return matches(pattern, name);
		}
		if (!*name) {
			return false;
		}
		if (*pattern != '?' && *pattern != *name) {
			return false;
		}
		++pattern;
		++name;
	}
	return !*name;
}

struct Search {
	bool open        = false;
	size_t next      = 0;
	bool dos_format  = true;
	std::vector<Entry> found;
};
Search searches[64];

void put_found(const Entry& entry, const PhysPt at, const bool dos_format)
{
	for (PhysPt i = 0; i < 0x13E; ++i) {
		mem_writeb(at + i, 0);
	}
	mem_writed(at, attributes(entry.info));
	put_time(at + 0x04, entry.info.st_ctime, dos_format);
	put_time(at + 0x0C, entry.info.st_atime, dos_format);
	put_time(at + 0x14, entry.info.st_mtime, dos_format);
	const uint64_t size = S_ISDIR(entry.info.st_mode) ? 0 : static_cast<uint64_t>(entry.info.st_size);
	mem_writed(at + 0x1C, static_cast<uint32_t>(size >> 32));
	mem_writed(at + 0x20, static_cast<uint32_t>(size));
	const auto long_name = entry.long_name.substr(0, 259);
	MEM_BlockWrite(at + 0x2C, long_name.c_str(), long_name.size() + 1);
	// the short name is left empty when it is the long one
	if (upper(entry.long_name) != entry.short_name) {
		MEM_BlockWrite(at + 0x130, entry.short_name.c_str(), entry.short_name.size() + 1);
	}
}

void find_first()
{
	const auto allowed  = reg_cl;
	const auto required = reg_ch;
	Path path;
	if (const auto error = resolve(guest_string(SegValue(ds), reg_dx), path, true)) {
		return fail(error);
	}
	if (path.leaf.empty()) {
		return fail(ErrNoFile);
	}
	const auto pattern = upper(path.leaf);
	std::vector<Entry> found;
	for (const auto& e : entries(*path.drive, path.cached, path.folder)) {
		const auto attr   = attributes(e.info);
		const bool is_dot = e.long_name == "." || e.long_name == "..";
		if ((is_dot && path.dos_folder.empty()) || ((attr & 0x10) && !(allowed & 0x10)) || (attr & required) != required) {
			continue;
		}
		if (matches(pattern.c_str(), upper(e.long_name).c_str()) || matches(pattern.c_str(), e.short_name.c_str())) {
			found.push_back(e);
		}
	}
	if (found.empty()) {
		return fail(ErrNoMore); // as DOSBox-X answers
	}
	for (uint16_t i = 0; i < 64; ++i) {
		if (!searches[i].open) {
			searches[i] = {true, 1, reg_si == 1, found};
			put_found(found[0], PhysicalMake(SegValue(es), reg_di), reg_si == 1);
			reg_ax = static_cast<uint16_t>(i + 1);
			reg_cx = 0;
			return succeed();
		}
	}
	fail(4); // too many open searches
}

Search* search_of(const uint16_t handle)
{
	return (handle >= 1 && handle <= 64 && searches[handle - 1].open) ? &searches[handle - 1] : nullptr;
}

void find_next()
{
	const auto search = search_of(reg_bx);
	if (!search) {
		return fail(ErrHandle);
	}
	if (search->next >= search->found.size()) {
		return fail(ErrNoMore);
	}
	put_found(search->found[search->next++], PhysicalMake(SegValue(es), reg_di), reg_si == 1);
	reg_cx = 0;
	succeed();
}

// Make a long-named file or folder on the host and tell the directory cache
bool make_on_host(Path& path, const bool folder)
{
	const auto target = path.folder + path.leaf;
	if (folder) {
		if (mkdir(target.c_str(), 0775) != 0) {
			return false;
		}
	} else {
		FILE* file = std::fopen(target.c_str(), "wbx");
		if (!file) {
			return false;
		}
		std::fclose(file);
	}
	path.drive->dirCache.CacheOut((path.cached + path.leaf).c_str());
	return (path.found = find_name(*path.drive, path.cached, path.folder, path.leaf, path.entry));
}

void open_or_create()
{
	const auto mode   = reg_bx;
	const auto attr   = reg_cx;
	const auto action = reg_dx;
	Path path;
	if (const auto error = resolve(guest_string(SegValue(ds), reg_si), path)) {
		return fail(error);
	}
	if (path.leaf.empty()) {
		return fail(ErrDenied);
	}
	uint16_t effective = action;
	bool created       = false;
	if (!path.found) {
		if (!(action & 0x10)) {
			return fail(ErrNoFile);
		}
		if (!is_short(path.leaf)) {
			if (!make_on_host(path, false)) {
				return fail(ErrDenied);
			}
			effective = 0x01; // it exists now: open it
			created   = true;
		}
	}
	uint16_t handle = 0, taken = 0;
	if (!DOS_OpenFileExtended(path.dos().c_str(), mode, attr, effective, &handle, &taken)) {
		return fail(dos.errorcode);
	}
	reg_ax = handle;
	reg_cx = created ? 2 : taken;
	succeed();
}

void rename_file()
{
	Path from, to;
	if (const auto error = resolve(guest_string(SegValue(ds), reg_dx), from)) {
		return fail(error);
	}
	if (const auto error = resolve(guest_string(SegValue(es), reg_di), to)) {
		return fail(error);
	}
	if (!from.found || from.leaf.empty() || to.leaf.empty()) {
		return fail(ErrNoFile);
	}
	if (from.drive != to.drive) {
		return fail(17); // not the same device
	}
	if (to.found && to.host() != from.host()) {
		return fail(ErrDenied);
	}
	const auto source = from.host();
	const auto target = to.folder + to.leaf;
	if (std::rename(source.c_str(), target.c_str()) != 0) {
		return fail(ErrDenied);
	}
	from.drive->dirCache.CacheOut((from.cached + from.entry.short_name).c_str());
	to.drive->dirCache.CacheOut((to.cached + to.leaf).c_str());
	succeed();
}

void current_folder()
{
	const uint8_t number = reg_dl ? static_cast<uint8_t>(reg_dl - 1) : DOS_GetDefaultDrive();
	if (number >= DOS_DRIVES || !Drives[number]) {
		return fail(15);
	}
	Path path;
	const std::string here = std::string(1, static_cast<char>('A' + number)) + ":\\" + Drives[number]->curdir;
	if (const auto error = resolve(here, path)) {
		return fail(error);
	}
	std::string out = path.long_folder;
	if (!path.leaf.empty()) {
		out += (out.empty() ? "" : "\\") + (path.found ? path.entry.long_name : path.leaf);
	}
	guest_write(SegValue(ds), reg_si, out);
	reg_ax = 0x0100;
	succeed();
}

void true_name()
{
	const auto form = reg_cl;
	Path path;
	if (const auto error = resolve(guest_string(SegValue(ds), reg_si), path)) {
		return fail(error);
	}
	std::string out;
	if (form == 2) {
		out = std::string(1, path.letter) + ":\\" + path.long_folder;
		if (!path.leaf.empty()) {
			out += (path.long_folder.empty() ? "" : "\\") + (path.found ? path.entry.long_name : path.leaf);
		}
	} else {
		out = upper(path.dos());
	}
	guest_write(SegValue(es), reg_di, out);
	reg_ax = 0;
	succeed();
}

void volume_information()
{
	const std::string name = "FAT32";
	if (reg_cx > name.size()) {
		guest_write(SegValue(es), reg_di, name);
	}
	reg_ax = 0;
	reg_bx = 0x4002; // long names are served, and keep their case
	reg_cx = 255;
	reg_dx = 260;
	succeed();
}

} // namespace

bool r3_lfn_call()
{
	const auto function = reg_al;
	const auto with_path = [&](const uint16_t offset, auto&& act) {
		Path path;
		if (const auto error = resolve(guest_string(SegValue(ds), offset), path)) {
			fail(error);
		} else {
			act(path);
		}
	};
	switch (function) {
	case 0xA0: volume_information(); return true;
	case 0x4E: find_first(); return true;
	case 0x4F: find_next(); return true;
	case 0xA1:
		if (const auto search = search_of(reg_bx)) {
			*search = Search();
			succeed();
		} else {
			fail(ErrHandle);
		}
		return true;
	case 0x6C: open_or_create(); return true;
	case 0x56: rename_file(); return true;
	case 0x47: current_folder(); return true;
	case 0x60: true_name(); return true;
	case 0x39:
		with_path(reg_dx, [](Path& path) {
			if (path.leaf.empty() || path.found) {
				fail(ErrDenied);
			} else if (is_short(path.leaf)) {
				dos_result(DOS_MakeDir(path.dos().c_str()));
			} else if (!make_on_host(path, true)) {
				fail(ErrDenied);
			} else {
				succeed();
			}
		});
		return true;
	case 0x3A:
		with_path(reg_dx, [](Path& path) {
			if (!path.found) {
				fail(ErrNoPath);
			} else {
				dos_result(DOS_RemoveDir(path.dos().c_str()));
			}
		});
		return true;
	case 0x3B:
		with_path(reg_dx, [](Path& path) {
			if (!path.leaf.empty() && !path.found) {
				fail(ErrNoPath);
			} else {
				dos_result(DOS_ChangeDir(path.dos().c_str()));
			}
		});
		return true;
	case 0x41:
		with_path(reg_dx, [](Path& path) {
			if (!path.found) {
				fail(ErrNoFile); // no wildcard deletes
			} else {
				dos_result(DOS_UnlinkFile(path.dos().c_str()));
			}
		});
		return true;
	case 0x43:
		with_path(reg_dx, [](Path& path) {
			if (!path.leaf.empty() && !path.found) {
				fail(ErrNoFile);
			} else if (reg_bl == 0) {
				FatAttributeFlags attr = {};
				if (DOS_GetFileAttr(path.dos().c_str(), &attr)) {
					reg_cx = attr._data;
					reg_ax = reg_cx;
					succeed();
				} else {
					fail(dos.errorcode);
				}
			} else if (reg_bl == 1) {
				dos_result(DOS_SetFileAttr(path.dos().c_str(), static_cast<uint8_t>(reg_cl)));
			} else {
				fail(ErrFunction);
			}
		});
		return true;
	default: return false; // the rest answer as Staging always did
	}
}
