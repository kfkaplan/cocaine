# Memory Manager handle state for Classix InterfaceLib.
#
# Every handle has observable master-pointer flags: locked (0x80), purgeable
# (0x40) and resource (0x20). HLock/HUnlock, HPurge/HNoPurge, HSetRBit/HClrRBit,
# HGetState and HSetState all read and write the same flags, and a resource
# handle starts from its resLocked/resPurgeable attributes. Classix never
# purges: HPurge only marks a block purgeable, and the block keeps its data
# until DisposeHandle. Physical purging (emptying a purgeable unlocked block
# under memory pressure) is not implemented.

set(classix_handle_state_header
  "${classix_SOURCE_DIR}/ClassixCore/OSEnvironment/ResourceManager.h")
file(READ "${classix_handle_state_header}" classix_handle_state_text)
if(NOT classix_handle_state_text MATCHES "ResourceHandleAttributes")
  classix_replace(
    "\t\tbool DetachResource(uint32_t handleAddress);\n"
    "\t\tbool DetachResource(uint32_t handleAddress);\n\t\tbool ResourceHandleAttributes(uint32_t handleAddress, uint8_t& attributes);\n"
    classix_handle_state_text "${classix_handle_state_text}")
  if(NOT classix_handle_state_text MATCHES "ResourceHandleAttributes")
    message(FATAL_ERROR "Could not declare Classix ResourceHandleAttributes")
  endif()
  file(WRITE "${classix_handle_state_header}" "${classix_handle_state_text}")
endif()

set(classix_handle_state_manager
  "${classix_SOURCE_DIR}/ClassixCore/OSEnvironment/ResourceManager.cpp")
file(READ "${classix_handle_state_manager}" classix_handle_state_text)
if(NOT classix_handle_state_text MATCHES "ResourceHandleAttributes")
  set(classix_handle_state_anchor
    "\tResourceEntry* ResourceManager::GetRawResource(const FourCharCode& type, uint16_t identifier)\n")
  set(classix_handle_state_body [=[
	bool ResourceManager::ResourceHandleAttributes(uint32_t handleAddress, uint8_t& attributes)
	{
		if (!handleAddress)
			return false;
		for (auto& catalog : catalogs)
		{
			for (auto& type : catalog.resourcesById)
			{
				for (auto& resource : type.second)
				{
					auto& entry = resource.second;
					if (entry._begin == nullptr || allocator.ToIntPtr(entry._begin) != handleAddress)
						continue;
					attributes = entry.attributes;
					return true;
				}
			}
		}
		return false;
	}

]=])
  classix_replace( "${classix_handle_state_anchor}"
    "${classix_handle_state_body}${classix_handle_state_anchor}"
    classix_handle_state_text "${classix_handle_state_text}")
  if(NOT classix_handle_state_text MATCHES "ResourceManager::ResourceHandleAttributes")
    message(FATAL_ERROR "Could not define Classix ResourceHandleAttributes")
  endif()
  file(WRITE "${classix_handle_state_manager}" "${classix_handle_state_text}")
endif()

set(classix_handle_state_globals "${classix_compat_dir}/InterfaceLib/InterfaceLib.h")
file(READ "${classix_handle_state_globals}" classix_handle_state_text)
classix_replace( "#include <unordered_map>\n" "#include <memory>\n#include <unordered_map>\n"
  classix_handle_state_text "${classix_handle_state_text}")
classix_replace(
  "\t\tstd::unordered_map<int16_t, bool> resourceFileWritable;\n"
  [=[
		std::unordered_map<int16_t, bool> resourceFileWritable;
		int16_t mungerMemoryError = 0;
		struct HandleState
		{
			uint8_t flags = 0;
			// The handle's allocation: a later allocation at the same address starts afresh.
			std::weak_ptr<const Common::AllocationDetails> allocation;
			uint32_t mungerData = 0;
			uint32_t mungerAddress = 0;
			uint32_t mungerSize = 0;
			bool mungerSizeValid = false;
		};
		std::unordered_map<uint32_t, HandleState> handleStates;
]=]
  classix_handle_state_text "${classix_handle_state_text}")
if(NOT classix_handle_state_text MATCHES "handleStates;" OR
   NOT classix_handle_state_text MATCHES "#include <memory>")
  message(FATAL_ERROR "Could not add Classix handle state to InterfaceLib globals")
endif()
file(WRITE "${classix_handle_state_globals}" "${classix_handle_state_text}")

