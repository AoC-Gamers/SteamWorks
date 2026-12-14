#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <initializer_list>
#include <unistd.h>
#define PLATFORM_POSIX
#include "../../extension/CDetour/detourhelpers.h"

static int checks = 0;
static void Check(bool condition, const char* message)
{
	++checks;
	if (!condition) { std::fprintf(stderr, "FAIL: %s\n", message); std::exit(1); }
}

int main()
{
	unsigned char input[20];
	for (size_t i = 0; i < sizeof(input); ++i) { input[i] = static_cast<unsigned char>(i + 1); }
	patch_t restore;
	for (size_t bytes = 1; bytes <= sizeof(input); ++bytes) {
		std::memset(restore.patch, 0xa5, sizeof(restore.patch));
		restore.bytes = 99;
		Check(SaveRestorePatch(input, bytes, restore), "every representable restore length accepted");
		Check(restore.bytes == bytes && std::memcmp(input, restore.patch, bytes) == 0, "exact restore bytes and length saved");
		for (size_t i = bytes; i < sizeof(restore.patch); ++i) {
			Check(restore.patch[i] == 0xa5, "unused backup bytes preserved");
		}
	}
	for (size_t bytes : {size_t(0), size_t(21), size_t(22), std::numeric_limits<size_t>::max()}) {
		std::memset(restore.patch, 0xa5, sizeof(restore.patch));
		restore.bytes = 99;
		// A null source proves rejection precedes any source read or backup write.
		Check(!SaveRestorePatch(nullptr, bytes, restore), "zero or oversized restore rejected before reading source");
		Check(restore.bytes == 99, "rejection preserves backup length");
		for (unsigned char byte : restore.patch) { Check(byte == 0xa5, "rejection preserves backup bytes"); }
	}
	const long pageSize = sysconf(_SC_PAGESIZE);
	Check(pageSize > 0, "system page size available");
	const size_t size = static_cast<size_t>(pageSize);
	void* mapping = mmap(nullptr, 2 * size, PROT_READ, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	Check(mapping != MAP_FAILED, "two read-only test pages available");
	auto* first = static_cast<unsigned char*>(mapping);
	auto* boundary = first + size - 1;
	patch_t patch;
	patch.bytes = 2;
	patch.patch[0] = 0x41;
	patch.patch[1] = 0x42;
	Check(ApplyPatch(boundary, patch), "checked write makes the entire cross-page range writable");
	Check(boundary[0] == 0x41 && boundary[1] == 0x42, "both sides of the page boundary are written");
	Check(munmap(first + size, size) == 0, "trailing page removed to force protection failure");
	patch.patch[0] = 0x43;
	Check(!ApplyPatch(boundary, patch), "page protection failure is reported");
	Check(*boundary == 0x41, "failure leaves even the accessible byte untouched");
	Check(munmap(first, size) == 0, "remaining page released");
	std::printf("PASS: %d CDetour backup and checked-write assertions (production helpers, isolated memory)\n", checks);
}
