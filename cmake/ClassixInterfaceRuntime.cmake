# ClassixInterfaceRuntime patches; included in Classix execution order.
  set(classix_retrace_cpp "${classix_compat_dir}/InterfaceLib/Retrace.cpp")
  file(READ ${classix_retrace_cpp} classix_retrace_text)
  if(NOT classix_retrace_text MATCHES "#include \"InterfaceLib.h\"")
    classix_replace(
      "#include \"Prototypes.h\""
      "#include \"Prototypes.h\"\n#include \"InterfaceLib.h\""
      classix_retrace_text "${classix_retrace_text}")
  endif()
  classix_replace(
    "#include \"NotImplementedException.h\""
    "#include \"NotImplementedException.h\"\n#include \"kernel/classic68k.h\"\n#include <chrono>\n#include <cstddef>\n#include <cstdint>\n#include <cstdio>\n#include <cstdlib>\n#include <mutex>\n#include <stdexcept>\n#include <unordered_map>\n#include <vector>"
    classix_retrace_text "${classix_retrace_text}")
  if(NOT classix_retrace_text MATCHES "bool InterfaceLib_HasVBLTasks\\(" OR
     NOT classix_retrace_text MATCHES "void InterfaceLib_ServiceVBLTasks\\(")
    classix_replace(
      "#include <vector>"
      [=[#include <vector>

namespace {
#pragma pack(push, 2)
struct ClassixVBLTask
{
	Common::UInt32 qLink;
	Common::SInt16 qType;
	Common::UInt32 vblAddr;
	Common::SInt16 vblCount;
	Common::SInt16 vblPhase;
};
#pragma pack(pop)
static_assert(sizeof(ClassixVBLTask) == 14);
static_assert(offsetof(ClassixVBLTask, vblAddr) == 6);
static_assert(offsetof(ClassixVBLTask, vblCount) == 10);

using ClassixVBLClock = std::chrono::steady_clock;
constexpr auto kClassixVBLPeriod = std::chrono::nanoseconds(16666667);
std::mutex classixVBLMutex;
std::unordered_map<InterfaceLib::Globals*,
	std::unordered_map<uint32_t, ClassixVBLClock::time_point>>
	classixVBLTasks;

ClassixVBLTask& ClassixGetVBLTask(
		InterfaceLib::Globals* globals, uint32_t address)
{
	const auto details = globals->allocator.GetDetails(address);
	if (address == 0 || !details)
		throw std::invalid_argument("VBL task is not a valid guest pointer");
	const uint32_t offset = globals->allocator.GetAllocationOffset(address);
	if (offset > details->Size() ||
			details->Size() - offset < sizeof(ClassixVBLTask))
		throw std::invalid_argument("VBL task record is truncated");
	return *globals->allocator.ToPointer<ClassixVBLTask>(address);
}
}

bool InterfaceLib_HasVBLTasks(InterfaceLib::Globals* globals)
{
	std::lock_guard lock(classixVBLMutex);
	const auto found = classixVBLTasks.find(globals);
	return found != classixVBLTasks.end() && !found->second.empty();
}

void InterfaceLib_ServiceVBLTasks(
		InterfaceLib::Globals* globals, MachineState* state)
{
	const auto now = ClassixVBLClock::now();
	std::vector<uint32_t> dueTasks;
	{
		std::lock_guard lock(classixVBLMutex);
		const auto found = classixVBLTasks.find(globals);
		if (found == classixVBLTasks.end())
			return;
		for (auto& [address, nextTick] : found->second) {
			if (now >= nextTick) {
				nextTick = now + kClassixVBLPeriod;
				dueTasks.push_back(address);
			}
		}
	}

	for (const uint32_t address : dueTasks) {
		{
			std::lock_guard lock(classixVBLMutex);
			const auto found = classixVBLTasks.find(globals);
			if (found == classixVBLTasks.end() ||
					found->second.find(address) == found->second.end())
				continue;
		}

		ClassixVBLTask& task = ClassixGetVBLTask(globals, address);
		const int16_t count = task.vblCount.Get();
		if (count > 0) {
			task.vblCount.Set(static_cast<int16_t>(count - 1));
			if (count > 1)
				continue;
		}

		MachineState callbackState = *state;
		const uint32_t procedure = task.vblAddr.Get();
		if (const char* trace = std::getenv("COCAINE_CLASSIX_TRACE_DRAWING");
				trace != nullptr && *trace != '\0') {
			static unsigned int tracedCallbacks = 0;
			if (tracedCallbacks < 16) {
				std::fprintf(stderr,
					"CLASSIX_VBL_CALLBACK task=0x%08x proc=0x%08x count=%d\n",
					static_cast<unsigned int>(address),
					static_cast<unsigned int>(procedure),
					static_cast<int>(task.vblCount.Get()));
				++tracedCallbacks;
			}
		}
		callbackState.r3 = procedure;
		callbackState.r4 = 0;
		callbackState.r5 = 0;
		callbackState.r6 = 0;
		callbackState.r7 = 0;
		callbackState.r8 = 0;
		callbackState.r9 = 0;
		callbackState.r10 = 0;
		InterfaceLib_CallUniversalProc(globals, &callbackState);
	}
}]=]
      classix_retrace_text "${classix_retrace_text}")
  endif()
  if(NOT classix_retrace_text MATCHES "classixVBLServiceGuard")
    classix_replace(
      "void InterfaceLib_ServiceVBLTasks(\n\t\tInterfaceLib::Globals* globals, MachineState* state)\n{"
      [=[void InterfaceLib_ServiceVBLTasks(
		InterfaceLib::Globals* globals, MachineState* state)
{
	static thread_local bool servicing = false;
	if (servicing || classic68k_execution_active())
		return;
	servicing = true;
	struct Guard {
		bool& active;
		~Guard() { active = false; }
	} classixVBLServiceGuard{servicing};]=]
      classix_retrace_text "${classix_retrace_text}")
  endif()
  # Time Manager tasks, deferred tasks and notifications run from the same pump.
  if(NOT classix_retrace_text MATCHES "classix_toolbox_service_timers")
    classix_replace(
      "\t} classixVBLServiceGuard{servicing};"
      "\t} classixVBLServiceGuard{servicing};\n\tclassix_toolbox_service_timers(globals, state);"
      classix_retrace_text "${classix_retrace_text}")
    classix_replace(
      "bool InterfaceLib_HasVBLTasks(InterfaceLib::Globals* globals)\n{"
      "bool InterfaceLib_HasVBLTasks(InterfaceLib::Globals* globals)\n{\n\tif (classix_toolbox_timers_pending(globals))\n\t\treturn true;"
      classix_retrace_text "${classix_retrace_text}")
    classix_replace(
      "#include \"kernel/classic68k.h\""
      "#include \"kernel/classic68k.h\"\n#include \"kernel/classix_toolbox.h\""
      classix_retrace_text "${classix_retrace_text}")
  endif()
  if(NOT classix_retrace_text MATCHES "classixVBLServiceGuard")
    message(FATAL_ERROR "Could not guard Classix VBL servicing")
  endif()
  set(classix_vinstall_code [=[void InterfaceLib_VInstall(InterfaceLib::Globals* globals, MachineState* state)
{
	ClassixVBLTask& task = ClassixGetVBLTask(globals, state->r3);
  	const auto traceInstall = [&](int result) {
  		const char* trace = std::getenv("COCAINE_CLASSIX_TRACE_DRAWING");
  		if (trace == nullptr || *trace == '\0')
  			return;
  		static unsigned int tracedInstalls = 0;
  		if (tracedInstalls < 8) {
  			std::fprintf(stderr,
  				"CLASSIX_VBL_INSTALL task=0x%08x qType=%d "
  				"proc=0x%08x count=%d phase=%d result=%d\n",
  				static_cast<unsigned int>(state->r3),
  				static_cast<int>(task.qType.Get()),
  				static_cast<unsigned int>(task.vblAddr.Get()),
  				static_cast<int>(task.vblCount.Get()),
  				static_cast<int>(task.vblPhase.Get()), result);
  			++tracedInstalls;
  		}
  	};
	if (task.qType.Get() != 1 || task.vblAddr.Get() == 0 ||
			task.vblPhase.Get() != 0 ||
			!globals->allocator.GetDetails(task.vblAddr.Get())) {
  		traceInstall(-1);
		state->r3 = static_cast<uint32_t>(-1);
		return;
	}

	std::lock_guard lock(classixVBLMutex);
	auto& tasks = classixVBLTasks[globals];
	if (tasks.find(state->r3) != tasks.end()) {
  		traceInstall(-1);
		state->r3 = static_cast<uint32_t>(-1);
		return;
	}
	tasks.emplace(state->r3, ClassixVBLClock::now() + kClassixVBLPeriod);
  	traceInstall(0);
	state->r3 = 0;
}]=])
  classix_replace(
    "void InterfaceLib_VInstall(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    "${classix_vinstall_code}"
    classix_retrace_text "${classix_retrace_text}")
  classix_replace(
    "void InterfaceLib_VInstall(InterfaceLib::Globals*, MachineState* state)\n{\n\t// Classix does not schedule guest vertical-blank tasks.\n\tstate->r3 = 0;\n}"
    "${classix_vinstall_code}"
    classix_retrace_text "${classix_retrace_text}")
  set(classix_vremove_code [=[void InterfaceLib_VRemove(InterfaceLib::Globals* globals, MachineState* state)
{
	bool removed = false;
	const uint32_t taskAddress = state->r3;
	uint32_t procedure = 0;
	int16_t queueType = 0;
	const auto details = globals->allocator.GetDetails(taskAddress);
	if (details) {
		const uint32_t offset =
			globals->allocator.GetAllocationOffset(taskAddress);
		if (offset <= details->Size() &&
				details->Size() - offset >= sizeof(ClassixVBLTask)) {
			const ClassixVBLTask& task =
				*globals->allocator.ToPointer<ClassixVBLTask>(taskAddress);
			procedure = task.vblAddr.Get();
			queueType = task.qType.Get();
		}
	}
	{
		std::lock_guard lock(classixVBLMutex);
		const auto found = classixVBLTasks.find(globals);
		if (found != classixVBLTasks.end()) {
			removed = found->second.erase(taskAddress) != 0;
			if (found->second.empty())
				classixVBLTasks.erase(found);
		}
	}
	if (removed) {
		const auto details = globals->allocator.GetDetails(taskAddress);
		if (details) {
			const uint32_t offset =
				globals->allocator.GetAllocationOffset(taskAddress);
			if (offset <= details->Size() &&
					details->Size() - offset >= sizeof(ClassixVBLTask))
				globals->allocator.ToPointer<ClassixVBLTask>(taskAddress)->qLink.Set(0);
		}
	}
	state->r3 = removed ? 0 : static_cast<uint32_t>(-1);
	if (const char* trace = std::getenv("COCAINE_CLASSIX_TRACE_DRAWING");
				trace != nullptr && *trace != '\0') {
		static unsigned int tracedRemovals = 0;
		if (tracedRemovals < 8) {
				std::fprintf(stderr,
					"CLASSIX_VBL_REMOVE task=0x%08x qType=%d proc=0x%08x "
					"result=%d\n",
					static_cast<unsigned int>(taskAddress),
					static_cast<int>(queueType),
					static_cast<unsigned int>(procedure),
					removed ? 0 : -1);
				++tracedRemovals;
		}
	}
}]=])
  classix_replace(
    "void InterfaceLib_VRemove(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    "${classix_vremove_code}"
    classix_retrace_text "${classix_retrace_text}")
  classix_replace(
    "void InterfaceLib_VRemove(InterfaceLib::Globals*, MachineState* state)\n{\n\t// Classix does not schedule guest vertical-blank tasks.\n\tstate->r3 = 0;\n}"
    "${classix_vremove_code}"
    classix_retrace_text "${classix_retrace_text}")
  if(NOT classix_retrace_text MATCHES "bool InterfaceLib_HasVBLTasks\\(" OR
     NOT classix_retrace_text MATCHES "void InterfaceLib_ServiceVBLTasks\\(" OR
     NOT classix_retrace_text MATCHES "ClassixVBLTask")
    message(FATAL_ERROR "Could not patch Classix guest VBL scheduling")
  endif()
  file(WRITE ${classix_retrace_cpp} "${classix_retrace_text}")
  set(classix_memory_cpp "${classix_compat_dir}/InterfaceLib/MacMemory.cpp")
  file(READ ${classix_memory_cpp} classix_memory_text)
  if(NOT classix_memory_text MATCHES "inverseTableData.find")
    classix_replace(
      "void InterfaceLib_DisposeHandle(InterfaceLib::Globals* globals, MachineState* state)\n{"
      [=[void InterfaceLib_DisposeHandle(InterfaceLib::Globals* globals, MachineState* state)
{
	auto inverse = globals->inverseTableData.find(state->r3);
	if (inverse != globals->inverseTableData.end()) {
		if (!globals->allocator.GetDetails(state->r3) ||
				globals->allocator.GetAllocationOffset(state->r3) != 0)
			throw std::runtime_error("DisposeHandle received an invalid inverse-table handle");
		globals->allocator.Deallocate(globals->allocator.ToPointer<void>(inverse->second));
		globals->inverseTableData.erase(inverse);
		globals->allocator.Deallocate(globals->allocator.ToPointer<void>(state->r3));
		return;
	}]=]
      classix_memory_text "${classix_memory_text}")
  endif()
  classix_replace(
    "#include <sstream>"
    "#include <cstring>\n#include <limits>\n#include <sstream>\n#include <stdexcept>"
    classix_memory_text "${classix_memory_text}")
  classix_replace(
    "void InterfaceLib_ApplicationZone(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_ApplicationZone(InterfaceLib::Globals* globals, MachineState* state)
{
	InterfaceLib_GetZone(globals, state);
}]=]
    classix_memory_text "${classix_memory_text}")
  classix_replace(
    "void InterfaceLib_GetHandleSize(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_GetHandleSize(InterfaceLib::Globals* globals, MachineState* state)
{
	if (state->r3 == 0) {
		state->r3 = 0;
		return;
	}

	const auto handleDetails = globals->allocator.GetDetails(state->r3);
	if (!handleDetails)
		throw std::runtime_error("GetHandleSize received an invalid Handle");
	const uint32_t handleOffset = globals->allocator.GetAllocationOffset(state->r3);
	if (handleOffset > handleDetails->Size() ||
			handleDetails->Size() - handleOffset < sizeof(Common::UInt32))
		throw std::runtime_error("GetHandleSize received an incomplete Handle");

	const auto* handle = globals->allocator.ToPointer<Common::UInt32>(state->r3);
	const uint32_t dataAddress = handle->Get();
	if (dataAddress == 0) {
		state->r3 = 0;
		return;
	}

	const auto dataDetails = globals->allocator.GetDetails(dataAddress);
	if (!dataDetails)
		throw std::runtime_error("GetHandleSize received an invalid Handle target");
	const uint32_t dataOffset = globals->allocator.GetAllocationOffset(dataAddress);
	if (dataOffset > dataDetails->Size())
		throw std::runtime_error("GetHandleSize received an out-of-range Handle target");
	state->r3 = static_cast<uint32_t>(dataDetails->Size() - dataOffset);
}]=]
    classix_memory_text "${classix_memory_text}")
  classix_replace(
    "void InterfaceLib_GetPtrSize(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_GetPtrSize(InterfaceLib::Globals* globals, MachineState* state)
{
	if (state->r3 == 0) {
		state->r3 = 0;
		return;
	}

	const auto details = globals->allocator.GetDetails(state->r3);
	if (!details)
		throw std::runtime_error("GetPtrSize received an invalid Ptr");
	const uint32_t offset = globals->allocator.GetAllocationOffset(state->r3);
	if (offset > details->Size())
		throw std::runtime_error("GetPtrSize received an out-of-range Ptr");
	state->r3 = static_cast<uint32_t>(details->Size() - offset);
}]=]
    classix_memory_text "${classix_memory_text}")
  classix_replace(
    "void InterfaceLib_DisposePtr(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_DisposePtr(InterfaceLib::Globals* globals, MachineState* state)
{
	if (state->r3 == 0)
		return;

	const char* trace = std::getenv("COCAINE_CLASSIX_TRACE_SOUND");
	static unsigned traceCount = 0;
	if ((!trace || std::strcmp(trace, "0") != 0) &&
			state->lr >= 0x00061e00 && state->lr < 0x00064000 &&
			traceCount < 64) {
		std::fprintf(stderr,
			"Classix Sound: DisposePtr pointer=0x%08x lr=0x%08x\n",
			state->r3, state->lr);
		++traceCount;
	}

	const auto details = globals->allocator.GetDetails(state->r3);
	if (!details || globals->allocator.GetAllocationOffset(state->r3) != 0) {
		// Reject an invalid block without guessing which allocation the caller meant.
		globals->mungerMemoryError = -111; // memWZErr
		return;
	}

	globals->allocator.Deallocate(
		globals->allocator.ToPointer<void>(state->r3));
}]=]
    classix_memory_text "${classix_memory_text}")
  classix_replace(
    "void InterfaceLib_FreeMem(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_FreeMem(InterfaceLib::Globals* globals, MachineState* state)
{
	// Classix demand-maps guest allocations rather than managing a Mac heap zone.
	uint64_t freeBytes = 0;
	const uint64_t guestAddressSpaceSize = uint64_t{1} << 32;
	uint64_t address = 1;
	while (address < guestAddressSpaceSize) {
		const uint32_t guestAddress = static_cast<uint32_t>(address);
		const auto details = globals->allocator.GetDetails(guestAddress);
		if (details) {
			const uint32_t offset = globals->allocator.GetAllocationOffset(guestAddress);
			if (offset >= details->Size())
				throw std::runtime_error("FreeMem found an invalid guest allocation range");
			address += details->Size() - offset;
			continue;
		}

		const uint32_t next = globals->allocator.GetUpperAllocation(guestAddress);
		if (next == std::numeric_limits<uint32_t>::max()) {
			freeBytes += guestAddressSpaceSize - address;
			break;
		}
		if (next <= address)
			throw std::runtime_error("FreeMem found an invalid guest allocation order");
		freeBytes += next - address;
		address = next;
	}
	const uint64_t maxResult = std::numeric_limits<int32_t>::max();
	state->r3 = static_cast<uint32_t>(freeBytes > maxResult ? maxResult : freeBytes);
}]=]
    classix_memory_text "${classix_memory_text}")
  classix_replace(
    "void InterfaceLib_GetZone(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_GetZone(InterfaceLib::Globals* globals, MachineState* state)
{
	auto* theZone = globals->allocator.ToPointer<Common::UInt32>(0x118);
	if (theZone->Get() == 0) {
		void* zone = globals->allocator.Allocate("Classic default zone", 64);
		std::memset(zone, 0, 64);
		theZone->Set(globals->allocator.ToIntPtr(zone));
	}
	state->r3 = theZone->Get();
}]=]
    classix_memory_text "${classix_memory_text}")
  classix_replace(
    "void InterfaceLib_HandleZone(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_HandleZone(InterfaceLib::Globals* globals, MachineState* state)
{
	InterfaceLib_GetZone(globals, state);
}]=]
    classix_memory_text "${classix_memory_text}")
  classix_replace(
    "void InterfaceLib_HandToHand(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_HandToHand(InterfaceLib::Globals* globals, MachineState* state)
{
	if (state->r3 == 0) {
		state->r3 = static_cast<uint32_t>(-50);
		return;
	}

	Common::UInt32* sourceHandle = globals->allocator.ToPointer<Common::UInt32>(state->r3);
	if (sourceHandle->Get() == 0) {
		state->r3 = static_cast<uint32_t>(-109);
		return;
	}

	const uint32_t sourceHandleAddress = sourceHandle->Get();
	const auto sourceHandleDetails = globals->allocator.GetDetails(sourceHandleAddress);
	if (!sourceHandleDetails)
		throw std::runtime_error("HandToHand received an invalid Handle");
	const uint32_t sourceHandleOffset =
		globals->allocator.GetAllocationOffset(sourceHandleAddress);
	if (sourceHandleOffset > sourceHandleDetails->Size() ||
			sourceHandleDetails->Size() - sourceHandleOffset < sizeof(Common::UInt32))
		throw std::runtime_error("HandToHand received an incomplete Handle");

	const uint32_t sourceDataAddress =
		globals->allocator.ToPointer<Common::UInt32>(sourceHandleAddress)->Get();
	if (sourceDataAddress == 0) {
		state->r3 = static_cast<uint32_t>(-109);
		return;
	}
	const auto dataDetails = globals->allocator.GetDetails(sourceDataAddress);
	if (!dataDetails)
		throw std::runtime_error("HandToHand received an invalid Handle target");
	const uint32_t dataOffset = globals->allocator.GetAllocationOffset(sourceDataAddress);
	if (dataOffset > dataDetails->Size())
		throw std::runtime_error("HandToHand received an out-of-range Handle target");
	const size_t dataSize = dataDetails->Size() - dataOffset;

	auto* duplicate = globals->allocator.AllocateVariableSize<Common::UInt32, uint8_t>(
		"HandToHand duplicate", dataSize);
	auto* duplicateData = reinterpret_cast<uint8_t*>(duplicate + 1);
	duplicate->Set(globals->allocator.ToIntPtr(duplicateData));
	std::memcpy(duplicateData, globals->allocator.ToPointer<const uint8_t>(sourceDataAddress), dataSize);
	sourceHandle->Set(globals->allocator.ToIntPtr(duplicate));
	state->r3 = 0;
}]=]
    classix_memory_text "${classix_memory_text}")
  classix_replace(
    "void InterfaceLib_NewHandle(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tsize_t size = state->r3 + sizeof(uint32_t);\n\tstd::stringstream handleName;\n\thandleName << \"InterfaceLib Handle [\" << state->r3 << \" + 4]\";\n\tuint8_t* bytes = globals->allocator.Allocate(handleName.str(), size);\n\tCommon::UInt32& pointer = *reinterpret_cast<Common::UInt32*>(bytes);\n\tpointer = globals->allocator.ToIntPtr(bytes) + 4;\n\tstate->r3 = globals->allocator.ToIntPtr(&pointer);\n}"
    [=[void InterfaceLib_NewHandle(InterfaceLib::Globals* globals, MachineState* state)
{
	const uint32_t requestedSize = state->r3;
	size_t size = requestedSize + sizeof(uint32_t);
	std::stringstream handleName;
	handleName << "InterfaceLib Handle [" << requestedSize << " + 4]";
	uint8_t* bytes = globals->allocator.Allocate(handleName.str(), size);
	Common::UInt32& pointer = *reinterpret_cast<Common::UInt32*>(bytes);
	pointer = globals->allocator.ToIntPtr(bytes) + 4;
	const uint32_t handle = globals->allocator.ToIntPtr(&pointer);
	const char* trace = std::getenv("COCAINE_CLASSIX_TRACE_SOUND");
	static unsigned traceCount = 0;
	const bool traceSoundPath = state->lr >= 0x00061e00 && state->lr < 0x00064000;
	if ((!trace || std::strcmp(trace, "0") != 0) && requestedSize <= 512 &&
			(traceCount < 128 || traceSoundPath)) {
		std::fprintf(stderr,
			"Classix Sound: NewHandle size=%u result=0x%08x lr=0x%08x\n",
			requestedSize, handle, state->lr);
		++traceCount;
	}
	state->r3 = handle;
}]=]
    classix_memory_text "${classix_memory_text}")
  classix_replace(
    "void InterfaceLib_NewHandleClear(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_NewHandleClear(InterfaceLib::Globals* globals, MachineState* state)
{
	const uint32_t size = state->r3;
	InterfaceLib_NewHandle(globals, state);
	const auto* handle = globals->allocator.ToPointer<Common::UInt32>(state->r3);
	if (size != 0)
		std::memset(globals->allocator.ToPointer<void>(handle->Get()), 0, size);
}]=]
    classix_memory_text "${classix_memory_text}")
  if(NOT classix_memory_text MATCHES "GetHandleSize received an invalid Handle target")
    message(FATAL_ERROR "Could not locate Classix GetHandleSize implementation")
  endif()
  if(NOT classix_memory_text MATCHES "handleDetails->Size\\(\\) - handleOffset == sizeof\\(Common::UInt32\\)")
    classix_replace(
    "\tconst auto dataDetails = globals->allocator.GetDetails(dataAddress);\n\tif (!dataDetails)\n\t\tthrow std::runtime_error(\"GetHandleSize received an invalid Handle target\");"
    [=[	if (handleDetails->Size() - handleOffset == sizeof(Common::UInt32) &&
			dataAddress == state->r3 + sizeof(Common::UInt32)) {
		state->r3 = 0;
		return;
	}
	const auto dataDetails = globals->allocator.GetDetails(dataAddress);
	if (!dataDetails)
		throw std::runtime_error("GetHandleSize received an invalid Handle target");]=]
    classix_memory_text "${classix_memory_text}")
  endif()
  if(NOT classix_memory_text MATCHES "details->Size\\(\\) >= sizeof\\(Common::UInt32\\) &&\n\t\t\tglobals->allocator.ToPointer<Common::UInt32>\\(state->r3\\)->Get\\(\\) ==")
    classix_replace(
    "\tuint8_t* pointer = globals->allocator.ToPointer<uint8_t>(state->r3);\n\tpointer -= 4;\n\tglobals->allocator.Deallocate(pointer);"
    [=[	const auto details = globals->allocator.GetDetails(state->r3);
	if (details && globals->allocator.GetAllocationOffset(state->r3) == 0 &&
			details->Size() >= sizeof(Common::UInt32) &&
			globals->allocator.ToPointer<Common::UInt32>(state->r3)->Get() ==
				state->r3 + sizeof(Common::UInt32)) {
		globals->allocator.Deallocate(globals->allocator.ToPointer<void>(state->r3));
		return;
	}
	uint8_t* pointer = globals->allocator.ToPointer<uint8_t>(state->r3);
	pointer -= 4;
	globals->allocator.Deallocate(pointer);]=]
    classix_memory_text "${classix_memory_text}")
  endif()
  if(NOT classix_memory_text MATCHES "InterfaceLib_NewHandleClear\\(InterfaceLib::Globals\\* globals, MachineState\\* state\\)\n\\{\n\tconst uint32_t size = state->r3;")
    message(FATAL_ERROR "Could not patch Classix NewHandleClear")
  endif()
  classix_replace(
    "void InterfaceLib_PtrZone(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_PtrZone(InterfaceLib::Globals* globals, MachineState* state)
{
	InterfaceLib_GetZone(globals, state);
}]=]
    classix_memory_text "${classix_memory_text}")
  classix_replace(
    "void InterfaceLib_SetZone(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_SetZone(InterfaceLib::Globals* globals, MachineState* state)
{
	globals->allocator.ToPointer<Common::UInt32>(0x118)->Set(state->r3);
}]=]
    classix_memory_text "${classix_memory_text}")
  classix_replace(
    "void InterfaceLib_SystemZone(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_SystemZone(InterfaceLib::Globals* globals, MachineState* state)
{
	InterfaceLib_GetZone(globals, state);
}]=]
    classix_memory_text "${classix_memory_text}")
  classix_replace(
    "void InterfaceLib_MoveHHi(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_MoveHHi(InterfaceLib::Globals*, MachineState*)
{
	// Guest allocations are fixed-address and are not relocated.
}]=]
    classix_memory_text "${classix_memory_text}")
  classix_replace(
    "void InterfaceLib_HNoPurge(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_HNoPurge(InterfaceLib::Globals*, MachineState* state)
{
	if (state->r3 == 0)
		throw std::invalid_argument("HNoPurge requires a Handle");
	// Classix does not purge or relocate guest allocations.
}]=]
    classix_memory_text "${classix_memory_text}")
  classix_replace(
    "void InterfaceLib_NewPtrClear(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_NewPtrClear(InterfaceLib::Globals* globals, MachineState* state)
{
	const uint32_t requestedSize = state->r3;
	void* pointer = globals->allocator.Allocate("Program Allocation", requestedSize);
	std::memset(pointer, 0, requestedSize);
	const uint32_t result = globals->allocator.ToIntPtr(pointer);
	const char* trace = std::getenv("COCAINE_CLASSIX_TRACE_SOUND");
	static unsigned traceCount = 0;
	const bool traceSoundPath = state->lr >= 0x00061e00 && state->lr < 0x00064000;
	if ((!trace || std::strcmp(trace, "0") != 0) && requestedSize <= 512 &&
			(traceCount < 128 || traceSoundPath)) {
		std::fprintf(stderr,
			"Classix Sound: NewPtrClear size=%u result=0x%08x lr=0x%08x\n",
			requestedSize, result, state->lr);
		++traceCount;
	}
	state->r3 = result;
}]=]
    classix_memory_text "${classix_memory_text}")
  classix_replace(
    "void InterfaceLib_NewPtrSysClear(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_NewPtrSysClear(InterfaceLib::Globals* globals, MachineState* state)
{
	const uint32_t requestedSize = state->r3;
	void* pointer = globals->allocator.Allocate("Program Allocation", requestedSize);
	std::memset(pointer, 0, requestedSize);
	const uint32_t result = globals->allocator.ToIntPtr(pointer);
	const char* trace = std::getenv("COCAINE_CLASSIX_TRACE_SOUND");
	static unsigned traceCount = 0;
	const bool traceSoundPath = state->lr >= 0x00061e00 && state->lr < 0x00064000;
	if ((!trace || std::strcmp(trace, "0") != 0) && requestedSize <= 512 &&
			(traceCount < 128 || traceSoundPath)) {
		std::fprintf(stderr,
			"Classix Sound: NewPtrSysClear size=%u result=0x%08x lr=0x%08x\n",
			requestedSize, result, state->lr);
		++traceCount;
	}
	state->r3 = result;
}]=]
    classix_memory_text "${classix_memory_text}")
  classix_replace( "globals->allocator.Allocate(\"Program Allocation\", requestedSize)"
    "globals->allocator.AllocateClassicHeap(\"Program Allocation\", requestedSize)"
    classix_memory_text "${classix_memory_text}" 3)
  classix_replace( "globals->allocator.Allocate(handleName.str(), size)"
    "globals->allocator.AllocateClassicHeap(handleName.str(), size)"
    classix_memory_text "${classix_memory_text}")
  if(NOT classix_memory_text MATCHES "AllocateClassicHeap\\(handleName.str\\(\\), size\\)" OR
     NOT classix_memory_text MATCHES "AllocateClassicHeap\\(\"Program Allocation\", requestedSize\\)")
    message(FATAL_ERROR "Could not place Classix Memory Manager blocks in the guest heap")
  endif()
  file(WRITE ${classix_memory_cpp} "${classix_memory_text}")
