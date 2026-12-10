#include "kernel/classix_allocator.h"
#include "kernel/classix_file_manager.h"
#include "kernel/classix_filesystem_client.h"
#include "kernel/classix_standard_file.h"
#include "InterfaceLib.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <dlfcn.h>
#include <fcntl.h>
#include <limits.h>
#include <pwd.h>
#include <string>
#include <sys/attr.h>
#include <sys/stat.h>
#include <sys/xattr.h>
#include <unistd.h>
#include <vector>

namespace {
std::string testRoot;
int openTestRoot() { return open(testRoot.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC); }
int32_t selectTestAlias(InterfaceLib::Globals*, uint32_t, const std::string&,
                        const std::string&, const std::vector<ClassixFileChoice>& choices) {
	for (size_t i = 0; i < choices.size(); ++i)
		if (choices[i].name == "Alias") return static_cast<int32_t>(i + 1);
	return 0;
}

struct TemporaryRoot {
	char path[32] = "cocaine-fsspec-XXXXXX";
	char appPath[32] = "cocaine-application-XXXXXX";
	std::string cocaine;
	std::string root;
	std::string existing;
	std::string link;
	std::string resource;
	std::string malformed;
	std::string application;
	std::string pilots;
	std::string pilotResource;
	std::string emptyPilot;
	std::string folderLink;
	std::string macRomanFolder;
	std::string home;

	bool create() {
		if (!mkdtemp(path))
			return false;
		if (!mkdtemp(appPath))
			return false;
		cocaine = std::string(path) + "/.cocaine";
		root = cocaine + "/classix";
		home = std::string(path) + "/Home";
		existing = root + "/Example";
		link = root + "/Link";
		resource = root + "/Resource";
		malformed = root + "/Malformed";
		char appAbsolute[PATH_MAX];
		if (!realpath(appPath, appAbsolute))
			return false;
		application = appAbsolute;
		pilots = application + "/Pilots";
		pilotResource = pilots + "/Pilot";
		emptyPilot = pilots + "/Empty";
		folderLink = application + "/Link";
		macRomanFolder = application + "/Caf\xc3\xa9";
		if (mkdir(home.c_str(), 0700) || mkdir((home + "/Library").c_str(), 0700) ||
				mkdir(cocaine.c_str(), 0700) ||
				mkdir(root.c_str(), 0700) ||
				mkdir(pilots.c_str(), 0700) ||
				mkdir(macRomanFolder.c_str(), 0700) ||
				symlink(pilots.c_str(), folderLink.c_str()))
			return false;
		int fd = open(existing.c_str(), O_CREAT | O_EXCL | O_WRONLY, 0600);
		if (fd < 0)
			return false;
		char privateHome[PATH_MAX];
		if (!realpath(home.c_str(), privateHome))
			return false;
		const std::string secret = std::string(privateHome) + "/Library/Secret";
		const int secretFd = open(secret.c_str(), O_CREAT | O_EXCL | O_WRONLY, 0600);
		if (secretFd < 0 || close(secretFd) || close(fd) || symlink(secret.c_str(), link.c_str()))
			return false;
		char absolute[PATH_MAX];
		char fakeHome[PATH_MAX];
		return realpath(path, absolute) && realpath(home.c_str(), fakeHome) &&
			setenv("COCAINE_TEST_HOME", fakeHome, 1) == 0 &&
			setenv("COCAINE_SYSROOT", absolute, 1) == 0;
	}

	~TemporaryRoot() {
		if (!pilotResource.empty()) unlink(pilotResource.c_str());
		if (!pilots.empty()) unlink((pilots + "/Hier").c_str());
		if (!emptyPilot.empty()) unlink(emptyPilot.c_str());
		if (!folderLink.empty()) unlink(folderLink.c_str());
		if (!macRomanFolder.empty()) rmdir(macRomanFolder.c_str());
		if (!pilots.empty()) rmdir(pilots.c_str());
		if (!application.empty()) rmdir(application.c_str());
		if (!existing.empty()) unlink(existing.c_str());
		if (!link.empty()) unlink(link.c_str());
		if (!resource.empty()) unlink(resource.c_str());
		if (!malformed.empty()) unlink(malformed.c_str());
		if (!root.empty()) rmdir(root.c_str());
		if (!cocaine.empty()) rmdir(cocaine.c_str());
		if (!home.empty()) unlink((home + "/Library/Secret").c_str());
		if (!home.empty()) rmdir((home + "/Library").c_str());
		if (!home.empty()) rmdir(home.c_str());
		if (cocaine.size()) rmdir(path);
	}
};

bool check(bool condition, const char* message) {
	if (!condition)
		std::fprintf(stderr, "FSMakeFSSpec: %s\n", message);
	return condition;
}

bool createFinderAlias(ClassixFilesystemClient& client, const std::string& path,
                       const std::string& target) {
	const int targetFd = open(target.c_str(), O_RDONLY | O_NOFOLLOW);
	if (targetFd < 0) return false;
	std::vector<uint8_t> record;
	const int16_t error = client.new_alias(targetFd, -1, record);
	close(targetFd);
	if (error || record.empty()) return false;
	const int fd = open(path.c_str(), O_CREAT | O_EXCL | O_RDWR, 0600);
	if (fd < 0) return false;
	const size_t mapOffset = 260 + record.size();
	std::vector<uint8_t> fork(mapOffset + 50);
	auto put16 = [&](size_t offset, uint16_t value) {
		fork[offset] = value >> 8; fork[offset + 1] = value;
	};
	auto put32 = [&](size_t offset, uint32_t value) {
		put16(offset, value >> 16); put16(offset + 2, value);
	};
	put32(0, 256); put32(4, mapOffset); put32(8, record.size() + 4); put32(12, 50);
	put32(256, record.size());
	std::memcpy(fork.data() + 260, record.data(), record.size());
	std::memcpy(fork.data() + mapOffset, fork.data(), 16);
	put16(mapOffset + 24, 28); put16(mapOffset + 26, 50);
	put16(mapOffset + 28, 0);
	std::memcpy(fork.data() + mapOffset + 30, "alis", 4);
	put16(mapOffset + 34, 0); put16(mapOffset + 36, 10);
	put16(mapOffset + 38, 0); put16(mapOffset + 40, 0xffff);
	uint8_t finder[32]{};
	finder[8] = 0x80;
	const bool success = fsetxattr(fd, "com.apple.ResourceFork", fork.data(), fork.size(), 0, 0) == 0 &&
		fsetxattr(fd, "com.apple.FinderInfo", finder, sizeof(finder), 0, 0) == 0;
	close(fd);
	if (!success) unlink(path.c_str());
	return success;
}
}