set(classix_handle_state_memory "${classix_compat_dir}/InterfaceLib/MacMemory.cpp")
file(READ "${classix_handle_state_memory}" classix_handle_state_text)
classix_replace( "#include \"InterfaceLib.h\"\n" [=[
#include "InterfaceLib.h"

namespace
{
	constexpr uint8_t ClassixHandleLocked = 0x80;
	constexpr uint8_t ClassixHandlePurgeable = 0x40;
	constexpr uint8_t ClassixHandleResource = 0x20;
	constexpr uint8_t ClassixHandleFlags = ClassixHandleLocked | ClassixHandlePurgeable | ClassixHandleResource;
	constexpr int8_t ClassixNilHandleErr = -109;
	constexpr int8_t ClassixMemWZErr = -111;

	enum class ClassixHandleLookup { Valid, Null, Invalid, Empty };

	// Flags live outside guest memory, keyed by handle, because Classix allocations never move.
	// An empty handle (master pointer zero) has no block and so no flags to read or change.
	ClassixHandleLookup ClassixFindHandleState(InterfaceLib::Globals* globals, uint32_t handle,
		InterfaceLib::Globals::HandleState*& result)
	{
		result = nullptr;
		if (handle == 0)
			return ClassixHandleLookup::Null;
		auto& allocator = globals->allocator;
		if (!allocator.IsGuestMemoryAccessible(handle, sizeof(Common::UInt32)))
			return ClassixHandleLookup::Invalid;
		const auto details = allocator.GetDetails(handle);
		if (!details)
			return ClassixHandleLookup::Invalid;
		// Accessibility is page-based; the whole master pointer must also lie
		// inside a live allocation. Handles embedded in an allocation are valid.
		const auto offset = allocator.GetAllocationOffset(handle);
		if (offset > details->Size() || sizeof(Common::UInt32) > details->Size() - offset)
			return ClassixHandleLookup::Invalid;
		if (allocator.ToPointer<Common::UInt32>(handle)->Get() == 0)
			return ClassixHandleLookup::Empty;
		auto found = globals->handleStates.find(handle);
		if (found != globals->handleStates.end() && found->second.allocation.lock() == details)
		{
			result = &found->second;
			return ClassixHandleLookup::Valid;
		}
		InterfaceLib::Globals::HandleState fresh;
		fresh.allocation = details;
		uint8_t attributes = 0;
		if (globals->resources().ResourceHandleAttributes(handle, attributes))
		{
			fresh.flags = ClassixHandleResource;
			if (attributes & 0x10) // resLocked
				fresh.flags |= ClassixHandleLocked;
			if (attributes & 0x20) // resPurgeable
				fresh.flags |= ClassixHandlePurgeable;
		}
		auto& stored = globals->handleStates[handle];
		stored = fresh;
		result = &stored;
		return ClassixHandleLookup::Valid;
	}

	void ClassixChangeHandleState(InterfaceLib::Globals* globals, uint32_t handle,
		uint8_t set, uint8_t clear)
	{
		InterfaceLib::Globals::HandleState* handleState;
		if (ClassixFindHandleState(globals, handle, handleState) == ClassixHandleLookup::Valid)
			handleState->flags = static_cast<uint8_t>((handleState->flags & ~clear) | set);
	}

	void ClassixRequireHandle(MachineState* state, const char* function)
	{
		if (state->r3 == 0)
			throw std::invalid_argument(std::string(function) + " requires a Handle");
	}
}

void ClassixSetHandleResourceBit(InterfaceLib::Globals* globals, uint32_t handle, bool resource)
{
	ClassixChangeHandleState(globals, handle,
		resource ? ClassixHandleResource : 0, resource ? 0 : ClassixHandleResource);
}
]=]
  classix_handle_state_text "${classix_handle_state_text}")
if(NOT classix_handle_state_text MATCHES "ClassixFindHandleState")
  message(FATAL_ERROR "Could not add Classix handle state helpers")
endif()

set(classix_handle_state_signature "(InterfaceLib::Globals* globals, MachineState* state)\n{\n")
foreach(classix_handle_state_pair IN ITEMS
    "HClrRBit|\tthrow PPCVM::NotImplementedException(__func__);\n"
    "HGetState|\tstate->r3 = 0;\n"
    "HLock|\t// Allocations are fixed and cannot move or purge.\n"
    "HLockHi|\t// do nothing\n"
    "HPurge|\tthrow PPCVM::NotImplementedException(__func__);\n"
    "HSetRBit|\tthrow PPCVM::NotImplementedException(__func__);\n"
    "HSetState|\t// Allocations are fixed and cannot move or purge.\n"
    "HUnlock|\t// Allocations are fixed and cannot move or purge.\n")
  string(FIND "${classix_handle_state_pair}" "|" classix_handle_state_bar)
  string(SUBSTRING "${classix_handle_state_pair}" 0 ${classix_handle_state_bar} classix_handle_state_name)
  math(EXPR classix_handle_state_bar "${classix_handle_state_bar} + 1")
  string(SUBSTRING "${classix_handle_state_pair}" ${classix_handle_state_bar} -1 classix_handle_state_old)
  set(classix_handle_state_old
    "void InterfaceLib_${classix_handle_state_name}${classix_handle_state_signature}${classix_handle_state_old}}\n")
  classix_replace( "${classix_handle_state_old}"
    "void InterfaceLib_${classix_handle_state_name}${classix_handle_state_signature}\tclassix_handle_${classix_handle_state_name}(globals, state);\n}\n"
    classix_handle_state_text "${classix_handle_state_text}")
