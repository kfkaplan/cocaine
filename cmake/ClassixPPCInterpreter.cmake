# ClassixPPCInterpreter patches; included in Classix execution order.
  # Per-interpreter state for the execution loop: the cache its loads and
  # stores pass to the allocator, and the running thread's guest callback
  # poll counter (looked up once per Execute, not once per block).
  set(classix_interpreter_header
    ${classix_SOURCE_DIR}/ClassixCore/PPCVM/Interpreter/Interpreter.h)
  file(READ "${classix_interpreter_header}" classix_interpreter_header_text)
  if(NOT classix_interpreter_header_text MATCHES "accessCache")
    classix_replace(
      "std::atomic<const Common::UInt32*> branchAddress;\n"
      "std::atomic<const Common::UInt32*> branchAddress;\n\t\t\tCommon::InstructionAccessCache accessCache;\n\t\t\tuint32_t* guestPollCounter = nullptr;\n"
      classix_interpreter_header_text "${classix_interpreter_header_text}")
    file(WRITE "${classix_interpreter_header}" "${classix_interpreter_header_text}")
  endif()
  set(classix_native_call_source
    ${classix_SOURCE_DIR}/ClassixCore/PPCVM/Interpreter/Interpreter.cpp)
  set(classix_native_call_header
    ${classix_SOURCE_DIR}/ClassixCore/PPCVM/NativeCall.h)
  file(READ "${classix_native_call_header}" classix_native_call_header_text)
  if(NOT classix_native_call_header_text MATCHES "BeforeCall")
    classix_replace( "NativeCallback& Callback;"
      "NativeCallback& Callback;\n\t\t\tNativeCallback* BeforeCall = nullptr;"
      classix_native_call_header_text "${classix_native_call_header_text}")
    file(WRITE "${classix_native_call_header}" "${classix_native_call_header_text}")
  endif()
  set(classix_native_library_header
    ${classix_SOURCE_DIR}/ClassixCore/Libraries/NativeLibrary.h)
  file(READ "${classix_native_library_header}" classix_native_library_header_text)
  if(NOT classix_native_library_header_text MATCHES "BeforeCall")
    classix_replace( "OnLoadFunction OnLoad;"
      "ExportedFunction BeforeCall = nullptr;\n\t\tOnLoadFunction OnLoad;"
      classix_native_library_header_text "${classix_native_library_header_text}")
    file(WRITE "${classix_native_library_header}" "${classix_native_library_header_text}")
  endif()
  file(READ ${classix_native_call_source} classix_native_call_text)
  classix_replace(
    "#include <cassert>\n#include <dlfcn.h>"
    "#include <cassert>\n#include <chrono>\n#include <cstdlib>\n#include <cstring>\n#include <dlfcn.h>\n#include <fstream>\n#include <set>"
    classix_native_call_text "${classix_native_call_text}")
  if(NOT classix_native_call_text MATCHES "include <set>")
    classix_replace(
      "#include <iostream>"
      "#include <iostream>\n#include <set>"
      classix_native_call_text "${classix_native_call_text}")
  endif()
  if(NOT classix_native_call_text MATCHES "include <fstream>")
    classix_replace(
      "#include <iostream>"
      "#include <iostream>\n#include <fstream>"
      classix_native_call_text "${classix_native_call_text}")
  endif()
  if(NOT classix_native_call_text MATCHES "include <chrono>")
    classix_replace(
      "#include <iostream>"
      "#include <iostream>\n#include <chrono>"
      classix_native_call_text "${classix_native_call_text}")
  endif()
  if(NOT classix_native_call_text MATCHES "include <cstring>")
    classix_replace(
      "#include <iostream>"
      "#include <iostream>\n#include <cstring>"
      classix_native_call_text "${classix_native_call_text}")
  endif()
  classix_replace(
    "using namespace Common;\n\nnamespace"
    [=[using namespace Common;

namespace {
	struct ClassixFaultCall {
		uint32_t pc, r3, r4, r5, r6, r24, r25, r26, r27, r28, r29, r30, r31;
	};
	struct ClassixFaultLoad {
		uint32_t pc, address, base, offset, value;
		bool valid;
	};
	struct ClassixFaultHistory {
		const void* owner = nullptr;
		ClassixFaultCall calls[32]{};
		unsigned callCount = 0;
		unsigned nextCall = 0;
		ClassixFaultLoad loads[32]{};
	};
	thread_local ClassixFaultHistory classixFaultHistory;
}

namespace]=]
    classix_native_call_text "${classix_native_call_text}")
  classix_replace(
    "Interpreter::~Interpreter()\n\t\t{ }"
    "Interpreter::~Interpreter()\n\t\t{\n\t\t\tif (classixFaultHistory.owner == this) classixFaultHistory = {};\n\t\t}"
    classix_native_call_text "${classix_native_call_text}")
  classix_replace(
    "void Interpreter::ExecuteUntilBranch(const UInt32* address)\n\t\t{"
    [=[void Interpreter::ExecuteUntilBranch(const UInt32* address)
		{
			static const bool recordFaultHistory = std::getenv("COCAINE_FAULT_CODE") != nullptr;
			// The history is thread_local: touch it only when it is kept (these
			// lambdas stay out of line so the loop never looks it up).
			if (recordFaultHistory) [this]() __attribute__((noinline)) {
				if (classixFaultHistory.owner != this) {
					classixFaultHistory = {};
					classixFaultHistory.owner = this;
				}
			}();
			auto recordedDispatch = [this](Instruction instruction) __attribute__((noinline)) {
						const bool indexedLoad = instruction.OPCD == 31 &&
							(instruction.SUBOP10 == 343 || instruction.SUBOP10 == 375);
						const bool traceLoad =
							(instruction.OPCD == 42 || instruction.OPCD == 43 || indexedLoad);
						const uint32_t loadBase = traceLoad && instruction.RA
							? state.gpr[instruction.RA] : 0;
						const uint32_t loadOffset = traceLoad
							? (indexedLoad ? state.gpr[instruction.RB] :
								static_cast<uint32_t>(instruction.SIMM_16)) : 0;
						if (instruction.OPCD == 18 && instruction.LK) {
							auto& history = classixFaultHistory;
							history.calls[history.nextCall] = {
								allocator.ToIntPtr(currentAddress), state.r3, state.r4,
								state.r5, state.r6, state.r24, state.r25, state.r26,
								state.r27, state.r28, state.r29, state.r30, state.r31};
							history.nextCall = (history.nextCall + 1) % 32;
							if (history.callCount < 32) ++history.callCount;
						}
						Dispatch(instruction);
						if (traceLoad && static_cast<int32_t>(state.gpr[instruction.RD]) < 0) {
							classixFaultHistory.loads[instruction.RD] = {
								allocator.ToIntPtr(currentAddress), loadBase + loadOffset,
								loadBase, loadOffset,
								state.gpr[instruction.RD], true};
						}
			};]=]
    classix_native_call_text "${classix_native_call_text}")
  classix_replace(
    "Instruction instruction = currentAddress->Get();\n\t\t\t\t\t\tDispatch(instruction);\n\t\t\t\t\t\tcurrentAddress++;"
    [=[Instruction instruction = currentAddress->Get();
						if (__builtin_expect(recordFaultHistory, false))
							recordedDispatch(instruction);
						else
						{
@CLASSIX_DISPATCH_SWITCH@
						}
						currentAddress++;]=]
    classix_native_call_text "${classix_native_call_text}")
  # The loop dispatches with a switch made from InstructionDispatcher.h's
  # tables, not a call through a member function pointer, and is compiled in
  # one unit with the instructions (below) so it can inline them.
  file(READ "${classix_SOURCE_DIR}/ClassixCore/PPCVM/InstructionDispatcher.h"
    classix_dispatcher_text)
  function(classix_dispatch_cases table indent output)
    string(REGEX MATCH "::${table}\\[[0-9]+\\] =[^}]*" body "${classix_dispatcher_text}")
    string(REGEX MATCHALL "\\[[0-9]+\\] = &TDispatchTo::[A-Za-z0-9_]+" entries "${body}")
    list(LENGTH entries count)
    if(count EQUAL 0)
      message(FATAL_ERROR "Could not read Classix dispatch table ${table}")
    endif()
    set(cases "")
    foreach(entry IN LISTS entries)
      string(REGEX REPLACE "\\[([0-9]+)\\] = &TDispatchTo::([A-Za-z0-9_]+)"
        "${indent}case \\1: \\2(instruction); break;\n" line "${entry}")
      string(APPEND cases "${line}")
    endforeach()
    set(${output} "${cases}" PARENT_SCOPE)
  endfunction()
  set(classix_dispatch_indent "\t\t\t\t\t\t\t")
  classix_dispatch_cases(primaryTable "${classix_dispatch_indent}\t" classix_dispatch_primary)
  set(CLASSIX_DISPATCH_SWITCH
    "${classix_dispatch_indent}switch (instruction.OPCD)\n${classix_dispatch_indent}{\n${classix_dispatch_primary}")
  foreach(classix_dispatch_sub IN ITEMS "19;table19;SUBOP10" "31;table31;SUBOP10" "59;table59;SUBOP5" "63;table63;SUBOP10")
    list(GET classix_dispatch_sub 0 classix_dispatch_opcode)
    list(GET classix_dispatch_sub 1 classix_dispatch_table)
    list(GET classix_dispatch_sub 2 classix_dispatch_field)
    classix_dispatch_cases(${classix_dispatch_table} "${classix_dispatch_indent}\t\t\t" classix_dispatch_cases_text)
    string(APPEND CLASSIX_DISPATCH_SWITCH
      "${classix_dispatch_indent}\tcase ${classix_dispatch_opcode}:\n"
      "${classix_dispatch_indent}\t\tswitch (instruction.${classix_dispatch_field})\n"
      "${classix_dispatch_indent}\t\t{\n${classix_dispatch_cases_text}"
      "${classix_dispatch_indent}\t\t\tdefault: unknown(instruction); break;\n"
      "${classix_dispatch_indent}\t\t}\n${classix_dispatch_indent}\t\tbreak;\n")
  endforeach()
  string(APPEND CLASSIX_DISPATCH_SWITCH
    "${classix_dispatch_indent}\tdefault: unknown(instruction); break;\n${classix_dispatch_indent}}")
  classix_replace("@CLASSIX_DISPATCH_SWITCH@" "${CLASSIX_DISPATCH_SWITCH}"
    classix_native_call_text "${classix_native_call_text}")
  # Accesses trust the interpreter's cache only within a run of straight-line
  # code: refreshed at its start (and after guest callbacks), dropped before
  # a native call and when the run ends, however it ends.
  classix_replace(
    "\t\t\tcurrentAddress = address;\n\t\t\tbranchAddress = nullptr;\n\t\t\tdo"
    [=[			struct AccessCacheScope
			{
				Common::InstructionAccessCache& cache;
				~AccessCacheScope() { cache.base = nullptr; }
			} accessCacheScope{accessCache};
			allocator.RefreshInstructionAccessCache(accessCache);
			currentAddress = address;
			branchAddress = nullptr;
			do]=]
    classix_native_call_text "${classix_native_call_text}")
  classix_replace(
    "const UInt32* returnAddress = ExecuteNative(call);"
    "accessCache.base = nullptr;\n\t\t\t\t\t\tconst UInt32* returnAddress = ExecuteNative(call);"
    classix_native_call_text "${classix_native_call_text}")
  if(NOT classix_native_call_text MATCHES "classixFaultHistory.loads\\[instruction.RD\\]")
    message(FATAL_ERROR "Could not patch Classix PPC fault history")
  endif()
  classix_replace(
    [=[const void* interrupt = *interruptAddress;
			while (address != *endAddress)]=]
    [=[static thread_local uint32_t guestPollInstructions = 0;
			guestPollCounter = &guestPollInstructions;  // once: each thread_local access is a call
			// Every later block starts where a branch or native call went: a guest
			// address turned into a host pointer, so in the guest window.
			try {
				(void)allocator.ToIntPtr(address);
			} catch (const std::out_of_range& error) {
				std::fprintf(stderr,
					"cocaine: Classix PPC invalid execution host address=%p "
					"LR=0x%08x CTR=0x%08x: %s\n",
					static_cast<const void*>(address), state.lr, state.ctr,
					error.what());
				throw;
			}
			const void* interrupt = *interruptAddress;
			const void* const end = *endAddress;
			while (address != end)]=]
    classix_native_call_text "${classix_native_call_text}")
  classix_replace(
    "assert(function->Tag == NativeTag && \"Invalid call header\");"
    [=[assert(function->Tag == NativeTag && "Invalid call header");
			if (const char* traceDrawing = std::getenv("COCAINE_CLASSIX_TRACE_DRAWING");
					traceDrawing != nullptr && *traceDrawing != '\0') {
				static std::set<uint32_t> loggedCallers;
				if (loggedCallers.size() < 8192 && loggedCallers.insert(state.lr).second) {
					Dl_info symInfo{};
					const char* symbolName =
						dladdr(reinterpret_cast<const void*>(function->Callback), &symInfo) != 0
							? symInfo.dli_sname : nullptr;
					std::fprintf(stderr, "CLASSIX_DRAW_CALL name=%s lr=0x%08x\n",
						symbolName != nullptr ? symbolName : "unidentified", state.lr);
				}
			}
			if (const char* tracePath = std::getenv("COCAINE_CLASSIX_TRACE_CALLS");
					tracePath != nullptr && *tracePath != '\0') {
				static std::ofstream trace(tracePath, std::ios::app);
				if (!trace) {
					static bool reported = false;
					if (!reported) {
						std::cerr << "Cannot open Classix call trace: " << tracePath << std::endl;
						reported = true;
					}
				} else {
					Dl_info symInfo{};
					const char* symbolName =
						dladdr(reinterpret_cast<const void*>(function->Callback), &symInfo) != 0
							? symInfo.dli_sname
							: nullptr;
					trace << "CALL " << (symbolName != nullptr ? symbolName : "unidentified")
						<< " r1=0x" << std::hex << state.r1
						<< " r2=0x" << state.r2
						<< " r3=0x" << state.r3 << " r4=0x" << state.r4
						<< " r5=0x" << state.r5 << " r6=0x" << state.r6
						<< " r7=0x" << state.r7 << " r8=0x" << state.r8
						<< " r9=0x" << state.r9 << " r10=0x" << state.r10
						<< " lr=0x" << state.lr;
					// Saved LRs from the PowerPC back chain; LR lives at frame+8.
					trace << " bt=";
					uint32_t frame = state.r1;
					for (int depth = 0; depth < 8 && frame != 0 && (frame & 3) == 0; ++depth) {
						try {
							const uint32_t next = allocator.ToPointer<UInt32>(frame)->Get();
							if (next <= frame || next - frame > 0x100000) break;
							trace << (depth ? "," : "") << "0x"
								<< allocator.ToPointer<UInt32>(next + 8)->Get();
							frame = next;
						} catch (...) {
							break;
						}
					}
					trace << std::dec << std::endl;
				}
			}]=]
    classix_native_call_text "${classix_native_call_text}")
  classix_replace(
    "function->Callback(libGlobals, &state);\n\t\t\treturn allocator.ToPointer<UInt32>(state.lr);"
    [=[static const bool timeNative = [] {
				const char* value = std::getenv("COCAINE_CLASSIC_SOUND_TIMING");
				return value != nullptr && *value != '\0' && std::strcmp(value, "0") != 0;
			}();
			const auto nativeStart = timeNative ? std::chrono::steady_clock::now()
			                                    : std::chrono::steady_clock::time_point{};
			function->Callback(libGlobals, &state);
			if (timeNative) {
				const auto end = std::chrono::steady_clock::now();
				const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
					end - nativeStart).count();
				if (elapsed >= 30) {
					Dl_info symInfo{};
					const char* name = dladdr(reinterpret_cast<const void*>(function->Callback),
						&symInfo) != 0 ? symInfo.dli_sname : nullptr;
					const auto timestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
						end.time_since_epoch()).count();
					std::fprintf(stderr, "Classix Sound timing: t=%lld ms native %s took %lld ms\n",
						static_cast<long long>(timestamp), name != nullptr ? name : "unidentified",
						static_cast<long long>(elapsed));
				}
			}
			if (const char* tracePath = std::getenv("COCAINE_CLASSIX_TRACE_CALLS");
					tracePath != nullptr && *tracePath != '\0') {
				static std::ofstream returnTrace(tracePath, std::ios::app);
				if (returnTrace) {
					Dl_info symInfo{};
					const char* symbolName =
						dladdr(reinterpret_cast<const void*>(function->Callback), &symInfo) != 0
							? symInfo.dli_sname
							: nullptr;
					returnTrace << "RETURN "
						<< (symbolName != nullptr ? symbolName : "unidentified")
						<< " r3=0x" << std::hex << state.r3 << std::dec << std::endl;
				}
			}
			return allocator.ToPointer<UInt32>(state.lr);]=]
    classix_native_call_text "${classix_native_call_text}")
  classix_replace(
    "catch (PPCRuntimeException& ex)\n\t\t\t\t{\n\t\t\t\t\tuint32_t pc = allocator.ToIntPtr(currentAddress);\n\t\t\t\t\tthrow InterpreterException(pc, ex);\n\t\t\t\t}"
    [=[catch (PPCRuntimeException& ex)
				{
					uint32_t pc = allocator.ToIntPtr(currentAddress);
					if (std::getenv("COCAINE_FAULT_CODE")) {
						std::fprintf(stderr,
							"cocaine: Classix PPC exception state pc=0x%08x "
							"instruction=0x%08x lr=0x%08x ctr=0x%08x",
							pc, currentAddress->Get(), state.lr, state.ctr);
						for (unsigned reg = 0; reg < 32; ++reg)
							std::fprintf(stderr, " r%u=0x%08x", reg, state.gpr[reg]);
						std::fprintf(stderr, "\n");
						auto dumpWords = [&](const char* label, uint32_t center) {
							constexpr uint32_t contextWords = 8;
							if (center < contextWords * sizeof(uint32_t)) return;
							const uint32_t first = center - contextWords * sizeof(uint32_t);
							uint8_t code[(contextWords * 2 + 1) * sizeof(uint32_t)]{};
							if (!allocator.ReadGuestMemory(first, code, sizeof(code))) {
								std::fprintf(stderr,
									"cocaine: Classix PPC %s code context unavailable at 0x%08x\n",
									label, center);
								return;
							}
							for (uint32_t i = 0; i < contextWords * 2 + 1; ++i) {
								const uint32_t offset = i * sizeof(uint32_t);
								const uint32_t word =
									(static_cast<uint32_t>(code[offset]) << 24) |
									(static_cast<uint32_t>(code[offset + 1]) << 16) |
									(static_cast<uint32_t>(code[offset + 2]) << 8) |
									static_cast<uint32_t>(code[offset + 3]);
								std::fprintf(stderr,
									"cocaine: Classix PPC %s pc=0x%08x instruction=0x%08x\n",
									label, first + offset, word);
							}
						};
						dumpWords("fault", pc);
						dumpWords("lr", state.lr);
						auto dumpMemory = [&](const char* label, uint32_t address,
								uint32_t size) {
							uint8_t bytes[48]{};
							if (size > sizeof(bytes) ||
									!allocator.ReadGuestMemory(address, bytes, size)) {
								std::fprintf(stderr,
									"cocaine: Classix PPC %s memory unavailable at 0x%08x\n",
									label, address);
								return;
							}
							std::fprintf(stderr,
								"cocaine: Classix PPC %s memory at 0x%08x:",
								label, address);
							for (uint32_t i = 0; i < size; ++i)
								std::fprintf(stderr, " %02x", bytes[i]);
							std::fprintf(stderr, "\n");
						};
						dumpMemory("r5", state.gpr[5], 32);
						dumpMemory("stack", state.gpr[1], 48);
						const auto& history = classixFaultHistory;
						if (history.owner == this) {
							for (unsigned i = 0; i < history.callCount; ++i) {
								const auto& call = history.calls[
									(history.nextCall + 32 - history.callCount + i) % 32];
								std::fprintf(stderr,
									"cocaine: Classix PPC recent call pc=0x%08x r3=0x%08x "
									"r4=0x%08x r5=0x%08x r6=0x%08x r24=0x%08x r25=0x%08x "
									"r26=0x%08x r27=0x%08x r28=0x%08x r29=0x%08x "
									"r30=0x%08x r31=0x%08x\n",
									call.pc, call.r3, call.r4, call.r5, call.r6,
									call.r24, call.r25, call.r26, call.r27, call.r28,
									call.r29, call.r30, call.r31);
							}
							for (unsigned reg = 0; reg < 32; ++reg) {
								const auto& load = history.loads[reg];
								if (!load.valid) continue;
								std::fprintf(stderr,
									"cocaine: Classix PPC last negative halfword load r%u pc=0x%08x "
									"address=0x%08x base=0x%08x offset=0x%08x value=0x%08x\n",
									reg, load.pc, load.address, load.base, load.offset, load.value);
								dumpMemory("negative halfword source (at fault)", load.address, 16);
							}
						}
						uint32_t frame = state.gpr[1];
						for (unsigned depth = 0; depth < 16; ++depth) {
							uint8_t link[4], savedLR[4];
							if ((frame & 3) || !allocator.ReadGuestMemory(frame, link, sizeof(link)))
								break;
							const uint32_t next = (uint32_t(link[0]) << 24) |
								(uint32_t(link[1]) << 16) | (uint32_t(link[2]) << 8) | link[3];
							if (next <= frame || (next & 3) || next > UINT32_MAX - 8 ||
									!allocator.ReadGuestMemory(next + 8, savedLR, sizeof(savedLR)))
								break;
							const uint32_t returnPC = (uint32_t(savedLR[0]) << 24) |
								(uint32_t(savedLR[1]) << 16) | (uint32_t(savedLR[2]) << 8) |
								savedLR[3];
							std::fprintf(stderr,
								"cocaine: Classix PPC frame %u sp=0x%08x caller-sp=0x%08x return=0x%08x\n",
								depth, frame, next, returnPC);
							if (next - frame >= 32) dumpMemory("saved registers", next - 32, 32);
							frame = next;
						}
					}
					throw InterpreterException(pc, ex);
				}]=]
    classix_native_call_text "${classix_native_call_text}")
  set(classix_native_call_patch
    ${CMAKE_CURRENT_BINARY_DIR}/classix-compat/Interpreter.cpp)
  classix_replace( "function->Callback(libGlobals, &state);"
    [=[{
				struct GuestNativeGuard {
					Common::Allocator& allocator;
					explicit GuestNativeGuard(Common::Allocator& a) : allocator(a) { allocator.EnterGuestNative(); }
					~GuestNativeGuard() { allocator.LeaveGuestNative(); }
				} guard(allocator);
				if (function->BeforeCall) function->BeforeCall(libGlobals, &state);
				function->Callback(libGlobals, &state);
			}
			allocator.PollGuestCallbacks(&state);]=]
    classix_native_call_text "${classix_native_call_text}")
  classix_replace(
    "void Interpreter::ExecuteUntilBranch(const UInt32* address)\n\t\t{"
    "void Interpreter::ExecuteUntilBranch(const UInt32* address)\n\t\t{\n\t\t\tuint32_t* const guestPolls = guestPollCounter;  // the running thread's, from Execute"
    classix_native_call_text "${classix_native_call_text}")
  classix_replace(
    "\t\t\t} while (branchAddress == nullptr);"
    "\t\t\t\tif (++*guestPolls >= 1024) {\n\t\t\t\t\t*guestPolls = 0;\n\t\t\t\t\tallocator.PollGuestCallbacks(&state);\n\t\t\t\t\tallocator.RefreshInstructionAccessCache(accessCache);\n\t\t\t\t}\n\t\t\t} while (branchAddress == nullptr);"
    classix_native_call_text "${classix_native_call_text}")
  if(NOT classix_native_call_text MATCHES "allocator.PollGuestCallbacks" OR
     NOT classix_native_call_text MATCHES "static thread_local uint32_t guestPollInstructions"
     OR NOT classix_native_call_text MATCHES "guestPolls = guestPollCounter")
    message(FATAL_ERROR "Could not patch Classix interpreter guest callback poll")
  endif()
  # bclrl must branch to the old LR, not the return address it just wrote.
  classix_replace(
    "if (inst.LK)\n\t\t\t\t\tstate.lr = allocator.ToIntPtr(currentAddress + 1);\n\t\t\t\t\n\t\t\t\tSetBranchAddress(state.lr & ~3);"
    "const uint32_t target = state.lr & ~3;\n\t\t\t\tif (inst.LK)\n\t\t\t\t\tstate.lr = allocator.ToIntPtr(currentAddress + 1);\n\t\t\t\t\n\t\t\t\tSetBranchAddress(target);"
    classix_native_call_text "${classix_native_call_text}")
  if(NOT classix_native_call_text MATCHES "SetBranchAddress\\(target\\);")
    message(FATAL_ERROR "Could not patch Classix bclrl")
  endif()
  # Execute (its only caller) runs one block after another in one frame.
  classix_replace(
    "\t\tvoid Interpreter::ExecuteUntilBranch(const UInt32* address)\n"
    "\t\t__attribute__((always_inline)) inline void Interpreter::ExecuteUntilBranch(const UInt32* address)\n"
    classix_native_call_text "${classix_native_call_text}")
  file(WRITE ${classix_native_call_patch} "${classix_native_call_text}")
  list(REMOVE_ITEM classix_interpreter_sources ${classix_native_call_source})
  list(APPEND classix_interpreter_sources ${classix_native_call_patch})
  file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/classix-compat)
  set(classix_native_symbol_source
    ${classix_SOURCE_DIR}/ClassixCore/Libraries/NativeSymbolResolver.cpp)
  file(READ ${classix_native_symbol_source} classix_native_symbol_text)
  classix_replace( "NativeCall& call = nativeCalls.back();"
    "NativeCall& call = nativeCalls.back();\n\t\tcall.BeforeCall = library.BeforeCall;"
    classix_native_symbol_text "${classix_native_symbol_text}")
  classix_replace(
    "#include \"NativeSymbolResolver.h\""
    "#include \"NativeSymbolResolver.h\"\n#include <cstdlib>\n#include <iostream>"
    classix_native_symbol_text "${classix_native_symbol_text}")
  classix_replace(
    "SymbolType type = library.Lookup(globals, name.c_str(), &symbol);"
    "SymbolType type = library.Lookup(globals, name.c_str(), &symbol);\n\t\tif (std::getenv(\"COCAINE_CLASSIX_TRACE_IMPORTS\"))\n\t\t\tstd::cerr << \"Classix import [\" << name << \"]\" << std::endl;"
    classix_native_symbol_text "${classix_native_symbol_text}")
  set(classix_native_symbol_patch
    ${CMAKE_CURRENT_BINARY_DIR}/classix-compat/NativeSymbolResolver.cpp)
  file(WRITE ${classix_native_symbol_patch} "${classix_native_symbol_text}")
  set(classix_gestalt_source
    ${classix_SOURCE_DIR}/ClassixCore/OSEnvironment/Gestalt.cpp)
  file(READ ${classix_gestalt_source} classix_gestalt_text)
  classix_replace(
    "SetValue(\"sysv\", 0x0922);"
    "SetValue(\"sysv\", 0x0922);\n\t\tSetValue(\"vm  \", 0);"
    classix_gestalt_text "${classix_gestalt_text}")
  set(classix_gestalt_patch
    ${CMAKE_CURRENT_BINARY_DIR}/classix-compat/Gestalt.cpp)
  file(WRITE ${classix_gestalt_patch} "${classix_gestalt_text}")
  set(classix_system_register_source
    ${classix_SOURCE_DIR}/ClassixCore/PPCVM/Interpreter/SystemRegisterInstructions.cpp)
  file(READ ${classix_system_register_source} classix_system_register_text)
  classix_replace( "#include <cassert>\n#include <sstream>"
    "#include <cassert>\n#include <cstring>\n#include <sstream>"
    classix_system_register_text "${classix_system_register_text}")
  classix_replace(
    "void Interpreter::mffsx(Instruction inst)\n\t\t{\n\t\t\tthrow InvalidInstructionException(inst);\n\t\t}"
    "void Interpreter::mffsx(Instruction inst)\n\t\t{\n\t\t\tconst uint64_t value = 0xFFF8000000000000ull | state.fpscr.hex;\n\t\t\tstd::memcpy(&state.fpr[inst.RD], &value, sizeof(value));\n\t\t\tif (inst.Rc)\n\t\t\t\tSetCRField(state, 1, static_cast<uint8_t>(state.fpscr.hex >> 28));\n\t\t}"
    classix_system_register_text "${classix_system_register_text}")
  file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/classix-compat)
  set(classix_system_register_patch
    ${CMAKE_CURRENT_BINARY_DIR}/classix-compat/SystemRegisterInstructions.cpp)
  file(WRITE ${classix_system_register_patch} "${classix_system_register_text}")
  list(REMOVE_ITEM classix_interpreter_sources ${classix_system_register_source})
  list(APPEND classix_interpreter_sources ${classix_system_register_patch})
  include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/ClassixIntegerInstructions.cmake)
  set(classix_loadstore_source
    ${classix_SOURCE_DIR}/ClassixCore/PPCVM/Interpreter/LoadStoreInstructions.cpp)
  file(READ ${classix_loadstore_source} classix_loadstore_text)
  classix_replace(
    "void Interpreter::lswi(Instruction inst)\n\t\t{\n\t\t\tuint8_t* EA = inst.RA == 0 ? nullptr : reinterpret_cast<uint8_t*>(state.gpr[inst.RA]);"
    "void Interpreter::lswi(Instruction inst)\n\t\t{\n\t\t\tuint8_t* EA = allocator.Bless(allocator.ToPointer<uint8_t>(inst.RA == 0 ? 0 : state.gpr[inst.RA]));"
    classix_loadstore_text "${classix_loadstore_text}")
  classix_replace(
    "void Interpreter::stswi(Instruction inst)\n\t\t{\n\t\t\tuint8_t* EA = inst.RA == 0 ? nullptr : reinterpret_cast<uint8_t*>(state.gpr[inst.RA]);"
    "void Interpreter::stswi(Instruction inst)\n\t\t{\n\t\t\tuint8_t* EA = allocator.Bless(allocator.ToPointer<uint8_t>(inst.RA == 0 ? 0 : state.gpr[inst.RA]));"
    classix_loadstore_text "${classix_loadstore_text}")
  classix_replace(
    [=[inline T* GetEffectivePointer(Common::Allocator& allocator, MachineState& state, Instruction inst)
	{
		uint32_t address = inst.RA
			? state.gpr[inst.RA] + inst.SIMM_16
			: inst.SIMM_16;
		return allocator.ToPointer<T>(address);
	}]=]
    [=[inline T* GetEffectivePointer(Common::Allocator& allocator, MachineState& state, Instruction inst)
	{
		uint32_t address = inst.RA
			? state.gpr[inst.RA] + inst.SIMM_16
			: inst.SIMM_16;
		return allocator.Bless(allocator.ToPointer<T>(address));
	}]=]
    classix_loadstore_text "${classix_loadstore_text}")
  classix_replace(
    [=[inline T* GetEffectivePointerU(Common::Allocator& allocator, MachineState& state, Instruction inst)
	{
		uint32_t address = state.gpr[inst.RA] + inst.SIMM_16;
		return allocator.ToPointer<T>(address);
	}]=]
    [=[inline T* GetEffectivePointerU(Common::Allocator& allocator, MachineState& state, Instruction inst)
	{
		uint32_t address = state.gpr[inst.RA] + inst.SIMM_16;
		return allocator.Bless(allocator.ToPointer<T>(address));
	}]=]
    classix_loadstore_text "${classix_loadstore_text}")
  classix_replace(
    [=[inline T* GetEffectivePointerX(Common::Allocator& allocator, MachineState& state, Instruction inst)
	{
		uint32_t address = inst.RA
			? state.gpr[inst.RA] + state.gpr[inst.RB]
			: state.gpr[inst.RB];
		return allocator.ToPointer<T>(address);
	}]=]
    [=[inline T* GetEffectivePointerX(Common::Allocator& allocator, MachineState& state, Instruction inst)
	{
		uint32_t address = inst.RA
			? state.gpr[inst.RA] + state.gpr[inst.RB]
			: state.gpr[inst.RB];
		return allocator.Bless(allocator.ToPointer<T>(address));
	}]=]
    classix_loadstore_text "${classix_loadstore_text}")
  classix_replace(
    [=[inline T* GetEffectivePointerUX(Common::Allocator& allocator, MachineState& state, Instruction inst)
	{
		uint32_t address = state.gpr[inst.RA] + state.gpr[inst.RB];
		return allocator.ToPointer<T>(address);
	}]=]
    [=[inline T* GetEffectivePointerUX(Common::Allocator& allocator, MachineState& state, Instruction inst)
	{
		uint32_t address = state.gpr[inst.RA] + state.gpr[inst.RB];
		return allocator.Bless(allocator.ToPointer<T>(address));
	}]=]
    classix_loadstore_text "${classix_loadstore_text}")
  string(FIND "${classix_loadstore_text}" "\t\tvoid Interpreter::lbz(" classix_load_begin)
  string(FIND "${classix_loadstore_text}" "\t\tvoid Interpreter::stb(" classix_load_end)
  if(classix_load_begin LESS 0 OR classix_load_end LESS classix_load_begin)
    message(FATAL_ERROR "Could not locate Classix PPC load instructions")
  endif()
  math(EXPR classix_load_length "${classix_load_end} - ${classix_load_begin}")
  string(SUBSTRING "${classix_loadstore_text}" 0 ${classix_load_begin} classix_load_prefix)
  string(SUBSTRING "${classix_loadstore_text}" ${classix_load_begin} ${classix_load_length} classix_loads)
  string(SUBSTRING "${classix_loadstore_text}" ${classix_load_end} -1 classix_load_suffix)
  classix_replace( "GetEffectivePointer" "GetReadEffectivePointer"
    classix_loads "${classix_loads}" 28)
  classix_replace( "GetEffectiveArrayPointer" "GetReadEffectiveArrayPointer" classix_loads "${classix_loads}")
  classix_replace(
    "allocator.Bless(allocator.ToPointer<uint8_t>(inst.RA == 0 ? 0 : state.gpr[inst.RA]))"
    "static_cast<uint8_t*>(allocator.GetInstructionReadPointer(inst.RA == 0 ? 0 : state.gpr[inst.RA], inst.NB ? inst.NB : 32))"
    classix_loads "${classix_loads}")
  classix_replace(
    "namespace PPCVM\n{\n\tnamespace Execution"
    [=[namespace
{
	using namespace PPCVM;
	template<typename T>
	T* GetReadEffectivePointer(Common::Allocator& allocator, MachineState& state, Instruction inst)
	{
		const uint32_t address = inst.RA ? state.gpr[inst.RA] + inst.SIMM_16 : inst.SIMM_16;
		return static_cast<T*>(allocator.GetInstructionReadPointer(address, sizeof(T)));
	}
	template<typename T>
	T* GetReadEffectiveArrayPointer(Common::Allocator& allocator, MachineState& state, Instruction inst, size_t count)
	{
		const uint32_t address = inst.RA ? state.gpr[inst.RA] + inst.SIMM_16 : inst.SIMM_16;
		return static_cast<T*>(allocator.GetInstructionReadPointer(address, sizeof(T) * count));
	}
	template<typename T>
	T* GetReadEffectivePointerU(Common::Allocator& allocator, MachineState& state, Instruction inst)
	{
		const uint32_t address = state.gpr[inst.RA] + inst.SIMM_16;
		return static_cast<T*>(allocator.GetInstructionReadPointer(address, sizeof(T)));
	}
	template<typename T>
	T* GetReadEffectivePointerX(Common::Allocator& allocator, MachineState& state, Instruction inst)
	{
		const uint32_t address = inst.RA ? state.gpr[inst.RA] + state.gpr[inst.RB] : state.gpr[inst.RB];
		return static_cast<T*>(allocator.GetInstructionReadPointer(address, sizeof(T)));
	}
	template<typename T>
	T* GetReadEffectivePointerUX(Common::Allocator& allocator, MachineState& state, Instruction inst)
	{
		const uint32_t address = state.gpr[inst.RA] + state.gpr[inst.RB];
		return static_cast<T*>(allocator.GetInstructionReadPointer(address, sizeof(T)));
	}
}
namespace PPCVM
{
	namespace Execution]=]
    classix_load_prefix "${classix_load_prefix}")
  if(NOT classix_load_prefix MATCHES "GetReadEffectivePointerUX")
    message(FATAL_ERROR "Could not patch Classix PPC low-memory reads")
  endif()
  set(classix_loadstore_text "${classix_load_prefix}${classix_loads}${classix_load_suffix}")
  # Stores check through the allocator's GetInstructionWritePointer, which
  # cocaine's allocator answers from a per-thread cache (see
  # src/kernel/classix_allocator.h); the check itself is Bless's.
  classix_replace(
    "return allocator.Bless(allocator.ToPointer<T>(address));"
    "return static_cast<T*>(allocator.GetInstructionWritePointer(address, sizeof(T)));"
    classix_loadstore_text "${classix_loadstore_text}" 4)
  # stfdx stored the FPR numbered like its base GPR instead of frS.
  classix_replace(
    "*GetEffectivePointerX<Real64>(allocator, state, inst) = state.fpr[inst.RA];"
    "*GetEffectivePointerX<Real64>(allocator, state, inst) = state.fpr[inst.FS];"
    classix_loadstore_text "${classix_loadstore_text}")
  if(NOT classix_loadstore_text MATCHES "Real64>\\(allocator, state, inst\\) = state.fpr\\[inst.FS\\];")
    message(FATAL_ERROR "Could not patch Classix stfdx")
  endif()
  # lswx cleared the register after the last one when the count was a
  # multiple of 4; stswx didn't wrap past r31; stwcx. reported failure.
  classix_replace(
    "if (i == 4)\n"
    "if (i == 4 && n > 0)\n"
    classix_loadstore_text "${classix_loadstore_text}")
  classix_replace(
    "\t\t\t\t\ti = 0;\n\t\t\t\t\tr++;\n\t\t\t\t}"
    "\t\t\t\t\ti = 0;\n\t\t\t\t\tr = (r + 1) & 31;\n\t\t\t\t}"
    classix_loadstore_text "${classix_loadstore_text}")
  classix_replace(
    "state.cr[0] = state.xer_so;"
    "state.cr[0] = 0x2 | state.xer_so;"
    classix_loadstore_text "${classix_loadstore_text}")
  if(NOT classix_loadstore_text MATCHES "if \\(i == 4 && n > 0\\)"
     OR NOT classix_loadstore_text MATCHES "r = \\(r \\+ 1\\) & 31;"
     OR NOT classix_loadstore_text MATCHES "cr\\[0\\] = 0x2 \\| state.xer_so;")
    message(FATAL_ERROR "Could not patch Classix string loads/stores")
  endif()
  # Loads and stores hand the allocator the interpreter's own access cache,
  # and use what it remembers there without a call when they can.
  classix_replace(
    "using namespace Common;\n"
    [=[using namespace Common;

namespace
{
	inline void* CheckedRead(const Common::Allocator& allocator, Common::InstructionAccessCache& cache,
		uint32_t address, size_t size)
	{
		if (void* pointer = cache.PassedRead(address, size)) return pointer;
		return allocator.GetInstructionReadPointer(address, size, cache);
	}
	inline void* CheckedWrite(const Common::Allocator& allocator, Common::InstructionAccessCache& cache,
		uint32_t address, size_t size)
	{
		if (void* pointer = cache.PassedWrite(address, size)) return pointer;
		return allocator.GetInstructionWritePointer(address, size, cache);
	}
}
]=]
    classix_loadstore_text "${classix_loadstore_text}")
  classix_replace(
    "Common::Allocator& allocator, MachineState& state"
    "Common::Allocator& allocator, Common::InstructionAccessCache& cache, MachineState& state"
    classix_loadstore_text "${classix_loadstore_text}" ALL)
  classix_replace("(allocator, state, inst" "(allocator, accessCache, state, inst"
    classix_loadstore_text "${classix_loadstore_text}" ALL)
  classix_replace(
    "allocator.GetInstructionReadPointer(address, sizeof(T)))"
    "CheckedRead(allocator, cache, address, sizeof(T)))"
    classix_loadstore_text "${classix_loadstore_text}" 4)
  classix_replace(
    "allocator.GetInstructionReadPointer(address, sizeof(T) * count))"
    "CheckedRead(allocator, cache, address, sizeof(T) * count))"
    classix_loadstore_text "${classix_loadstore_text}")
  classix_replace(
    "allocator.GetInstructionWritePointer(address, sizeof(T)))"
    "CheckedWrite(allocator, cache, address, sizeof(T)))"
    classix_loadstore_text "${classix_loadstore_text}" 4)
  set(classix_loadstore_patch
    ${CMAKE_CURRENT_BINARY_DIR}/classix-compat/LoadStoreInstructions.cpp)
  file(WRITE ${classix_loadstore_patch} "${classix_loadstore_text}")
  list(REMOVE_ITEM classix_interpreter_sources ${classix_loadstore_source})
  list(APPEND classix_interpreter_sources ${classix_loadstore_patch})
  set(classix_floating_point_source
    ${classix_SOURCE_DIR}/ClassixCore/PPCVM/Interpreter/FloatingPointInstructions.cpp)
  file(READ ${classix_floating_point_source} classix_floating_point_text)
  classix_replace(
    "#include \"Todo.h\""
    "#include \"Todo.h\"\n#include <cmath>\n#include <cstdint>\n#include <cstring>\n#include <limits>"
    classix_floating_point_text "${classix_floating_point_text}")
  classix_replace(
    "#include <limits>"
    [=[#include <limits>

namespace
{
	double ClassixRoundSingle(double value)
	{
		return static_cast<double>(static_cast<float>(value));
	}
	__attribute__((noinline)) double ClassixNegateFusedResult(double value)
	{
		if (std::isnan(value)) return value;
		std::uint64_t bits;
		std::memcpy(&bits, &value, sizeof(bits));
		bits ^= UINT64_C(0x8000000000000000);
		std::memcpy(&value, &bits, sizeof(value));
		return value;
	}
}]=]
    classix_floating_point_text "${classix_floating_point_text}")
  classix_replace(
    [=[		void Interpreter::faddx(Instruction inst)
		{
			throw InvalidInstructionException(inst);
		}]=]
    [=[		void Interpreter::faddx(Instruction inst)
		{
			state.fpr[inst.FS] = state.fpr[inst.FA] + state.fpr[inst.FB];
			PRAY_NO_FLAGS_NO_EXCEPTIONS();
		}]=]
    classix_floating_point_text "${classix_floating_point_text}")
  classix_replace(
    [=[		void Interpreter::fcmpo(Instruction inst)
		{
			throw InvalidInstructionException(inst);
		}]=]
    [=[		void Interpreter::fcmpo(Instruction inst)
		{
			const double left = state.fpr[inst.RA];
			const double right = state.fpr[inst.RB];
			state.cr[inst.CRFD] = std::isnan(left) || std::isnan(right)
				? 1 : left < right ? 8 : left > right ? 4 : 2;
		}]=]
    classix_floating_point_text "${classix_floating_point_text}")
  classix_replace(
    [=[		void Interpreter::fcmpu(Instruction inst)
		{
			throw InvalidInstructionException(inst);
		}]=]
    [=[		void Interpreter::fcmpu(Instruction inst)
		{
			const double left = state.fpr[inst.RA];
			const double right = state.fpr[inst.RB];
			state.cr[inst.CRFD] = std::isnan(left) || std::isnan(right)
				? 1 : left < right ? 8 : left > right ? 4 : 2;
		}]=]
    classix_floating_point_text "${classix_floating_point_text}")
  classix_replace(
    [=[		void Interpreter::faddsx(Instruction inst)
		{
			throw InvalidInstructionException(inst);
		}]=]
    [=[		void Interpreter::faddsx(Instruction inst)
		{
			state.fpr[inst.FS] = ClassixRoundSingle(
				state.fpr[inst.FA] + state.fpr[inst.FB]);
			PRAY_NO_FLAGS_NO_EXCEPTIONS();
		}]=]
    classix_floating_point_text "${classix_floating_point_text}")
  classix_replace(
    [=[		void Interpreter::fdivsx(Instruction inst)
		{
			throw InvalidInstructionException(inst);
		}]=]
    [=[		void Interpreter::fdivsx(Instruction inst)
		{
			state.fpr[inst.FS] = ClassixRoundSingle(state.fpr[inst.FA] / state.fpr[inst.FB]);
			PRAY_NO_FLAGS_NO_EXCEPTIONS();
		}]=]
    classix_floating_point_text "${classix_floating_point_text}")
  classix_replace(
    [=[		void Interpreter::fsubsx(Instruction inst)
		{
			float result = static_cast<float>(state.fpr[inst.FA]) - static_cast<float>(state.fpr[inst.FB]);
			state.fpr[inst.FS] = result;
			PRAY_NO_FLAGS_NO_EXCEPTIONS();
		}]=]
    [=[		void Interpreter::fsubsx(Instruction inst)
		{
			state.fpr[inst.FS] = ClassixRoundSingle(
				state.fpr[inst.FA] - state.fpr[inst.FB]);
			PRAY_NO_FLAGS_NO_EXCEPTIONS();
		}]=]
    classix_floating_point_text "${classix_floating_point_text}")
  classix_replace(
    [=[		void Interpreter::fmulsx(Instruction inst)
		{
			throw InvalidInstructionException(inst);
		}]=]
    [=[		void Interpreter::fmulsx(Instruction inst)
		{
			state.fpr[inst.FS] = ClassixRoundSingle(
				state.fpr[inst.FA] * state.fpr[inst.FC]);
			PRAY_NO_FLAGS_NO_EXCEPTIONS();
		}]=]
    classix_floating_point_text "${classix_floating_point_text}")
  classix_replace(
    [=[		void Interpreter::fmsubsx(Instruction inst)
		{
			throw InvalidInstructionException(inst);
		}]=]
    [=[		void Interpreter::fmsubsx(Instruction inst)
		{
			state.fpr[inst.FS] = ClassixRoundSingle(
				std::fma(state.fpr[inst.FA], state.fpr[inst.FC],
					-state.fpr[inst.FB]));
			PRAY_NO_FLAGS_NO_EXCEPTIONS();
		}]=]
    classix_floating_point_text "${classix_floating_point_text}")
  classix_replace(
    [=[		void Interpreter::fmaddsx(Instruction inst)
		{
			throw InvalidInstructionException(inst);
		}]=]
    [=[		void Interpreter::fmaddsx(Instruction inst)
		{
			state.fpr[inst.FS] = ClassixRoundSingle(
				std::fma(state.fpr[inst.FA], state.fpr[inst.FC],
					state.fpr[inst.FB]));
			PRAY_NO_FLAGS_NO_EXCEPTIONS();
		}]=]
    classix_floating_point_text "${classix_floating_point_text}")
  classix_replace(
    [=[		void Interpreter::fmaddx(Instruction inst)
		{
			state.fpr[inst.FS] = state.fpr[inst.FA] * state.fpr[inst.FC] + state.fpr[inst.FB];
			PRAY_NO_FLAGS_NO_EXCEPTIONS();
		}]=]
    [=[		void Interpreter::fmaddx(Instruction inst)
		{
			state.fpr[inst.FS] = std::fma(state.fpr[inst.FA], state.fpr[inst.FC], state.fpr[inst.FB]);
			if (inst.Rc) state.cr[1] = static_cast<std::uint8_t>(state.fpscr.hex >> 28);
		}]=]
    classix_floating_point_text "${classix_floating_point_text}")
  foreach(classix_fused_op IN ITEMS fmsubx fnmsubx fnmaddx)
    if(classix_fused_op STREQUAL "fmsubx")
      set(classix_fused_expression "std::fma(state.fpr[inst.FA], state.fpr[inst.FC], -state.fpr[inst.FB])")
    elseif(classix_fused_op STREQUAL "fnmsubx")
      set(classix_fused_expression "ClassixNegateFusedResult(std::fma(state.fpr[inst.FA], state.fpr[inst.FC], -state.fpr[inst.FB]))")
    else()
      set(classix_fused_expression "ClassixNegateFusedResult(std::fma(state.fpr[inst.FA], state.fpr[inst.FC], state.fpr[inst.FB]))")
    endif()
    classix_replace(
      "\t\tvoid Interpreter::${classix_fused_op}(Instruction inst)\n\t\t{\n\t\t\tthrow InvalidInstructionException(inst);\n\t\t}"
      "\t\tvoid Interpreter::${classix_fused_op}(Instruction inst)\n\t\t{\n\t\t\tstate.fpr[inst.FS] = ${classix_fused_expression};\n\t\t\tif (inst.Rc) state.cr[1] = static_cast<std::uint8_t>(state.fpscr.hex >> 28);\n\t\t}"
      classix_floating_point_text "${classix_floating_point_text}")
    string(FIND "${classix_floating_point_text}"
      "state.fpr[inst.FS] = ${classix_fused_expression};" classix_fused_position)
    if(classix_fused_position EQUAL -1)
      message(FATAL_ERROR "Could not implement Classix PPC ${classix_fused_op}")
    endif()
  endforeach()
  string(FIND "${classix_floating_point_text}"
    "state.fpr[inst.FS] = std::fma(state.fpr[inst.FA], state.fpr[inst.FC], state.fpr[inst.FB]);"
    classix_fmadd_position)
  if(classix_fmadd_position EQUAL -1)
    message(FATAL_ERROR "Could not implement Classix PPC fmadd")
  endif()
  classix_replace(
    [=[		void Interpreter::fnmsubsx(Instruction inst)
		{
			throw InvalidInstructionException(inst);
		}]=]
    [=[		void Interpreter::fnmsubsx(Instruction inst)
		{
			state.fpr[inst.FS] = ClassixRoundSingle(
				-std::fma(state.fpr[inst.FA], state.fpr[inst.FC],
					-state.fpr[inst.FB]));
			PRAY_NO_FLAGS_NO_EXCEPTIONS();
		}]=]
    classix_floating_point_text "${classix_floating_point_text}")
  classix_replace(
    [=[		void Interpreter::fnmaddsx(Instruction inst)
		{
			throw InvalidInstructionException(inst);
		}]=]
    [=[		void Interpreter::fnmaddsx(Instruction inst)
		{
			state.fpr[inst.FS] = ClassixRoundSingle(
				-std::fma(state.fpr[inst.FA], state.fpr[inst.FC],
					state.fpr[inst.FB]));
			PRAY_NO_FLAGS_NO_EXCEPTIONS();
		}]=]
    classix_floating_point_text "${classix_floating_point_text}")
  classix_replace(
    [=[		void Interpreter::fresx(Instruction inst)
		{
			throw InvalidInstructionException(inst);
		}]=]
    [=[		void Interpreter::fresx(Instruction inst)
		{
			state.fpr[inst.FS] = ClassixRoundSingle(
				1.0 / state.fpr[inst.FB]);
			PRAY_NO_FLAGS_NO_EXCEPTIONS();
		}]=]
    classix_floating_point_text "${classix_floating_point_text}")
  classix_replace(
    [=[		void Interpreter::fctiwzx(Instruction inst)
		{
			throw InvalidInstructionException(inst);
		}]=]
    [=[		void Interpreter::fctiwzx(Instruction inst)
		{
			const double value = state.fpr[inst.FB];
			std::int32_t result;
			if (std::isnan(value)) {
				result = std::numeric_limits<std::int32_t>::min();
			} else {
				const double truncated = std::trunc(value);
				if (truncated >= 2147483648.0)
					result = std::numeric_limits<std::int32_t>::max();
				else if (truncated < -2147483648.0)
					result = std::numeric_limits<std::int32_t>::min();
				else
					result = static_cast<std::int32_t>(truncated);
			}
			const std::uint64_t encoded = 0xFFF8000000000000ull |
				static_cast<std::uint32_t>(result);
			std::memcpy(&state.fpr[inst.FS], &encoded, sizeof(encoded));
			PRAY_NO_FLAGS_NO_EXCEPTIONS();
		}]=]
    classix_floating_point_text "${classix_floating_point_text}")
  if(NOT classix_floating_point_text MATCHES
      "state.fpr\\[inst.FS\\] = state.fpr\\[inst.FA\\] \\+ state.fpr\\[inst.FB\\];")
    message(FATAL_ERROR "Could not implement Classix PPC fadd")
  endif()
  if(NOT classix_floating_point_text MATCHES
      "ClassixRoundSingle\\(state.fpr\\[inst.FA\\] / state.fpr\\[inst.FB\\]\\)")
    message(FATAL_ERROR "Could not implement Classix PPC single-precision division")
  endif()
  if(NOT classix_floating_point_text MATCHES
      "std::trunc\\(value\\)")
    message(FATAL_ERROR "Could not implement Classix PPC fctiwz")
  endif()
  include("${CMAKE_SOURCE_DIR}/cmake/ClassixFNeg.cmake")
  set(classix_floating_point_patch
    ${CMAKE_CURRENT_BINARY_DIR}/classix-compat/FloatingPointInstructions.cpp)
  file(WRITE ${classix_floating_point_patch} "${classix_floating_point_text}")
  list(REMOVE_ITEM classix_interpreter_sources ${classix_floating_point_source})
  list(APPEND classix_interpreter_sources ${classix_floating_point_patch})
  # The interpreter loop and the instructions in one translation unit, so the
  # loop's dispatch switch can inline them. Two files define their own
  # GetCRBit in an anonymous namespace.
  set(classix_interpreter_unity
    ${CMAKE_CURRENT_BINARY_DIR}/classix-compat/InterpreterInstructions.cpp)
  set(classix_interpreter_unity_text
    "// Generated by cmake/ClassixPPCInterpreter.cmake.\n#include \"${classix_native_call_patch}\"\n#include \"${classix_integer_patch}\"\n#include \"${classix_loadstore_patch}\"\n#include \"${classix_floating_point_patch}\"\n#define GetCRBit ClassixSystemRegisterGetCRBit\n#include \"${classix_system_register_patch}\"\n#undef GetCRBit\n")
  if(EXISTS ${classix_interpreter_unity})
    file(READ ${classix_interpreter_unity} classix_interpreter_unity_old)
  else()
    set(classix_interpreter_unity_old "")
  endif()
  if(NOT classix_interpreter_unity_old STREQUAL classix_interpreter_unity_text)
    file(WRITE ${classix_interpreter_unity} "${classix_interpreter_unity_text}")
  endif()
  list(REMOVE_ITEM classix_interpreter_sources ${classix_native_call_patch}
    ${classix_integer_patch} ${classix_loadstore_patch} ${classix_floating_point_patch}
    ${classix_system_register_patch})
  list(APPEND classix_interpreter_sources ${classix_interpreter_unity})
  set(classix_file_mapping_header "${classix_SOURCE_DIR}/ClassixCore/Common/FileMapping.h")
  file(READ "${classix_file_mapping_header}" classix_file_mapping_text)
  if(NOT classix_file_mapping_text MATCHES "FileMapping\\(const void\\* data, size_t size\\)")
    classix_replace(
      "#include <string>"
      "#include <cstddef>\n#include <string>"
      classix_file_mapping_text "${classix_file_mapping_text}")
    classix_replace(
      "\t\tFileMapping(int fd);"
      "\t\tFileMapping(int fd);\n\t\tFileMapping(const void* data, size_t size);"
      classix_file_mapping_text "${classix_file_mapping_text}")
    if(NOT classix_file_mapping_text MATCHES "FileMapping\\(const void\\* data, size_t size\\)")
      message(FATAL_ERROR "Could not add Classix memory-backed mapping")
    endif()
    file(WRITE "${classix_file_mapping_header}" "${classix_file_mapping_text}")
  endif()
  file(READ "${classix_SOURCE_DIR}/ClassixCore/PEF/InstantiableSection.cpp"
    classix_pef_section_text)
  classix_replace(
    "memcpy(Data, sectionContent, totalSize);"
    "memcpy(Data, sectionContent, packedSize);\n\t\t\t\tmemset(Data + packedSize, 0, totalSize - packedSize);"
    classix_pef_section_text "${classix_pef_section_text}")
  if(NOT classix_pef_section_text MATCHES "memcpy\\(Data, sectionContent, packedSize\\)")
    message(FATAL_ERROR "Could not patch Classix PEF section initialization")
  endif()
  set(classix_pef_section_patch
    "${CMAKE_CURRENT_BINARY_DIR}/classix-compat/InstantiableSection.cpp")
  file(WRITE "${classix_pef_section_patch}" "${classix_pef_section_text}")