int main(int argc, char** argv) {
	if (argc != 2 && argc != 4)
		return 1;
	TemporaryRoot root;
	if (!root.create()) {
		std::perror("creating temporary Classic volume");
		return 1;
	}
	void* library = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
	if (!library) {
		std::fprintf(stderr, "cannot load InterfaceLib: %s\n", dlerror());
		return 1;
	}
	if (argc == 4) {
		using Configure = void (*)(const char*, const char*);
		const auto configure = reinterpret_cast<Configure>(
			dlsym(library, "classix_configure_filesystem"));
		const auto configureColor = reinterpret_cast<Configure>(
			dlsym(library, "classix_configure_color_manager"));
		if (!configure || !configureColor) return 1;
		configure(argv[2], argv[3]);
		configureColor(argv[2], argv[3]);
	}
	using Load = InterfaceLib::Globals* (*)(Common::Allocator*, OSEnvironment::Managers*);
	using Call = void (*)(InterfaceLib::Globals*, PPCVM::MachineState*);
	using Unload = void (*)(InterfaceLib::Globals*);
	const auto load = reinterpret_cast<Load>(dlsym(library, "LibraryLoad"));
	const auto make = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_FSMakeFSSpec"));
	const auto createResource = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_FSpCreateResFile"));
	const auto openResource = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_FSpOpenResFile"));
	const auto openNamedResource = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_OpenResFile"));
	const auto createHierResource = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_HCreateResFile"));
	const auto openHierResource = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_HOpenResFile"));
	const auto addResource = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_AddResource"));
	const auto updateResource = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_UpdateResFile"));
	const auto changedResource = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_ChangedResource"));
	const auto writeResource = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_WriteResource"));
	const auto closeResource = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_CloseResFile"));
	const auto getResource = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_GetResource"));
	const auto getFCB = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_PBGetFCBInfoSync"));
	const auto getCat = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_PBGetCatInfoSync"));
	const auto getFInfo = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_FSpGetFInfo"));
	const auto setFInfo = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_FSpSetFInfo"));
	const auto resolveAlias = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_ResolveAliasFile"));
	const auto newAlias = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_NewAlias"));
	const auto newMinimalAlias = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_NewAliasMinimal"));
	const auto resolveRecord = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_ResolveAlias"));
	const auto disposeHandle = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_DisposeHandle"));
	const auto munger = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_Munger"));
	const auto getHandleSize = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_GetHandleSize"));
	const auto resError = reinterpret_cast<Call>(dlsym(library, "InterfaceLib_ResError"));
	const auto unload = reinterpret_cast<Unload>(dlsym(library, "LibraryUnload"));
	if (!load || !make || !createResource || !openResource || !openNamedResource ||
			!createHierResource || !openHierResource || !addResource ||
			!updateResource || !changedResource || !writeResource || !closeResource ||
			!getResource || !getFCB || !getCat || !getFInfo || !setFInfo ||
			!resolveAlias || !newAlias || !newMinimalAlias || !resolveRecord || !disposeHandle ||
			!munger || !getHandleSize ||
			!resError || !unload) {
		std::fprintf(stderr, "InterfaceLib is missing a File Manager entry point\n");
		return 1;
	}
	GuestMemory memory;
	std::string error;
	if (!memory.init(true, error)) {
		std::fprintf(stderr, "cannot initialize guest memory: %s\n", error.c_str());
		return 1;
	}
	ClassixGuestAllocator allocator(memory);
	OSEnvironment::NativeThreadManager threads;
	OSEnvironment::Managers managers(allocator, threads);
	auto* globals = load(&allocator, &managers);
	auto* storage = allocator.Allocate(Common::AllocationDetails("FSSpec test", 512), 512);
	auto* name = storage;
	auto* spec = storage + 257;
	const uint32_t nameAddress = allocator.ToIntPtr(name);
	const uint32_t specAddress = allocator.ToIntPtr(spec);
	PPCVM::MachineState state{};
	auto setName = [&](const char* text) {
		const size_t length = std::strlen(text);
		name[0] = static_cast<uint8_t>(length);
		std::memcpy(name + 1, text, length);
	};
	auto invoke = [&](int16_t volume, int32_t directory, uint32_t input, uint32_t output) {
		state.r3 = static_cast<uint32_t>(static_cast<int32_t>(volume));
		state.r4 = static_cast<uint32_t>(directory);
		state.r5 = input;
		state.r6 = output;
		make(globals, &state);
		return static_cast<int32_t>(state.r3);
	};
	auto matches = [&](const char* text) {
		const uint8_t header[] = {0xff, 0x9c, 0, 0, 0, 2};
		return std::memcmp(spec, header, sizeof(header)) == 0 &&
			spec[6] == std::strlen(text) &&
			std::memcmp(spec + 7, text, spec[6]) == 0;
	};

	bool ok = true;
	setName("Example");
	std::memset(spec, 0xcc, 70);
	ok &= check(invoke(-100, 2, nameAddress, specAddress) == 0 && matches("Example"),
		"existing file");
	setName("Missing");
	std::memset(spec, 0xcc, 70);
	ok &= check(invoke(0, 2, nameAddress, specAddress) == -43 && matches("Missing"),
		"missing file must return a usable spec and fnfErr");
	ok &= check(access((root.root + "/Missing").c_str(), F_OK) != 0,
		"lookup must not create the file");
	ok &= check(invoke(-99, 2, nameAddress, specAddress) == -35, "invalid volume");
	ok &= check(invoke(-100, 3, nameAddress, specAddress) == -120, "unsupported directory");
	ok &= check(invoke(-100, 2, 0, specAddress) == -50, "invalid name pointer");
	ok &= check(invoke(-100, 2, nameAddress, 0) == -50, "invalid output pointer");
	setName("parent:child");
	ok &= check(invoke(-100, 2, nameAddress, specAddress) == -35, "unknown volume name");
	setName("Macintosh HD:private");
	ok &= check(invoke(-100, 2, nameAddress, specAddress) == 0 &&
		spec[6] == 7 && std::memcmp(spec + 7, "private", 7) == 0,
		"absolute Classic path resolves from the host volume root");
	setName("12345678901234567890123456789012");
	ok &= check(invoke(-100, 2, nameAddress, specAddress) == -37, "overlong name");
	setName("Link");
	ok &= check(invoke(-100, 2, nameAddress, specAddress) == -54, "symlink");
	const uint32_t readOnly = memory.find_free(4096, 0x30000000, 0x40000000);
	if (!readOnly || !memory.map(readOnly, 4096, GuestMemory::kRead | GuestMemory::kWrite) ||
			!memory.protect(readOnly, 4096, GuestMemory::kRead)) {
		std::fprintf(stderr, "cannot map read-only guest memory\n");
		ok = false;
	} else {
		setName("Example");
		ok &= check(invoke(-100, 2, nameAddress, readOnly) == -50, "read-only output");
		storage[400] = 0xcc;
		state = {};
		state.r3 = specAddress;
		state.r5 = allocator.ToIntPtr(storage + 400);
		state.r6 = readOnly;
		resolveAlias(globals, &state);
		ok &= check(static_cast<int32_t>(state.r3) == -50 && storage[400] == 0xcc,
			"ResolveAliasFile validates both writable Boolean outputs before writing");
		state.r3 = readOnly;
		state.r6 = allocator.ToIntPtr(storage + 401);
		resolveAlias(globals, &state);
		ok &= check(static_cast<int32_t>(state.r3) == -50,
			"ResolveAliasFile rejects a read-only in/out specification");
		memory.unmap(readOnly, 4096);
	}

	auto create = [&](uint32_t address, uint32_t creator, uint32_t type, int16_t script) {
		state = {};
		state.r3 = address;
		state.r4 = creator;
		state.r5 = type;
		state.r6 = static_cast<uint32_t>(static_cast<int32_t>(script));
		createResource(globals, &state);
		resError(globals, &state);
		return static_cast<int32_t>(state.r3);
	};
	globals->classixApplicationDirectory = root.application;
	globals->classixDefaultDirectory = 3;
	setName(":Pilots");
	ok &= check(invoke(-100, 0, nameAddress, specAddress) == 0 &&
		spec[5] == 3 && spec[6] == 6 && std::memcmp(spec + 7, "Pilots", 6) == 0,
		"relative path resolves beside application");
	setName(":Pilots:Pilot");
	ok &= check(invoke(0, 0, nameAddress, specAddress) == -43 &&
		spec[6] == 5 && std::memcmp(spec + 7, "Pilot", 5) == 0,
		"nested missing file returns a usable specification");
	const uint32_t pilotDirectory = (uint32_t{spec[2]} << 24) | (uint32_t{spec[3]} << 16) |
		(uint32_t{spec[4]} << 8) | spec[5];
	ok &= check(pilotDirectory > 3 && create(specAddress, 0x54455354, 0x70726566, 0) == 0 &&
		access(root.pilotResource.c_str(), F_OK) == 0,
		"nested specification creates a resource file in its actual directory");
	setName(":Pilots:Hier");
	state = {}; state.r3 = 0; state.r4 = 0; state.r5 = nameAddress;
	createHierResource(globals, &state);
	resError(globals, &state);
	ok &= check(static_cast<int32_t>(state.r3) == 0 &&
		access((root.pilots + "/Hier").c_str(), F_OK) == 0,
		"HCreateResFile creates an application-relative resource file");
	state = {}; state.r3 = 0; state.r4 = 0; state.r5 = nameAddress; state.r6 = 3;
	openHierResource(globals, &state);
	const int32_t hierReference = static_cast<int32_t>(state.r3);
	resError(globals, &state);
	ok &= check(hierReference > 0 && static_cast<int32_t>(state.r3) == 0,
		"HOpenResFile opens an application-relative resource file for writing");
	if (hierReference > 0) {
		state = {}; state.r3 = hierReference;
		closeResource(globals, &state);
	}
	ok &= check(unlink((root.pilots + "/Hier").c_str()) == 0,
		"remove hierarchical resource fixture");
	setName(":Pilots:Pilot");
	state = {};
	state.r3 = nameAddress;
	openNamedResource(globals, &state);
	const int32_t namedReference = static_cast<int32_t>(state.r3);
	resError(globals, &state);
	ok &= check(namedReference > 0 && state.r3 == 0 &&
		managers.ResourceManager().CurrentResourceFile() == namedReference,
		"OpenResFile resolves a relative resource fork");
	setName(":Pilots:Missing");
	state.r3 = nameAddress;
	openNamedResource(globals, &state);
	const int32_t missingReference = static_cast<int32_t>(state.r3);
	resError(globals, &state);
	ok &= check(missingReference == -1 && static_cast<int32_t>(state.r3) == -43 &&
		managers.ResourceManager().CurrentResourceFile() == namedReference,
		"OpenResFile reports a missing file without changing the current catalog");
	setName("Pilot");
	ok &= check(invoke(-100, pilotDirectory, nameAddress, specAddress) == 0,
		"directory ID resolves the same file");
	setName(":Pilots::Pilots:Pilot");
	ok &= check(invoke(-100, 0, nameAddress, specAddress) == 0,
		"relative parent component resolves within the application directory");
	setName("::outside");
	ok &= check(invoke(-100, 0, nameAddress, specAddress) == -43,
		"relative parent can reach the application's parent directory");
	setName(":Link:Pilot");
	ok &= check(invoke(-100, 0, nameAddress, specAddress) == 0,
		"nested path follows a directory symlink");
	setName(":Missing:Pilot");
	ok &= check(invoke(-100, 0, nameAddress, specAddress) == -120,
		"missing intermediate directory reports dirNFErr");
	setName(":Caf\x8e");
	ok &= check(invoke(-100, 0, nameAddress, specAddress) == 0 &&
		spec[6] == 4 && spec[10] == 0x8e, "MacRoman name resolves on UTF-8 filesystem");
	const passwd* user = getpwuid(getuid());
	if (user && user->pw_dir) {
		globals->classixApplicationDirectory = user->pw_dir;
		setName(":Library");
		ok &= check(invoke(-100, 0, nameAddress, specAddress) == -54,
			"application-relative lookup cannot expose the real home Library");
		setName(":.ssh");
		ok &= check(invoke(-100, 0, nameAddress, specAddress) == -54,
			"application-relative lookup cannot expose home dot-files");
		setName(":library");
		ok &= check(invoke(-100, 0, nameAddress, specAddress) == -54,
			"home Library protection is case-insensitive");
		char home[PATH_MAX];
		if (realpath(user->pw_dir, home) && home[0] == '/' && home[1]) {
			const uint32_t homeDirectory = globals->classixNextDirectoryID++;
			globals->classixDirectories.emplace(homeDirectory,
				std::make_pair(3, std::string(home + 1)));
			globals->classixApplicationDirectory = "/";
			setName("Library");
			ok &= check(invoke(-100, homeDirectory, nameAddress, specAddress) == -54,
				"root application directory cannot expose the real home Library");
			globals->classixDirectories.erase(homeDirectory);
		}
		globals->classixApplicationDirectory = root.application;
	}
	globals->classixDefaultDirectory = 2;
	auto aliasSpec = [&](int16_t volume, uint32_t directory, const char* text) {
		std::memset(spec, 0xcc, 70);
		spec[0] = uint16_t(volume) >> 8; spec[1] = volume;
		spec[2] = directory >> 24; spec[3] = directory >> 16;
		spec[4] = directory >> 8; spec[5] = directory;
		spec[6] = static_cast<uint8_t>(std::strlen(text));
		std::memcpy(spec + 7, text, spec[6]);
	};
	if (std::getenv("COCAINE_TEST_CLASSIX_ALIAS")) {
		auto* result = storage + 400;
		const uint32_t resultAddress = allocator.ToIntPtr(result);
		auto newRecord = [&](bool minimal, uint32_t source) {
			state = {};
			state.r3 = minimal ? specAddress : source;
			state.r4 = minimal ? resultAddress : specAddress;
			state.r5 = resultAddress;
			(minimal ? newMinimalAlias : newAlias)(globals, &state);
			return static_cast<int32_t>(state.r3);
		};
		aliasSpec(-100, 2, "Example");
		ok &= check(newRecord(false, 0) == 0, "NewAlias creates a Leopard alias handle");
		const uint32_t handle = uint32_t(result[0]) << 24 | uint32_t(result[1]) << 16 |
			uint32_t(result[2]) << 8 | result[3];
		const uint32_t initialData = allocator.ToPointer<Common::UInt32>(handle)->Get();
		const size_t initialSize = allocator.GetDetails(initialData)->Size() -
			allocator.GetAllocationOffset(initialData);
		std::memset(spec, 0, 70);
		state = {};
		state.r4 = handle;
		state.r5 = specAddress;
		state.r6 = resultAddress + 4;
		resolveRecord(globals, &state);
		ok &= check(static_cast<int32_t>(state.r3) == 0 && matches("Example") && !result[4],
			"ResolveAlias maps a Leopard alias back to the Classix specification");
		storage[399] = 0;
		state = {}; state.r3 = handle; state.r4 = static_cast<uint32_t>(initialSize);
		state.r7 = allocator.ToIntPtr(storage + 399); state.r8 = 1;
		munger(globals, &state);
		ok &= check(state.r3 == initialSize + 1,
			"Munger grows the alias handle without changing its record");
		const std::string renamed = root.root + "/Example-Renamed";
		if (rename(root.existing.c_str(), renamed.c_str()) != 0) return 1;
		state = {}; state.r4 = handle; state.r5 = specAddress; state.r6 = resultAddress + 4;
		resolveRecord(globals, &state);
		ok &= check(static_cast<int32_t>(state.r3) == 0 && matches("Example-Renamed") && result[4],
			"ResolveAlias updates a renamed target and resizes its handle");
		const uint32_t updatedData = allocator.ToPointer<Common::UInt32>(handle)->Get();
		ok &= check(updatedData != initialData &&
			allocator.GetDetails(updatedData)->Size() > initialSize,
			"a larger updated alias retains its master pointer");
		state = {}; state.r3 = handle; getHandleSize(globals, &state);
		ok &= check(state.r3 == allocator.GetDetails(updatedData)->Size(),
			"ResolveAlias updates the size of a Munger-resized handle");
		if (rename(renamed.c_str(), root.existing.c_str()) != 0) return 1;
		state = {}; state.r3 = handle; disposeHandle(globals, &state);
		aliasSpec(-100, 2, "Example");
		ok &= check(newRecord(false, specAddress) == 0,
			"NewAlias accepts a source specification");
		const uint32_t relative = uint32_t(result[0]) << 24 | uint32_t(result[1]) << 16 |
			uint32_t(result[2]) << 8 | result[3];
		state = {}; state.r3 = specAddress; state.r4 = relative; state.r5 = specAddress;
		state.r6 = resultAddress + 4; resolveRecord(globals, &state);
		ok &= check(static_cast<int32_t>(state.r3) == 0 && matches("Example"),
			"ResolveAlias accepts a source specification");
		state = {}; state.r3 = relative; disposeHandle(globals, &state);
		ok &= check(newRecord(true, 0) == 0, "NewAliasMinimal creates an alias handle");
		const uint32_t minimal = uint32_t(result[0]) << 24 | uint32_t(result[1]) << 16 |
			uint32_t(result[2]) << 8 | result[3];
		state = {}; state.r4 = minimal; state.r5 = specAddress;
		state.r6 = resultAddress + 4; resolveRecord(globals, &state);
		ok &= check(static_cast<int32_t>(state.r3) == 0 && matches("Example"),
			"ResolveAlias resolves a minimal alias");
		state = {}; state.r3 = minimal; disposeHandle(globals, &state);
		aliasSpec(-100, 2, "");
		ok &= check(newRecord(false, 0) == 0, "NewAlias accepts the volume root");
		const uint32_t rootHandle = uint32_t(result[0]) << 24 | uint32_t(result[1]) << 16 |
			uint32_t(result[2]) << 8 | result[3];
		std::memset(spec, 0, 70);
		state = {}; state.r4 = rootHandle; state.r5 = specAddress; state.r6 = resultAddress + 4;
		resolveRecord(globals, &state);
		ok &= check(static_cast<int32_t>(state.r3) == 0 && spec[5] == 2 && spec[6] == 0,
			"ResolveAlias returns a directory-only specification for the volume root");
		state = {}; state.r3 = rootHandle; disposeHandle(globals, &state);
		aliasSpec(-100, 2, "Missing");
		std::memset(result, 0xcc, 4);
		ok &= check(newRecord(false, 0) == -43 && result[0] == 0xcc,
			"NewAlias reports a missing target without changing the output");
		aliasSpec(-100, 2, "Link");
		ok &= check(newRecord(false, 0) == -54,
			"NewAlias rejects symlinks");
		state = {}; state.r4 = 1; state.r5 = specAddress; state.r6 = resultAddress;
		resolveRecord(globals, &state);
		ok &= check(static_cast<int32_t>(state.r3) == -50,
			"ResolveAlias rejects an invalid handle");
		char outside[] = "/tmp/cocaine-alias-outside-XXXXXX";
		const int outsideFd = mkstemp(outside);
		if (outsideFd < 0) return 1;
		ClassixFilesystemClient client(argv[2], argv[3]);
		std::vector<uint8_t> foreign;
		const int16_t remoteError = client.new_alias(outsideFd, -1, foreign);
		close(outsideFd);
		if (remoteError) { unlink(outside); return 1; }
		uint8_t* foreignHandle = allocator.Allocate(
			Common::AllocationDetails("foreign alias", foreign.size() + 4), foreign.size() + 4);
		const uint32_t foreignAddress = allocator.ToIntPtr(foreignHandle);
		*reinterpret_cast<Common::UInt32*>(foreignHandle) = foreignAddress + 4;
		std::memcpy(foreignHandle + 4, foreign.data(), foreign.size());
		std::memset(spec, 0xcc, 70);
		state = {}; state.r4 = foreignAddress; state.r5 = specAddress; state.r6 = resultAddress;
		resolveRecord(globals, &state);
		ok &= check(static_cast<int32_t>(state.r3) == 0 && spec[6] > 0,
			"ResolveAlias can reach a target outside the application folder");
		state = {}; state.r3 = foreignAddress; disposeHandle(globals, &state);
		unlink(outside);
	}
	{
	auto* finfo = storage + 420;
	const uint32_t finfoAddress = allocator.ToIntPtr(finfo);
	auto getInfo = [&](uint32_t input, uint32_t output) {
		state = {};
		state.r3 = input;
		state.r4 = output;
		getFInfo(globals, &state);
		return static_cast<int32_t>(state.r3);
	};
	auto setInfo = [&](uint32_t input, uint32_t info) {
		state = {}; state.r3 = input; state.r4 = info; setFInfo(globals, &state);
		return static_cast<int32_t>(state.r3);
	};
	auto failedInfo = [&](int16_t expected, const char* message) {
		std::memset(finfo, 0xcc, 18);
		return check(getInfo(specAddress, finfoAddress + 1) == expected &&
			std::memcmp(finfo, "\xcc\xcc\xcc\xcc\xcc\xcc\xcc\xcc\xcc"
				"\xcc\xcc\xcc\xcc\xcc\xcc\xcc\xcc\xcc", 18) == 0, message);
	};
	uint8_t metadata[32]{};
	std::memcpy(metadata, "TYPECREA", 8);
	metadata[8] = 0x41; metadata[9] = 0x20;
	metadata[10] = 0x12; metadata[11] = 0x34;
	metadata[12] = 0x56; metadata[13] = 0x78;
	metadata[14] = 0x9a; metadata[15] = 0xbc;
	metadata[16] = 0xde;
	if (setxattr(root.existing.c_str(), "com.apple.FinderInfo",
			metadata, sizeof(metadata), 0, 0) != 0 ||
		getxattr(root.existing.c_str(), "com.apple.FinderInfo",
			metadata, sizeof(metadata), 0, 0) != sizeof(metadata)) return 1;
	aliasSpec(-100, 2, "Example");
	std::memset(finfo, 0xcc, 18);
	ok &= check(getInfo(specAddress, finfoAddress + 1) == 0 &&
		finfo[0] == 0xcc && finfo[17] == 0xcc &&
		std::memcmp(finfo + 1, metadata, 16) == 0,
		"FSpGetFInfo returns all 16 Finder bytes without changing surrounding memory");
	ok &= check(getInfo(specAddress, specAddress - 16) == 0 &&
		std::memcmp(spec - 16, metadata, 16) == 0 &&
		spec[6] == 7 && std::memcmp(spec + 7, "Example", 7) == 0,
		"FSpGetFInfo permits an output buffer immediately before the specification");
	uint8_t unchanged[32]{};
	ok &= check(getxattr(root.existing.c_str(), "com.apple.FinderInfo",
		unchanged, sizeof(unchanged), 0, 0) == sizeof(unchanged) &&
		std::memcmp(unchanged, metadata, sizeof(metadata)) == 0,
		"FSpGetFInfo leaves extended Finder metadata unchanged");
	std::memcpy(finfo, metadata, 16);
	std::memcpy(finfo, "NEW2TEST", 8);
	ok &= check(setInfo(specAddress, finfoAddress) == 0 &&
		getxattr(root.existing.c_str(), "com.apple.FinderInfo", unchanged, sizeof(unchanged), 0, 0) ==
			sizeof(unchanged) && std::memcmp(unchanged, finfo, 16) == 0 &&
		std::memcmp(unchanged + 16, metadata + 16, 16) == 0,
		"FSpSetFInfo writes Finder metadata without changing extended metadata");
	if (removexattr(root.existing.c_str(), "com.apple.FinderInfo", 0) != 0) return 1;
	aliasSpec(0, 2, "Example");
	std::memset(finfo, 0xcc, 18);
	const uint8_t zeroFinder[16]{};
	ok &= check(getInfo(specAddress, finfoAddress + 1) == 0 &&
		std::memcmp(finfo + 1, zeroFinder, sizeof(zeroFinder)) == 0,
		"FSpGetFInfo returns zeroed FinderInfo when the attribute is absent");
	std::memcpy(finfo, "TYPECREA", 8);
	std::memset(finfo + 8, 0, 8);
	ok &= check(setInfo(specAddress, finfoAddress) == 0 &&
		getInfo(specAddress, finfoAddress + 16) == 0 &&
		std::memcmp(finfo, finfo + 16, 16) == 0,
		"FSpSetFInfo creates absent Finder metadata");
	if (removexattr(root.existing.c_str(), "com.apple.FinderInfo", 0) != 0) return 1;
	aliasSpec(-100, pilotDirectory, "Pilot");
	uint8_t pilotInfo[32]{};
	if (getxattr(root.pilotResource.c_str(), "com.apple.FinderInfo",
			pilotInfo, sizeof(pilotInfo), 0, 0) != sizeof(pilotInfo)) return 1;
	ok &= check(getInfo(specAddress, finfoAddress) == 0 &&
		std::memcmp(finfo, pilotInfo, 16) == 0,
		"FSpGetFInfo resolves nested directory IDs and existing file metadata");
	uint8_t folderInfo[32]{};
	folderInfo[8] = 0x40;
	folderInfo[11] = 0x12;
	if (setxattr(root.pilots.c_str(), "com.apple.FinderInfo",
			folderInfo, sizeof(folderInfo), 0, 0) != 0 ||
		getxattr(root.pilots.c_str(), "com.apple.FinderInfo",
			folderInfo, sizeof(folderInfo), 0, 0) != sizeof(folderInfo)) return 1;
	aliasSpec(-100, 3, "Pilots");
	ok &= check(getInfo(specAddress, finfoAddress) == 0 &&
		std::memcmp(finfo, folderInfo, 16) == 0,
		"FSpGetFInfo returns directory FinderInfo");
	aliasSpec(-100, pilotDirectory, "");
	ok &= check(getInfo(specAddress, finfoAddress) == 0 &&
		std::memcmp(finfo, folderInfo, 16) == 0,
		"FSpGetFInfo accepts a directory-ID-only specification");
	finfo[11] = 0x34;
	ok &= check(setInfo(specAddress, finfoAddress) == 0 &&
		getInfo(specAddress, finfoAddress + 16) == 0 && finfo[27] == 0x34,
		"FSpSetFInfo accepts a directory-ID-only specification");
	if (removexattr(root.pilots.c_str(), "com.apple.FinderInfo", 0) != 0) return 1;
	aliasSpec(-100, 3, "Caf\x8e");
	ok &= check(getInfo(specAddress, finfoAddress) == 0,
		"FSpGetFInfo converts MacRoman names");
	aliasSpec(-99, 2, "Example");
	ok &= failedInfo(-35, "FSpGetFInfo reports an unknown volume without writing");
	aliasSpec(-100, UINT32_MAX, "Example");
	ok &= failedInfo(-120, "FSpGetFInfo reports an unknown directory without writing");
	const uint32_t vanished = globals->classixNextDirectoryID++;
	globals->classixDirectories.emplace(vanished, std::make_pair(3, "Missing"));
	aliasSpec(-100, vanished, "Example");
	ok &= failedInfo(-120, "FSpGetFInfo reports a missing parent directory");
	globals->classixDirectories.erase(vanished);
	aliasSpec(-100, 2, "Missing");
	ok &= failedInfo(-43, "FSpGetFInfo reports a missing file without writing");
	aliasSpec(-100, 2, "Link");
	ok &= failedInfo(-54, "FSpGetFInfo does not follow a final symlink");
	ok &= check(setInfo(specAddress, finfoAddress) == -54,
		"FSpSetFInfo does not follow a final symlink");
	aliasSpec(-100, 2, "../Example");
	ok &= failedInfo(-37, "FSpGetFInfo rejects path traversal");
	aliasSpec(-100, 2, "Bad:Name");
	ok &= failedInfo(-37, "FSpGetFInfo rejects a colon path in a leaf name");
	aliasSpec(-100, 2, "Example");
	spec[8] = 0;
	ok &= failedInfo(-37, "FSpGetFInfo rejects embedded NULs");
	aliasSpec(-100, 2, "12345678901234567890123456789012");
	ok &= failedInfo(-37, "FSpGetFInfo rejects overlong names");
	const uint32_t linked = globals->classixNextDirectoryID++;
	globals->classixDirectories.emplace(linked, std::make_pair(3, "Link"));
	aliasSpec(-100, linked, "Pilot");
	std::memset(finfo, 0xcc, 16);
	const int32_t linkedResult = getInfo(specAddress, finfoAddress);
	ok &= check(linkedResult == 0,
		"FSpGetFInfo follows intermediate symlinks");
	globals->classixDirectories.erase(linked);
	if (user && user->pw_dir) {
		globals->classixApplicationDirectory = user->pw_dir;
		aliasSpec(-100, 3, "Library");
		ok &= failedInfo(-54, "FSpGetFInfo protects the host home Library");
		ok &= check(setInfo(specAddress, finfoAddress) == -54,
			"FSpSetFInfo protects the host home Library");
		aliasSpec(-100, 3, ".ssh");
		ok &= failedInfo(-54, "FSpGetFInfo protects host home dot-files");
		globals->classixApplicationDirectory = root.application;
	}
	aliasSpec(-100, 2, "Example");
	std::memset(finfo, 0xcc, 16);
	ok &= check(getInfo(0, finfoAddress) == -50 &&
		getInfo(UINT32_MAX, finfoAddress) == -50 &&
		getInfo(specAddress, 0) == -50 &&
		getInfo(specAddress, UINT32_MAX) == -50 && finfo[0] == 0xcc,
		"FSpGetFInfo validates input and output pointers");
	ok &= check(setInfo(specAddress, 0) == -50 && setInfo(specAddress, UINT32_MAX) == -50,
		"FSpSetFInfo validates its input buffer");
	const std::string hardLink = root.root + "/HardLink";
	if (link(root.existing.c_str(), hardLink.c_str()) != 0) return 1;
	ok &= check(setInfo(specAddress, finfoAddress) == -54,
		"FSpSetFInfo rejects multiply-linked files");
	if (unlink(hardLink.c_str()) != 0) return 1;
	const uint32_t readOnlySpec = memory.find_free(8192, 0x30000000, 0x40000000);
	if (!readOnlySpec || !memory.map(readOnlySpec, 4096, GuestMemory::kRead | GuestMemory::kWrite)) {
		ok = false;
	} else {
		std::memcpy(memory.host(readOnlySpec), spec, 70);
		std::memcpy(memory.host(readOnlySpec + 4096 - 14), spec, 14);
		if (!memory.protect(readOnlySpec, 4096, GuestMemory::kRead)) {
			ok = false;
		} else {
			ok &= check(getInfo(readOnlySpec, finfoAddress) == 0 &&
				getInfo(specAddress, readOnlySpec) == -50 &&
				getInfo(readOnlySpec + 4096 - 14, finfoAddress) == 0 &&
				getInfo(readOnlySpec + 4096 - 6, finfoAddress) == -50,
				"FSpGetFInfo accepts read-only input but requires writable output");
			ok &= check(setInfo(specAddress, readOnlySpec) == 0,
				"FSpSetFInfo accepts read-only guest input");
			if (removexattr(root.existing.c_str(), "com.apple.FinderInfo", 0) != 0) return 1;
		}
		memory.unmap(readOnlySpec, 4096);
	}
	}
	const uint32_t folderAddress = allocator.ToIntPtr(storage + 401);
	const uint32_t aliasedAddress = allocator.ToIntPtr(storage + 402);
	auto resolveAt = [&](uint32_t input, uint32_t folder, uint32_t aliased, bool chains) {
		state = {};
		state.r3 = input;
		state.r4 = chains;
		state.r5 = folder;
		state.r6 = aliased;
		resolveAlias(globals, &state);
		return static_cast<int32_t>(state.r3);
	};
	auto expectResolution = [&](int32_t expected, bool folder, bool chains, const char* message) {
		uint8_t saved[70];
		std::memcpy(saved, spec, sizeof(saved));
		std::memset(storage + 400, 0xcc, 4);
		const int32_t result = resolveAt(specAddress, folderAddress, aliasedAddress, chains);
		return check(result == expected && std::memcmp(saved, spec, sizeof(saved)) == 0 &&
			storage[400] == 0xcc && storage[403] == 0xcc &&
			storage[401] == (expected == 0 ? uint8_t(folder) : 0xcc) &&
			storage[402] == (expected == 0 ? 0 : 0xcc), message);
	};
	aliasSpec(-100, 2, "Example");
	ok &= expectResolution(0, false, false, "ResolveAliasFile accepts an ordinary file without FinderInfo");
	ok &= expectResolution(0, false, true, "ResolveAliasFile accepts either chain setting for a non-alias");
	aliasSpec(-100, 3, "Pilots");
	ok &= expectResolution(0, true, true, "ResolveAliasFile recognizes an ordinary directory");
	aliasSpec(0, pilotDirectory, "Pilot");
	ok &= expectResolution(0, false, true, "ResolveAliasFile uses the shared nested-directory mapping");
	aliasSpec(0, 0, "Example");
	ok &= expectResolution(0, false, true, "ResolveAliasFile accepts the default volume and directory");
	aliasSpec(-100, 3, "Caf\x8e");
	ok &= expectResolution(0, true, true, "ResolveAliasFile converts MacRoman names");
	aliasSpec(-100, 2, "");
	ok &= expectResolution(0, true, true, "ResolveAliasFile accepts a directory-ID-only specification");
	aliasSpec(-99, 2, "Example");
	ok &= expectResolution(-35, false, true, "ResolveAliasFile reports nsvErr");
	aliasSpec(-100, UINT32_MAX, "Example");
	ok &= expectResolution(-120, false, true, "ResolveAliasFile reports dirNFErr");
	const uint32_t missingDirectory = globals->classixNextDirectoryID++;
	globals->classixDirectories.emplace(missingDirectory, std::make_pair(3, "Missing"));
	aliasSpec(-100, missingDirectory, "Pilot");
	ok &= expectResolution(-120, false, true,
		"ResolveAliasFile reports dirNFErr when a mapped parent no longer exists");
	globals->classixDirectories.erase(missingDirectory);
	aliasSpec(-100, 2, "Missing");
	ok &= expectResolution(-43, false, true, "ResolveAliasFile reports fnfErr without modifying outputs");
	aliasSpec(-100, 2, "../Example");
	ok &= expectResolution(-37, false, true, "ResolveAliasFile rejects path traversal in a leaf name");
	aliasSpec(-100, 2, "Bad:Name");
	ok &= expectResolution(-37, false, true, "ResolveAliasFile rejects colon paths in a leaf name");
	aliasSpec(-100, 2, "12345678901234567890123456789012");
	ok &= expectResolution(-37, false, true, "ResolveAliasFile rejects an overlong HFS name");
	aliasSpec(-100, 2, "Example");
	spec[8] = 0;
	ok &= expectResolution(-37, false, true, "ResolveAliasFile rejects embedded NULs");
	aliasSpec(-100, 2, "Link");
	ok &= expectResolution(-54, false, true, "ResolveAliasFile does not follow a final symlink");
	const uint32_t linkedDirectory = globals->classixNextDirectoryID++;
	globals->classixDirectories.emplace(linkedDirectory, std::make_pair(3, "Link"));
	aliasSpec(-100, linkedDirectory, "Pilot");
	ok &= expectResolution(0, false, true,
		"ResolveAliasFile follows an intermediate directory symlink");
	globals->classixDirectories.erase(linkedDirectory);
	if (user && user->pw_dir) {
		globals->classixApplicationDirectory = user->pw_dir;
		aliasSpec(-100, 3, "Library");
		ok &= expectResolution(-54, false, true, "ResolveAliasFile protects the host home Library");
		aliasSpec(-100, 3, ".ssh");
		ok &= expectResolution(-54, false, true, "ResolveAliasFile protects host home dot-files");
		globals->classixApplicationDirectory = root.application;
	}
	aliasSpec(-100, 2, "Example");
	std::memset(storage + 400, 0xcc, 4);
	ok &= check(resolveAt(0, folderAddress, aliasedAddress, true) == -50 &&
		resolveAt(UINT32_MAX, folderAddress, aliasedAddress, true) == -50 &&
		resolveAt(specAddress, 0, aliasedAddress, true) == -50 &&
		resolveAt(specAddress, folderAddress, UINT32_MAX, true) == -50 &&
		resolveAt(specAddress, specAddress + 69, aliasedAddress, true) == -50 &&
		resolveAt(specAddress, folderAddress, folderAddress, true) == -50 &&
		storage[401] == 0xcc && storage[402] == 0xcc,
		"ResolveAliasFile rejects inaccessible and overlapping buffers atomically");
	uint8_t aliasFinder[32]{};
	std::memcpy(aliasFinder, "alisTEST", 8);
	if (setxattr(root.existing.c_str(), "com.apple.FinderInfo",
			aliasFinder, sizeof(aliasFinder), 0, 0) != 0) return 1;
	ok &= expectResolution(0, false, true,
		"ResolveAliasFile does not infer aliases from file type");
	aliasFinder[8] = 0x80;
	if (setxattr(root.existing.c_str(), "com.apple.FinderInfo",
			aliasFinder, sizeof(aliasFinder), 0, 0) != 0) return 1;
	const int16_t currentResourceFile = managers.ResourceManager().CurrentResourceFile();
	std::memset(storage + 400, 0xcc, 4);
	const int32_t malformedAliasError = resolveAt(specAddress, folderAddress, aliasedAddress, true);
	ok &= check(malformedAliasError != 0 && storage[401] == 0xcc && storage[402] == 0xcc,
		"ResolveAliasFile rejects a malformed Finder alias without changing outputs");
	uint8_t retainedFinder[32]{};
	ok &= check(getxattr(root.existing.c_str(), "com.apple.FinderInfo",
		retainedFinder, sizeof(retainedFinder), 0, 0) == sizeof(retainedFinder) &&
		std::memcmp(retainedFinder, aliasFinder, sizeof(aliasFinder)) == 0 &&
		managers.ResourceManager().CurrentResourceFile() == currentResourceFile,
		"ResolveAliasFile preserves Finder metadata and the current resource file");
	if (removexattr(root.existing.c_str(), "com.apple.FinderInfo", 0) != 0) return 1;
	if (std::getenv("COCAINE_TEST_CLASSIX_ALIAS")) {
		ClassixFilesystemClient client(argv[2], argv[3]);
		const std::string first = root.root + "/Alias";
		const std::string chain = root.root + "/Chain";
		const std::string directory = root.root + "/FolderAlias";
		const std::string foreign = root.root + "/ForeignAlias";
		const std::string foreignChain = root.root + "/ForeignChain";
		char outside[] = "/tmp/cocaine-finder-outside-XXXXXX";
		const int outsideFd = mkstemp(outside);
		if (outsideFd < 0) return 1;
		close(outsideFd);
		if (!createFinderAlias(client, first, root.existing) ||
			!createFinderAlias(client, chain, first) ||
			!createFinderAlias(client, directory, root.pilots) ||
			!createFinderAlias(client, foreign, outside)) return 1;
		testRoot = root.root;
		classix_configure_filesystem(argv[2], argv[3]);
		std::vector<ClassixFileChoice> choices;
		ok &= check(classix_file_choices(globals, 2, openTestRoot, choices) == 0,
			"Standard File enumerates aliases");
		auto choice = [&](const char* name) {
			return std::find_if(choices.begin(), choices.end(), [&](const auto& entry) {
				return entry.name == name;
			});
		};
		const auto fileChoice = choice("Alias");
		const auto folderChoice = choice("FolderAlias");
		ok &= check(fileChoice != choices.end() && !fileChoice->folder &&
			fileChoice->result_name == "Example" &&
			classix_validate_file_choice(globals, 2, *fileChoice, openTestRoot),
			"Standard File resolves a file alias to its target");
		ok &= check(folderChoice != choices.end() && folderChoice->folder &&
			classix_validate_file_choice(globals, 2, *folderChoice, openTestRoot),
			"Standard File can navigate a folder alias");
		const std::string original = root.root + "/Original";
		if (rename(root.existing.c_str(), original.c_str()) != 0) return 1;
		const int replacement = open(root.existing.c_str(), O_CREAT | O_EXCL | O_WRONLY, 0600);
		if (replacement < 0 || close(replacement) != 0) return 1;
		ok &= check(fileChoice != choices.end() &&
			!classix_validate_file_choice(globals, 2, *fileChoice, openTestRoot),
			"Standard File rejects an alias whose target was replaced");
		if (unlink(root.existing.c_str()) != 0 ||
			rename(original.c_str(), root.existing.c_str()) != 0) return 1;
		using Standard = void (*)(InterfaceLib::Globals*, PPCVM::MachineState*, bool,
		                          ClassixOpenRoot, ClassixFileChooser);
		const auto standard = reinterpret_cast<Standard>(dlsym(library, "classix_standard_file"));
		if (!standard) return 1;
		auto* reply = allocator.Allocate(Common::AllocationDetails("alias selection reply", 88), 88);
		const uint32_t previousDirectory = globals->classixStandardFileDirectory;
		globals->classixStandardFileDirectory = 2;
		state = {}; state.r4 = static_cast<uint32_t>(-1); state.r6 = allocator.ToIntPtr(reply);
		standard(globals, &state, true, openTestRoot, selectTestAlias);
		ok &= check(reply[0] == 1 && reply[12] == 7 &&
			std::memcmp(reply + 13, "Example", 7) == 0,
			"Standard File returns the resolved alias target");
		globals->classixStandardFileDirectory = previousDirectory;
		allocator.Deallocate(reply);
		auto resolved = [&](const char* name, bool chains, const char* target, bool isFolder) {
			aliasSpec(-100, 2, name);
			std::memset(storage + 400, 0xcc, 4);
			const int32_t result = resolveAt(specAddress, folderAddress, aliasedAddress, chains);
			return result == 0 && spec[6] == std::strlen(target) &&
				std::memcmp(spec + 7, target, spec[6]) == 0 &&
				storage[401] == isFolder && storage[402] == 1;
		};
		ok &= check(resolved("Alias", true, "Example", false),
			"ResolveAliasFile resolves a Finder alias to a file");
		ok &= check(resolved("FolderAlias", true, "Pilots", true),
			"ResolveAliasFile reports a directory target");
		ok &= check(resolved("Chain", false, "Alias", false),
			"ResolveAliasFile stops after one alias when chains are disabled");
		ok &= check(resolved("Chain", true, "Example", false),
			"ResolveAliasFile follows alias chains");
		const char* outsideName = strrchr(outside, '/') + 1;
		ok &= check(resolved("ForeignAlias", true, outsideName, false),
			"ResolveAliasFile reaches a target outside the application folder");
		unlink(outside);
		aliasSpec(-100, 2, "ForeignAlias");
		std::memset(storage + 400, 0xcc, 4);
		ok &= check(resolveAt(specAddress, folderAddress, aliasedAddress, true) != 0 &&
			storage[401] == 0xcc && storage[402] == 0xcc,
			"ResolveAliasFile reports a missing target without changing outputs");
		if (!createFinderAlias(client, outside, root.existing) ||
			!createFinderAlias(client, foreignChain, outside)) return 1;
		ok &= check(resolved("ForeignChain", true, "Example", false),
			"ResolveAliasFile follows a chain outside the application folder");
		unlink(outside);
		unlink(foreignChain.c_str());
		unlink(foreign.c_str()); unlink(directory.c_str()); unlink(chain.c_str()); unlink(first.c_str());
	}
	const int emptyFd = open(root.emptyPilot.c_str(), O_CREAT | O_EXCL | O_WRONLY, 0600);
	if (emptyFd < 0 || close(emptyFd) != 0) return 1;
	{
	const int pilotFd = open(root.pilotResource.c_str(), O_RDWR | O_NOFOLLOW);
	const char pilotData[] = "plugin data";
	if (pilotFd < 0 || write(pilotFd, pilotData, sizeof(pilotData) - 1) != sizeof(pilotData) - 1)
		return 1;
	struct attrlist forkAttrs{};
	forkAttrs.bitmapcount = ATTR_BIT_MAP_COUNT;
	forkAttrs.fileattr = ATTR_FILE_DATALENGTH | ATTR_FILE_DATAALLOCSIZE |
		ATTR_FILE_RSRCLENGTH | ATTR_FILE_RSRCALLOCSIZE;
	struct __attribute__((packed, aligned(4))) ForkSizes {
		uint32_t length;
		off_t dataLength;
		off_t dataAllocated;
		off_t resourceLength;
		off_t resourceAllocated;
	} pilotSizes{};
	struct stat pilotStatus{};
	uint8_t pilotFinder[32]{};
	if (fgetattrlist(pilotFd, &forkAttrs, &pilotSizes, sizeof(pilotSizes), 0) != 0 ||
		pilotSizes.length != sizeof(pilotSizes) || fstat(pilotFd, &pilotStatus) != 0 ||
		fgetxattr(pilotFd, "com.apple.FinderInfo", pilotFinder, sizeof(pilotFinder), 0, 0) !=
			sizeof(pilotFinder) || close(pilotFd) != 0)
		return 1;
	auto* cat = allocator.Allocate(Common::AllocationDetails("catalog test", 108), 108);
	const uint32_t catAddress = allocator.ToIntPtr(cat);
	auto put16 = [&](size_t offset, uint16_t value) {
		cat[offset] = value >> 8; cat[offset + 1] = value;
	};
	auto put32 = [&](size_t offset, uint32_t value) {
		put16(offset, value >> 16); put16(offset + 2, value);
	};
	auto get16 = [&](size_t offset) {
		return uint16_t(uint16_t(cat[offset]) << 8 | cat[offset + 1]);
	};
	auto get32 = [&](size_t offset) {
		return uint32_t(get16(offset)) << 16 | get16(offset + 2);
	};
	auto catalog = [&](int16_t volume, uint32_t directory, int16_t index, uint32_t namePtr) {
		std::memset(cat, 0, 108);
		put32(12, 0x12345678);
		put32(18, namePtr);
		put16(22, volume);
		put16(28, index);
		put32(48, directory);
		state = {};
		state.r3 = catAddress;
		getCat(globals, &state);
		return static_cast<int32_t>(state.r3);
	};
	setName("Pilots");
	ok &= check(catalog(-100, 3, 0, nameAddress) == 0 &&
		get16(16) == 0 && get32(12) == 0 && (cat[30] & 0x10) &&
		get32(48) == pilotDirectory && get32(100) == 3 && get16(52) == 2,
		"PBGetCatInfoSync resolves a named directory and reports its stable ID and parent");
	setName("ignored");
	ok &= check(catalog(0, pilotDirectory, -1, nameAddress) == 0 &&
		get32(48) == pilotDirectory && get32(100) == 3 &&
		name[0] == 6 && std::memcmp(name + 1, "Pilots", 6) == 0,
		"negative catalog index identifies a directory and returns its name");
	setName(":Pilots:Pilot");
	ok &= check(catalog(-100, 3, 0, nameAddress) == 0 && get16(16) == 0 &&
		get32(54) == sizeof(pilotData) - 1 && get32(58) == pilotSizes.dataAllocated &&
		get32(64) == pilotSizes.resourceLength && pilotSizes.resourceLength > 0 &&
		get32(68) == pilotSizes.resourceAllocated && get16(52) == 0 && get16(62) == 0 &&
		get32(104) == 0 && get32(100) == pilotDirectory &&
		get16(24) == namedReference && (cat[30] & 0x84) == 0x84 &&
		std::memcmp(cat + 32, pilotFinder, 16) == 0 &&
		std::memcmp(cat + 84, pilotFinder + 16, 16) == 0,
		"nonempty catalog forks report actual per-fork allocation, FinderInfo and open reference");
	auto localDate = [](time_t seconds) {
		tm local{};
		if (!localtime_r(&seconds, &local)) return uint32_t{0};
		return static_cast<uint32_t>(int64_t(seconds) + local.tm_gmtoff + INT64_C(2082844800));
	};
	ok &= check(get32(72) == localDate(pilotStatus.st_birthtimespec.tv_sec) &&
		get32(76) == localDate(pilotStatus.st_mtimespec.tv_sec) && get32(80) == 0,
		"catalog reports local Classic creation/modification times and never-backed-up date");
	const char* previousTZ = getenv("TZ");
	const bool hadTZ = previousTZ != nullptr;
	const std::string savedTZ = previousTZ ? previousTZ : "";
	if (setenv("TZ", "UTC0", 1) != 0) return 1;
	tzset();
	setName("Pilot");
	ok &= check(catalog(-100, pilotDirectory, 0, nameAddress) == 0 &&
		get32(76) == uint64_t(pilotStatus.st_mtimespec.tv_sec) + UINT64_C(2082844800),
		"catalog dates use the UTC offset when local time is UTC");
	const uint32_t utcModified = get32(76);
	if (setenv("TZ", "EST5", 1) != 0) return 1;
	tzset();
	ok &= check(catalog(-100, pilotDirectory, 0, nameAddress) == 0 &&
		get32(76) == utcModified - 5 * 3600,
		"catalog dates use local time rather than raw Unix or UTC seconds");
	if ((hadTZ ? setenv("TZ", savedTZ.c_str(), 1) : unsetenv("TZ")) != 0) return 1;
	tzset();
	ok &= check(catalog(-100, pilotDirectory, 1, nameAddress) == 0 &&
		name[0] == 5 && std::memcmp(name + 1, "Empty", 5) == 0 &&
		get32(100) == pilotDirectory &&
		catalog(-100, pilotDirectory, 2, nameAddress) == 0 &&
		name[0] == 5 && std::memcmp(name + 1, "Pilot", 5) == 0 &&
		get32(54) == sizeof(pilotData) - 1 && get32(64) == pilotSizes.resourceLength &&
		catalog(-100, pilotDirectory, 3, nameAddress) == -43,
		"catalog enumeration handles a nonempty file and end of directory");
	const int resourceOnlyFd = open(root.pilotResource.c_str(), O_WRONLY | O_NOFOLLOW);
	if (resourceOnlyFd < 0 || ftruncate(resourceOnlyFd, 0) != 0) return 1;
	setName("Pilot");
	ok &= check(catalog(-100, pilotDirectory, 0, nameAddress) == 0 &&
		get32(54) == 0 && get32(64) == pilotSizes.resourceLength,
		"resource-only files are catalogued without requiring a data fork");
	if (write(resourceOnlyFd, pilotData, sizeof(pilotData) - 1) != sizeof(pilotData) - 1 ||
		close(resourceOnlyFd) != 0) return 1;
	const int dataOnlyFd = open(root.emptyPilot.c_str(), O_WRONLY | O_NOFOLLOW);
	ForkSizes dataOnlySizes{};
	if (dataOnlyFd < 0 ||
		write(dataOnlyFd, pilotData, sizeof(pilotData) - 1) != sizeof(pilotData) - 1 ||
		fgetattrlist(dataOnlyFd, &forkAttrs, &dataOnlySizes, sizeof(dataOnlySizes), 0) != 0)
		return 1;
	setName("Empty");
	ok &= check(catalog(-100, pilotDirectory, 0, nameAddress) == 0 &&
		get32(54) == sizeof(pilotData) - 1 && get32(58) == dataOnlySizes.dataAllocated &&
		get32(64) == 0 && get32(68) == 0,
		"data-only files report actual data allocation and an absent resource fork");
	if (ftruncate(dataOnlyFd, 0) != 0 || close(dataOnlyFd) != 0) return 1;
	ok &= check(catalog(-100, 2, -1, nameAddress) == 0 &&
		get32(48) == 2 && get32(100) == 1 && (cat[30] & 0x10) &&
		name[0] == 12 && std::memcmp(name + 1, "Macintosh HD", 12) == 0,
		"catalog root returns the volume name and reserved parent ID without host traversal");
	ok &= check(catalog(-100, 1, -1, 0) == -120 &&
		catalog(-100, 3, -1, 0) == 0 && get32(100) != 3 && get32(100) != 1,
		"application root reports its host parent");
	setName("Example");
	ok &= check(catalog(-100, 2, 0, nameAddress) == 0 &&
		!(cat[30] & 0x10) && get32(100) == 2 && get32(54) == 0 &&
		get32(64) == 0, "catalog file result has empty fork lengths and correct parent");
	setName("Caf\x8e");
	ok &= check(catalog(-100, 3, 0, nameAddress) == 0 &&
		(cat[30] & 0x10) && name[0] == 4 && name[4] == 0x8e &&
		get32(100) == 3, "catalog converts MacRoman directory names");
	const uint32_t cafeDirectory = get32(48);
	ok &= check(catalog(-100, 3, 1, nameAddress) == 0 &&
		name[0] == 4 && name[4] == 0x8e && get32(48) == cafeDirectory &&
		catalog(-100, 3, 2, nameAddress) == 0,
		"catalog enumeration converts names and follows symlink entries");
	setName("Link");
	ok &= check(catalog(-100, 3, 0, nameAddress) == 0 && (cat[30] & 0x10),
		"catalog lookup follows directory symlinks");
	setName("Missing");
	ok &= check(catalog(-100, 3, 0, nameAddress) == -43 &&
		catalog(-99, 3, 0, nameAddress) == -35 &&
		catalog(-100, UINT32_MAX, -1, 0) == -120,
		"catalog reports missing objects, volumes and directories");
	if (user && user->pw_dir) {
		globals->classixApplicationDirectory = user->pw_dir;
		setName("Library");
		ok &= check(catalog(-100, 3, 0, nameAddress) == -54,
			"catalog cannot expose the real home Library");
		globals->classixApplicationDirectory = root.application;
	}
	ok &= check(catalog(-100, pilotDirectory, -1, catAddress + 107) == -50,
		"catalog rejects overlapping output buffers");
	const int oversizedFd = open(root.emptyPilot.c_str(), O_WRONLY | O_NOFOLLOW);
	if (oversizedFd < 0 || ftruncate(oversizedFd, int64_t(INT32_MAX) + 1) != 0) return 1;
	setName("Empty");
	ok &= check(catalog(-100, pilotDirectory, 0, nameAddress) == -4 &&
		int16_t(get16(16)) == -4 && get32(48) == pilotDirectory &&
		get32(54) == 0 && get32(64) == 0 && name[0] == 5 &&
		std::memcmp(name + 1, "Empty", 5) == 0,
		"catalog explicitly rejects unrepresentable signed Classic fork lengths without partial output");
	if (ftruncate(oversizedFd, 0) != 0 || close(oversizedFd) != 0) return 1;
	}
	setName("Resource");
	ok &= check(invoke(-100, 2, nameAddress, specAddress) == -43, "resource spec");
	ok &= check(create(specAddress, 0x54455354, 0x70726566, 0) == 0,
		"create resource file");
	uint8_t fork[414]{};
	uint8_t finder[32]{};
	const ssize_t forkSize = getxattr(root.resource.c_str(), "com.apple.ResourceFork",
		fork, sizeof(fork), 0, 0);
	const ssize_t finderSize = getxattr(root.resource.c_str(), "com.apple.FinderInfo",
		finder, sizeof(finder), 0, 0);
	ok &= check(forkSize == sizeof(fork) && fork[3] == 0x80 && fork[2] == 1 &&
		fork[7] == 0x80 && fork[6] == 1 && fork[12] == 0 && fork[15] == 30 &&
		fork[412] == 0xff && fork[413] == 0xff,
		"resource fork contains an empty map");
	ok &= check(finderSize == sizeof(finder) && std::memcmp(finder, "prefTEST", 8) == 0 &&
		finder[24] == 0x80, "resource file type, creator and script");
	{
		std::vector<uint8_t> snapshot(fork, fork + sizeof(fork));
		OSEnvironment::ResourceManager isolated(allocator);
		ok &= check(isolated.LoadFileResources(root.root + "/missing", &snapshot) == 2,
			"resource catalog loads the supplied fork without reopening its pathname");
	}
	ok &= check(managers.ResourceManager().LoadFileResources(root.resource) > 0,
		"new resource fork can be opened as a resource catalog");
	ok &= check(create(specAddress, 0x4f544852, 0x54455854, 0) == 0,
		"existing resource fork succeeds");
	uint8_t unchanged[32]{};
	ok &= check(getxattr(root.resource.c_str(), "com.apple.FinderInfo",
		unchanged, sizeof(unchanged), 0, 0) == sizeof(unchanged) &&
		std::memcmp(finder, unchanged, sizeof(finder)) == 0,
		"existing resource file metadata is preserved");
	uint8_t unchangedFork[414]{};
	ok &= check(getxattr(root.resource.c_str(), "com.apple.ResourceFork",
		unchangedFork, sizeof(unchangedFork), 0, 0) == sizeof(unchangedFork) &&
		std::memcmp(fork, unchangedFork, sizeof(fork)) == 0,
		"existing resource fork is preserved");
	const int dataFd = open(root.existing.c_str(), O_WRONLY);
	if (dataFd < 0 || write(dataFd, "data", 4) != 4 || close(dataFd) != 0) {
		std::perror("writing existing test file");
		return 1;
	}
	setName("Example");
	ok &= check(invoke(-100, 2, nameAddress, specAddress) == 0, "existing file spec");
	ok &= check(create(specAddress, 0x41424344, 0x54455854, 0) == 0,
		"create fork for existing data file");
	ok &= check(getxattr(root.existing.c_str(), "com.apple.ResourceFork",
		nullptr, 0, 0, 0) == sizeof(fork), "existing file has a resource map");
	char existingData[4]{};
	const int readFd = open(root.existing.c_str(), O_RDONLY);
	if (readFd < 0 || read(readFd, existingData, sizeof(existingData)) != sizeof(existingData) ||
			close(readFd) != 0) {
		std::perror("reading existing test file");
		return 1;
	}
	ok &= check(std::memcmp(existingData, "data", sizeof(existingData)) == 0,
		"existing data fork is preserved");
	ok &= check(create(0, 0, 0, 0) == -50, "invalid resource spec");
	spec[0] = 0xff; spec[1] = 0x9d;
	ok &= check(create(specAddress, 0, 0, 0) == -35, "invalid resource volume");
	spec[1] = 0x9c; spec[5] = 0x7f;
	ok &= check(create(specAddress, 0, 0, 0) == -120, "invalid resource directory");
	spec[5] = 2;
	spec[6] = 4;
	std::memcpy(spec + 7, "Link", 4);
	ok &= check(create(specAddress, 0, 0, 0) == -54, "resource symlink rejected");
	setName("Resource");
	ok &= check(invoke(-100, 2, nameAddress, specAddress) == 0 &&
		create(specAddress, 0, 0, 0) == 0, "success clears resource error");

	auto openFork = [&](uint32_t address, int8_t permission, int32_t& resourceError) {
		state = {};
		state.r3 = address;
		state.r4 = static_cast<uint32_t>(static_cast<int32_t>(permission));
		openResource(globals, &state);
		const int32_t result = static_cast<int32_t>(state.r3);
		resError(globals, &state);
		resourceError = static_cast<int32_t>(state.r3);
		return result;
	};
	int32_t resourceError;
	setName("Pilot");
	ok &= check(invoke(-100, pilotDirectory, nameAddress, specAddress) == 0,
		"nested resource specification remains usable");
	ok &= check(openFork(specAddress, 1, resourceError) > 0 && resourceError == 0,
		"open resource fork relative to application directory");
	setName("Resource");
	ok &= check(invoke(-100, 2, nameAddress, specAddress) == 0,
		"restore root resource specification");
	const int32_t writableRef = openFork(specAddress, 3, resourceError);
	ok &= check(writableRef > 0 && resourceError == 0 &&
		managers.ResourceManager().CurrentResourceFile() == writableRef,
		"open resource fork makes it current");
	auto* resourceHandle = allocator.AllocateVariableSize<Common::UInt32, uint8_t>(
		"FSSpec test resource", 3);
	auto* resourceData = reinterpret_cast<uint8_t*>(resourceHandle + 1);
	std::memcpy(resourceData, "abc", 3);
	resourceHandle->Set(allocator.ToIntPtr(resourceData));
	state = {};
	state.r3 = allocator.ToIntPtr(resourceHandle);
	state.r4 = 0x54455354;
	state.r5 = 42;
	addResource(globals, &state);
	resError(globals, &state);
	ok &= check(static_cast<int32_t>(state.r3) == 0, "add resource to open fork");
	auto* otherHandle = allocator.AllocateVariableSize<Common::UInt32, uint8_t>(
		"FSSpec other resource", 3);
	auto* otherData = reinterpret_cast<uint8_t*>(otherHandle + 1);
	std::memcpy(otherData, "old", 3);
	otherHandle->Set(allocator.ToIntPtr(otherData));
	state = {}; state.r3 = allocator.ToIntPtr(otherHandle); state.r4 = 0x54455354; state.r5 = 45;
	addResource(globals, &state);
	resError(globals, &state);
	ok &= check(static_cast<int32_t>(state.r3) == 0, "add another resource to the fork");
	const std::string movedResource = root.resource + "-opened";
	if (rename(root.resource.c_str(), movedResource.c_str()) != 0) return 1;
	const int replacement = open(root.resource.c_str(), O_CREAT | O_EXCL | O_RDWR, 0600);
	if (replacement < 0) {
		rename(movedResource.c_str(), root.resource.c_str());
		return 1;
	}
	close(replacement);
	state.r3 = writableRef;
	updateResource(globals, &state);
	resError(globals, &state);
	ok &= check(static_cast<int32_t>(state.r3) == 0, "write opened resource fork");
	ok &= check(getxattr(root.resource.c_str(), "com.apple.ResourceFork", nullptr, 0, 0, 0) < 0 &&
		errno == ENOATTR, "resource update does not modify replacement pathname");
	if (unlink(root.resource.c_str()) != 0 ||
			rename(movedResource.c_str(), root.resource.c_str()) != 0) return 1;
	const ssize_t serializedSize = getxattr(root.resource.c_str(), "com.apple.ResourceFork",
		nullptr, 0, 0, 0);
	if (serializedSize < 0) {
		std::perror("reading test resource fork size");
		return 1;
	}
	std::vector<uint8_t> noncontiguous(static_cast<size_t>(serializedSize));
	if (getxattr(root.resource.c_str(), "com.apple.ResourceFork",
			noncontiguous.data(), noncontiguous.size(), 0, 0) != serializedSize) {
		std::perror("reading test resource fork");
		return 1;
	}
	const auto read32 = [&](size_t at) {
		return (uint32_t{noncontiguous[at]} << 24) |
			(uint32_t{noncontiguous[at + 1]} << 16) |
			(uint32_t{noncontiguous[at + 2]} << 8) | noncontiguous[at + 3];
	};
	const auto put32 = [&](size_t at, uint32_t value) {
		for (size_t i = 0; i < 4; ++i)
			noncontiguous[at + i] = static_cast<uint8_t>(value >> (24 - 8 * i));
	};
	const size_t map = read32(4);
	const uint32_t mapSize = read32(12);
	noncontiguous.insert(noncontiguous.begin() + map + 38, 4, 0);
	put32(12, mapSize + 4);
	put32(map + 12, mapSize + 4);
	noncontiguous[map + 27] += 4;
	noncontiguous[map + 37] += 4;
	if (setxattr(root.resource.c_str(), "com.apple.ResourceFork",
			noncontiguous.data(), noncontiguous.size(), 0, 0) != 0) {
		std::perror("writing noncontiguous resource fork");
		return 1;
	}
	auto* pendingHandle = allocator.AllocateVariableSize<Common::UInt32, uint8_t>(
		"FSSpec pending resource", 3);
	auto* pendingData = reinterpret_cast<uint8_t*>(pendingHandle + 1);
	std::memcpy(pendingData, "new", 3);
	pendingHandle->Set(allocator.ToIntPtr(pendingData));
	state = {}; state.r3 = allocator.ToIntPtr(pendingHandle); state.r4 = 0x54455354; state.r5 = 44;
	addResource(globals, &state);
	resError(globals, &state);
	ok &= check(static_cast<int32_t>(state.r3) == 0, "add a second pending resource");
	const int32_t readRef = openFork(specAddress, 1, resourceError);
	ok &= check(readRef > 0 && resourceError == 0 &&
		managers.ResourceManager().CurrentResourceFile() == readRef,
		"open read-only fork makes it current");
	auto* fcb = allocator.Allocate(Common::AllocationDetails("FCB test", 96), 96);
	const uint32_t fcbAddress = allocator.ToIntPtr(fcb);
	auto set16 = [&](size_t offset, uint16_t value) {
		fcb[offset] = value >> 8; fcb[offset + 1] = value;
	};
	auto set32 = [&](size_t offset, uint32_t value) {
		set16(offset, value >> 16); set16(offset + 2, value);
	};
	auto get16 = [&](size_t offset) { return uint16_t(uint16_t(fcb[offset]) << 8 | fcb[offset + 1]); };
	auto get32 = [&](size_t offset) { return uint32_t(get16(offset)) << 16 | get16(offset + 2); };
	auto queryFCB = [&](int16_t reference, int16_t index, int16_t volume, uint32_t namePtr) {
		std::memset(fcb, 0xcc, 96);
		set32(18, namePtr);
		set16(22, volume);
		set16(24, reference);
		set16(28, index);
		state = {};
		state.r3 = fcbAddress;
		getFCB(globals, &state);
		return static_cast<int32_t>(state.r3);
	};
	ok &= check(queryFCB(namedReference, 0, 123, fcbAddress + 64) == 0 &&
		get16(16) == 0 && get32(12) == 0 && get16(24) == namedReference &&
		get16(36) == 0x300 && get16(52) == uint16_t(-100) &&
		get32(58) == pilotDirectory && fcb[64] == 5 &&
		std::memcmp(fcb + 65, "Pilot", 5) == 0 && get32(40) > 0,
		"FCB reference lookup returns resource fork metadata and nested parent");
	ok &= check(queryFCB(readRef, 0, 0, 0) == 0 && get16(36) == 0x200 &&
		get32(40) == static_cast<uint32_t>(serializedSize + 4) &&
		get32(44) == get32(40) && get32(48) == 0 && get32(58) == 2,
		"FCB read-only fork has current size and accepts a null name");
	ok &= check(queryFCB(-1, 1, -100, fcbAddress + 64) == 0 &&
		get16(24) == namedReference,
		"FCB indexed lookup ignores input reference");
	ok &= check(queryFCB(0, 3, 0, fcbAddress + 64) == 0 &&
		get16(24) == writableRef && fcb[64] == 8 &&
		std::memcmp(fcb + 65, "Resource", 8) == 0,
		"FCB enumeration distinguishes multiple open resource forks");
	ok &= check(queryFCB(32767, 0, 0, 0) == -51 && int16_t(get16(16)) == -51 &&
		get32(32) == 0xcccccccc && get32(12) == 0,
		"FCB invalid reference reports rfNumErr without modifying outputs");
	ok &= check(queryFCB(0, 32767, 0, 0) == -38 && int16_t(get16(16)) == -38,
		"FCB enumeration ends with fnOpnErr");
	ok &= check(queryFCB(0, 1, -99, 0) == -35 && int16_t(get16(16)) == -35,
		"FCB indexed lookup rejects an unknown volume");
	ok &= check(queryFCB(0, -1, 0, 0) == -50 && int16_t(get16(16)) == -50,
		"FCB rejects negative indices");
	ok &= check(queryFCB(readRef, 0, 0, fcbAddress + 30) == -50 &&
		int16_t(get16(16)) == -50,
		"FCB rejects overlapping name and parameter block");
	ok &= check(queryFCB(readRef, 0, 0, UINT32_MAX) == -50 && int16_t(get16(16)) == -50,
		"FCB rejects an inaccessible name buffer");
	state.r3 = 0;
	getFCB(globals, &state);
	ok &= check(static_cast<int32_t>(state.r3) == -50, "FCB rejects a null parameter block");
	state = {};
	state.r3 = 0x54455354;
	state.r4 = 42;
	getResource(globals, &state);
	const uint32_t loadedHandle = state.r3;
	ok &= check(loadedHandle &&
		std::memcmp(allocator.ToPointer<const uint8_t>(
			allocator.ToPointer<Common::UInt32>(loadedHandle)->Get()), "abc", 3) == 0,
		"reopened fork follows its resource reference-list offset");
	auto resourceCall = [&](Call call, uint32_t handle) {
		state = {}; state.r3 = handle; call(globals, &state);
		resError(globals, &state);
		return static_cast<int32_t>(state.r3);
	};
	ok &= check(resourceCall(writeResource, 0) == -192 &&
		resourceCall(changedResource, UINT32_MAX) == -192,
		"resource writes reject unknown handles");
	ok &= check(resourceCall(changedResource, loadedHandle) == -61 &&
		resourceCall(writeResource, loadedHandle) == -61,
		"resource writes honor the owning fork's read-only permission");
	std::memcpy(resourceData, "xyz", 3);
	std::memcpy(otherData, "bad", 3);
	ok &= check(resourceCall(changedResource, allocator.ToIntPtr(resourceHandle)) == 0 &&
		resourceCall(writeResource, allocator.ToIntPtr(resourceHandle)) == 0 &&
		managers.ResourceManager().CurrentResourceFile() == readRef,
		"WriteResource writes the handle's owning fork rather than the current fork");
	{
		const ssize_t size = getxattr(root.resource.c_str(), "com.apple.ResourceFork", nullptr, 0, 0, 0);
		if (size < 0) return 1;
		std::vector<uint8_t> written(static_cast<size_t>(size));
		if (getxattr(root.resource.c_str(), "com.apple.ResourceFork",
				written.data(), written.size(), 0, 0) != size) return 1;
		OSEnvironment::ResourceManager verified(allocator);
		verified.LoadFileResources(root.root + "/missing", &written);
		auto* entry = verified.GetRawResource(Common::FourCharCode(0x54455354), 42);
		ok &= check(entry && entry->end() - entry->begin() == 3 &&
			std::memcmp(entry->begin(), "xyz", 3) == 0,
			"WriteResource persists updated resource data");
		ok &= check(!verified.GetRawResource(Common::FourCharCode(0x54455354), 44),
			"WriteResource does not flush a different pending resource");
		auto* other = verified.GetRawResource(Common::FourCharCode(0x54455354), 45);
		ok &= check(other && other->end() - other->begin() == 3 &&
			std::memcmp(other->begin(), "old", 3) == 0,
			"WriteResource preserves unrelated in-memory resource changes");
	}
	state = {}; state.r3 = writableRef; updateResource(globals, &state); resError(globals, &state);
	ok &= check(static_cast<int32_t>(state.r3) == 0,
		"UpdateResFile subsequently flushes the remaining pending resource");
	{
		const ssize_t size = getxattr(root.resource.c_str(), "com.apple.ResourceFork", nullptr, 0, 0, 0);
		if (size < 0) return 1;
		std::vector<uint8_t> written(static_cast<size_t>(size));
		if (getxattr(root.resource.c_str(), "com.apple.ResourceFork",
				written.data(), written.size(), 0, 0) != size) return 1;
		OSEnvironment::ResourceManager verified(allocator);
		verified.LoadFileResources(root.root + "/missing", &written);
		auto* entry = verified.GetRawResource(Common::FourCharCode(0x54455354), 44);
		ok &= check(entry && entry->end() - entry->begin() == 3 &&
			std::memcmp(entry->begin(), "new", 3) == 0,
			"pending resource remains available for a later update");
	}
	state.r3 = allocator.ToIntPtr(resourceHandle);
	state.r4 = 0x54455354;
	state.r5 = 43;
	state.r6 = 0;
	addResource(globals, &state);
	resError(globals, &state);
	ok &= check(static_cast<int32_t>(state.r3) == -61, "read-only add is rejected");
	state.r3 = readRef;
	updateResource(globals, &state);
	resError(globals, &state);
	ok &= check(static_cast<int32_t>(state.r3) == -61, "read-only update is rejected");
	const int32_t sharedRef = openFork(specAddress, 4, resourceError);
	ok &= check(sharedRef > 0 && resourceError == 0 &&
		queryFCB(sharedRef, 0, 0, 0) == 0 && get16(36) == 0x1300,
		"FCB reports shared-write access");
	ok &= check(openFork(specAddress, 9, resourceError) == -1 && resourceError == -50,
		"invalid permission");
	ok &= check(openFork(0, 1, resourceError) == -1 && resourceError == -50,
		"invalid open spec");
	setName("Missing");
	invoke(-100, 2, nameAddress, specAddress);
	ok &= check(openFork(specAddress, 1, resourceError) == -1 && resourceError == -43,
		"missing resource file");
	spec[6] = 4;
	std::memcpy(spec + 7, "Link", 4);
	ok &= check(openFork(specAddress, 1, resourceError) == -1 && resourceError == -54,
		"open rejects symlink");
	const int malformedFd = open(root.malformed.c_str(), O_CREAT | O_EXCL | O_RDWR, 0600);
	if (malformedFd < 0 ||
			fsetxattr(malformedFd, "com.apple.ResourceFork", "bad", 3, 0, 0) != 0 ||
			close(malformedFd) != 0) {
		std::perror("creating malformed test resource");
		return 1;
	}
	setName("Malformed");
	invoke(-100, 2, nameAddress, specAddress);
	ok &= check(openFork(specAddress, 1, resourceError) == -1 && resourceError == -199 &&
		managers.ResourceManager().CurrentResourceFile() == sharedRef,
		"malformed fork returns mapReadErr without changing current file");
	noncontiguous[map + 36] = 0xff;
	noncontiguous[map + 37] = 0xff;
	if (setxattr(root.malformed.c_str(), "com.apple.ResourceFork",
			noncontiguous.data(), noncontiguous.size(), 0, 0) != 0) {
		std::perror("writing malformed resource map");
		return 1;
	}
	ok &= check(openFork(specAddress, 1, resourceError) == -1 && resourceError == -199,
		"out-of-range resource reference list is rejected");

	classix_register_application_fork(globals, 32000, "Cafe\xcc\x81", root.resource);
	ok &= check(queryFCB(32000, 0, 0, fcbAddress + 64) == 0 &&
		fcb[64] == 4 && std::memcmp(fcb + 65, "Caf\x8e", 4) == 0,
		"application FCB normalizes decomposed names and encodes MacRoman losslessly");
	classix_register_application_fork(globals, 32001,
		"12345678901234567890123456789012", root.resource);
	ok &= check(queryFCB(32001, 0, 0, fcbAddress + 64) == -37 &&
		queryFCB(32001, 0, 0, 0) == 0,
		"overlong application name fails only when requested");
	classix_register_application_fork(globals, 32002, "\xf0\x9f\x98\x80", root.resource);
	ok &= check(queryFCB(32002, 0, 0, fcbAddress + 64) == -37,
		"unrepresentable application name is not silently substituted");
	classix_register_application_fork(globals, 32003, "Missing", root.resource + "-missing");
	ok &= check(queryFCB(32003, 0, 0, 0) == -43 && int16_t(get16(16)) == -43 &&
		get32(32) == 0xcccccccc,
		"application metadata failure is deferred and preserves FCB output fields");
	const std::string movedPilot = root.pilotResource + "-moved";
	if (rename(root.pilotResource.c_str(), movedPilot.c_str()) != 0) return 1;
	if (symlink("/etc/passwd", root.pilotResource.c_str()) != 0) {
		rename(movedPilot.c_str(), root.pilotResource.c_str());
		return 1;
	}
	ok &= check(queryFCB(namedReference, 0, 0, 0) == 0,
		"FCB descriptor survives rename and does not follow a replacement host symlink");
	unlink(root.pilotResource.c_str());
	if (removexattr(movedPilot.c_str(), "com.apple.ResourceFork", 0) != 0) {
		rename(movedPilot.c_str(), root.pilotResource.c_str());
		return 1;
	}
	ok &= check(queryFCB(namedReference, 0, 0, 0) == -39 && int16_t(get16(16)) == -39 &&
		get32(40) == 0xcccccccc,
		"missing fork metadata returns an error instead of cached size");
	if (rename(movedPilot.c_str(), root.pilotResource.c_str()) != 0) return 1;
	std::memcpy(otherData, "end", 3);
	ok &= check(resourceCall(changedResource, allocator.ToIntPtr(otherHandle)) == 0 &&
		resourceCall(closeResource, writableRef) == 0,
		"closing a resource fork flushes a changed resource");
	{
		const ssize_t size = getxattr(root.resource.c_str(), "com.apple.ResourceFork", nullptr, 0, 0, 0);
		if (size < 0) return 1;
		std::vector<uint8_t> written(static_cast<size_t>(size));
		if (getxattr(root.resource.c_str(), "com.apple.ResourceFork",
				written.data(), written.size(), 0, 0) != size) return 1;
		OSEnvironment::ResourceManager verified(allocator);
		verified.LoadFileResources(root.root + "/missing", &written);
		auto* entry = verified.GetRawResource(Common::FourCharCode(0x54455354), 45);
		ok &= check(entry && entry->end() - entry->begin() == 3 &&
			std::memcmp(entry->begin(), "end", 3) == 0,
			"ChangedResource data survives closing its owning fork");
	}

	unload(globals);
	allocator.Deallocate(fcb);
	allocator.Deallocate(pendingHandle);
	allocator.Deallocate(otherHandle);
	allocator.Deallocate(resourceHandle);
	allocator.Deallocate(storage);
	dlclose(library);
	return ok ? 0 : 1;
}