endforeach()

set(classix_handle_state_old [=[
void InterfaceLib_HNoPurge(InterfaceLib::Globals*, MachineState* state)
{
	if (state->r3 == 0)
		throw std::invalid_argument("HNoPurge requires a Handle");
	// Classix does not purge or relocate guest allocations.
}
]=])
string(FIND "${classix_handle_state_text}" "${classix_handle_state_old}" classix_handle_state_found)
if(classix_handle_state_found EQUAL -1)
  message(FATAL_ERROR "Could not find Classix HNoPurge to replace")
endif()
classix_replace( "${classix_handle_state_old}" [=[
void InterfaceLib_HNoPurge(InterfaceLib::Globals* globals, MachineState* state)
{
	classix_handle_HNoPurge(globals, state);
}
]=]
  classix_handle_state_text "${classix_handle_state_text}")

# The handlers sit before the first entry point that uses them.
set(classix_handle_state_handlers [=[
static void classix_handle_HGetState(InterfaceLib::Globals* globals, MachineState* state)
{
	InterfaceLib::Globals::HandleState* handleState;
	int8_t result = ClassixNilHandleErr;
	switch (ClassixFindHandleState(globals, state->r3, handleState))
	{
		case ClassixHandleLookup::Valid: result = static_cast<int8_t>(handleState->flags); break;
		case ClassixHandleLookup::Invalid: result = ClassixMemWZErr; break;
		case ClassixHandleLookup::Null:
		case ClassixHandleLookup::Empty: break;
	}
	state->r3 = static_cast<uint32_t>(static_cast<int32_t>(result));
}

static void classix_handle_HSetState(InterfaceLib::Globals* globals, MachineState* state)
{
	const uint8_t flags = static_cast<uint8_t>(state->r4) & ClassixHandleFlags;
	ClassixChangeHandleState(globals, state->r3, flags, ClassixHandleFlags);
}

static void classix_handle_HLock(InterfaceLib::Globals* globals, MachineState* state)
{
	ClassixChangeHandleState(globals, state->r3, ClassixHandleLocked, 0);
}

static void classix_handle_HLockHi(InterfaceLib::Globals* globals, MachineState* state)
{
	// Blocks never move, so locking "high" is plain locking.
	ClassixChangeHandleState(globals, state->r3, ClassixHandleLocked, 0);
}

static void classix_handle_HUnlock(InterfaceLib::Globals* globals, MachineState* state)
{
	ClassixChangeHandleState(globals, state->r3, 0, ClassixHandleLocked);
}

// HPurge only marks the block purgeable. Classix never purges memory, so the
// block keeps its master pointer and data until DisposeHandle.
static void classix_handle_HPurge(InterfaceLib::Globals* globals, MachineState* state)
{
	ClassixRequireHandle(state, "HPurge");
	ClassixChangeHandleState(globals, state->r3, ClassixHandlePurgeable, 0);
}

static void classix_handle_HNoPurge(InterfaceLib::Globals* globals, MachineState* state)
{
	ClassixRequireHandle(state, "HNoPurge");
	ClassixChangeHandleState(globals, state->r3, 0, ClassixHandlePurgeable);
}

static void classix_handle_HSetRBit(InterfaceLib::Globals* globals, MachineState* state)
{
	ClassixRequireHandle(state, "HSetRBit");
	ClassixChangeHandleState(globals, state->r3, ClassixHandleResource, 0);
}

static void classix_handle_HClrRBit(InterfaceLib::Globals* globals, MachineState* state)
{
	ClassixRequireHandle(state, "HClrRBit");
	ClassixChangeHandleState(globals, state->r3, 0, ClassixHandleResource);
}

]=])
set(classix_handle_state_dispose "void InterfaceLib_DisposeHandle(InterfaceLib::Globals* globals, MachineState* state)\n{\n")
string(FIND "${classix_handle_state_text}" "${classix_handle_state_dispose}" classix_handle_state_found)
if(classix_handle_state_found EQUAL -1)
  message(FATAL_ERROR "Could not find Classix DisposeHandle")
endif()
classix_replace( "${classix_handle_state_dispose}"
  "${classix_handle_state_handlers}${classix_handle_state_dispose}\tauto tracked = globals->handleStates.find(state->r3);\n\tif (tracked != globals->handleStates.end() && tracked->second.allocation.lock() == globals->allocator.GetDetails(state->r3) && tracked->second.mungerData) {\n\t\tif (globals->allocator.GetAllocationOffset(state->r3) != 0)\n\t\t\tthrow std::runtime_error(\"DisposeHandle cannot dispose an embedded resized handle\");\n\t\tglobals->resources().DetachResource(state->r3);\n\t\tglobals->allocator.Deallocate(globals->allocator.ToPointer<void>(tracked->second.mungerData));\n\t\tglobals->handleStates.erase(tracked);\n\t\tglobals->allocator.Deallocate(globals->allocator.ToPointer<void>(state->r3));\n\t\treturn;\n\t}\n\tglobals->handleStates.erase(state->r3);\n"
  classix_handle_state_text "${classix_handle_state_text}")
classix_replace(
  "\tconst auto* handle = globals->allocator.ToPointer<Common::UInt32>(state->r3);\n\tconst uint32_t dataAddress = handle->Get();"
  "\tconst auto* handle = globals->allocator.ToPointer<Common::UInt32>(state->r3);\n\tconst uint32_t dataAddress = handle->Get();\n\tauto tracked = globals->handleStates.find(state->r3);\n\tif (tracked != globals->handleStates.end() && tracked->second.allocation.lock() == handleDetails && tracked->second.mungerSizeValid) {\n\t\tif (dataAddress != tracked->second.mungerAddress)\n\t\t\tthrow std::runtime_error(\"GetHandleSize encountered a changed master pointer\");\n\t\tstate->r3 = tracked->second.mungerSize;\n\t\treturn;\n\t}"
  classix_handle_state_text "${classix_handle_state_text}")
classix_replace(
  "void InterfaceLib_MemError(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tstate->r3 = 0;\n}"
  "void InterfaceLib_MemError(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tstate->r3 = static_cast<uint32_t>(static_cast<int32_t>(globals->mungerMemoryError));\n}"
  classix_handle_state_text "${classix_handle_state_text}")
foreach(classix_memory_api IN ITEMS NewHandle NewPtr DisposeHandle DisposePtr GetHandleSize)
  classix_replace(
    "void InterfaceLib_${classix_memory_api}(InterfaceLib::Globals* globals, MachineState* state)\n{\n"
    "void InterfaceLib_${classix_memory_api}(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tglobals->mungerMemoryError = 0;\n"
    classix_handle_state_text "${classix_handle_state_text}")
endforeach()
file(WRITE "${classix_handle_state_memory}" "${classix_handle_state_text}")

set(classix_handle_state_resources "${classix_compat_dir}/InterfaceLib/Resources.cpp")
file(READ "${classix_handle_state_resources}" classix_handle_state_text)
set(classix_handle_state_resource_declaration
  "void ClassixSetHandleResourceBit(InterfaceLib::Globals*, uint32_t, bool);")
string(FIND "${classix_handle_state_text}"
  "${classix_handle_state_resource_declaration}" classix_handle_state_declaration_position)
if(classix_handle_state_declaration_position EQUAL -1)
  classix_replace( "#include \"InterfaceLib.h\""
    "#include \"InterfaceLib.h\"\n${classix_handle_state_resource_declaration}"
    classix_handle_state_text "${classix_handle_state_text}")
endif()
set(classix_handle_state_old [=[
	globals->resources().AddResource(
		state->r3, Common::FourCharCode(state->r4),
		static_cast<uint16_t>(state->r5), name);
}
]=])
classix_replace( "${classix_handle_state_old}" [=[
	globals->resources().AddResource(
		state->r3, Common::FourCharCode(state->r4),
		static_cast<uint16_t>(state->r5), name);
	ClassixSetHandleResourceBit(globals, state->r3, true);
}
]=]
  classix_handle_state_text "${classix_handle_state_text}")
string(FIND "${classix_handle_state_text}"
  "${classix_handle_state_resource_declaration}" classix_handle_state_declaration_position)
if(classix_handle_state_declaration_position EQUAL -1 OR
   NOT classix_handle_state_text MATCHES "ClassixSetHandleResourceBit\\(globals, state->r3, true\\)" OR
   NOT classix_handle_state_text MATCHES "ClassixSetHandleResourceBit\\(globals, state->r3, false\\)")
  message(FATAL_ERROR "Could not patch Classix resource handle state")
endif()
file(WRITE "${classix_handle_state_resources}" "${classix_handle_state_text}")
