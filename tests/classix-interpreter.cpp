#include "kernel/classix_allocator.h"
#include "Interpreter.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unistd.h>

namespace {
PPCVM::MachineState* state;
PPCVM::Execution::Interpreter* interpreter;
Common::UInt32* instruction;
int failures = 0;

void run(uint32_t encoded) {
  *instruction = encoded;
  interpreter->ExecuteOne(instruction);
}

void expect(const char* name, uint32_t actual, uint32_t expected) {
  if (actual == expected) return;
  std::fprintf(stderr, "%s: got %08x, expected %08x\n", name, actual, expected);
  ++failures;
}

uint32_t x_form(uint32_t xo, uint32_t d, uint32_t a, uint32_t b) {
  return (31u << 26) | (d << 21) | (a << 16) | (b << 11) | (xo << 1);
}
}

int main() {
  GuestMemory memory;
  std::string error;
  if (!memory.init(true, error)) {
    std::fprintf(stderr, "cannot initialize guest memory: %s\n", error.c_str());
    return 1;
  }
  ClassixGuestAllocator allocator(memory);
  PPCVM::MachineState machine;
  PPCVM::Execution::Interpreter vm(allocator, machine);
  state = &machine;
  interpreter = &vm;
  instruction = reinterpret_cast<Common::UInt32*>(
      allocator.Allocate(Common::AllocationDetails("interpreter test", 4), 4));

  // cmpi is a signed compare, even when rA - SIMM overflows.
  machine.xer = 0;
  machine.gpr[3] = 0x7fffffff;
  run((11u << 26) | (3u << 16) | 0xffff);  // cmpi cr0,r3,-1
  expect("cmpi overflow", machine.cr[0], 0x4);
  machine.gpr[3] = 0x80000000;
  run((11u << 26) | (2u << 23) | (3u << 16) | 1);  // cmpi cr2,r3,1
  expect("cmpi underflow", machine.cr[2], 0x8);

  // cmp and cmpl copy XER[SO] to the CR field.
  machine.xer = 0;
  machine.xer_so = 1;
  machine.gpr[3] = machine.gpr[4] = 7;
  run(x_form(0, 0, 3, 4));  // cmp cr0,r3,r4
  expect("cmp so", machine.cr[0], 0x3);
  run(x_form(32, 4, 3, 4));  // cmpl cr1,r3,r4
  expect("cmpl so", machine.cr[1], 0x3);
  run((11u << 26) | (3u << 16) | 7);  // cmpi cr0,r3,7
  expect("cmpi so", machine.cr[0], 0x3);

  // srawx sets CA only when a negative value loses 1-bits.
  machine.xer = 0;
  machine.gpr[3] = 0xfffffff8;
  machine.gpr[4] = 2;
  run(x_form(792, 3, 3, 4));  // sraw r3,r3,r4
  expect("sraw exact", machine.gpr[3], 0xfffffffe);
  expect("sraw exact ca", machine.xer_ca, 0);
  machine.gpr[3] = 0xfffffff9;
  run(x_form(792, 3, 3, 4));
  expect("sraw inexact", machine.gpr[3], 0xfffffffe);
  expect("sraw inexact ca", machine.xer_ca, 1);

  // addme and subfme carry out whenever CA was already set.
  machine.xer = 0;
  machine.xer_ca = 1;
  machine.gpr[4] = 0;
  run(x_form(234, 3, 4, 0));  // addme r3,r4
  expect("addme", machine.gpr[3], 0);
  expect("addme ca", machine.xer_ca, 1);
  machine.xer = 0;
  machine.xer_ca = 1;
  machine.gpr[4] = 0xffffffff;
  run(x_form(232, 3, 4, 0));  // subfme r3,r4
  expect("subfme", machine.gpr[3], 0);
  expect("subfme ca", machine.xer_ca, 1);
  machine.xer = 0;
  machine.gpr[4] = 0xffffffff;
  run(x_form(232, 3, 4, 0));
  expect("subfme no carry", machine.gpr[3], 0xffffffff);
  expect("subfme no carry ca", machine.xer_ca, 0);

  // A rotate by 0 keeps the value.
  machine.gpr[4] = 0x12345678;
  run((21u << 26) | (4u << 21) | (3u << 16) | (31u << 1));  // rlwinm r3,r4,0,0,31
  expect("rlwinm 0", machine.gpr[3], 0x12345678);

  // stfdx stores frS, not the FPR numbered like its base register.
  auto* buffer = static_cast<uint8_t*>(
      allocator.Allocate(Common::AllocationDetails("stfdx test", 16), 16));
  machine.fpr[1] = 1.5;
  machine.fpr[3] = 7.0;
  machine.gpr[3] = allocator.ToIntPtr(buffer);
  machine.gpr[4] = 8;
  run(x_form(727, 1, 3, 4));  // stfdx f1,r3,r4
  expect("stfdx high", (uint32_t(buffer[8]) << 24) | (buffer[9] << 16) | (buffer[10] << 8) | buffer[11],
         0x3ff80000);

  // lswx of a whole number of words leaves the next register alone, and
  // stswx wraps from r31 to r0.
  for (int i = 0; i < 16; ++i) buffer[i] = uint8_t(i + 1);
  machine.xer = 8;
  machine.gpr[3] = allocator.ToIntPtr(buffer);
  machine.gpr[4] = 0;
  machine.gpr[10] = 0xdeadbeef;
  run(x_form(533, 8, 3, 4));  // lswx r8,r3,r4
  expect("lswx r8", machine.gpr[8], 0x01020304);
  expect("lswx r9", machine.gpr[9], 0x05060708);
  expect("lswx r10", machine.gpr[10], 0xdeadbeef);
  machine.gpr[31] = 0xa1a2a3a4;
  machine.gpr[0] = 0xb1b2b3b4;
  machine.gpr[4] = 8;
  run(x_form(661, 31, 3, 4));  // stswx r31,r3,r4
  expect("stswx wrap", (uint32_t(buffer[12]) << 24) | (buffer[13] << 16) | (buffer[14] << 8) | buffer[15],
         0xb1b2b3b4);

  // stwcx. reports success in CR0[EQ].
  machine.xer = 0;
  machine.gpr[4] = 0;
  run(x_form(150, 9, 3, 4) | 1);  // stwcx. r9,r3,r4
  expect("stwcx.", machine.cr[0], 0x2);

  // bclrl branches to the old LR and then links.
  machine.lr = allocator.ToIntPtr(buffer);
  *instruction = (19u << 26) | (20u << 21) | (16u << 1) | 1;  // blrl
  const auto* next = interpreter->ExecuteOne(instruction);
  expect("blrl target", allocator.ToIntPtr(next), allocator.ToIntPtr(buffer));
  expect("blrl link", machine.lr, allocator.ToIntPtr(instruction) + 4);

  auto* stack = allocator.Allocate(Common::AllocationDetails("fault stack", 256), 256);
  const uint32_t stackAddress = allocator.ToIntPtr(stack);
  std::memset(stack, 0, 256);
  auto write32 = [&](size_t offset, uint32_t value) {
    stack[offset] = value >> 24; stack[offset + 1] = value >> 16;
    stack[offset + 2] = value >> 8; stack[offset + 3] = value;
  };
  write32(0, stackAddress + 64);
  write32(64, stackAddress + 128);
  write32(72, 0x12345678);
  write32(136, 0x87654321);
  int output[2];
  if (pipe(output)) return 1;
  const int stderrCopy = dup(STDERR_FILENO);
  if (stderrCopy < 0 || dup2(output[1], STDERR_FILENO) < 0) return 1;
  close(output[1]);
  const char* oldFault = std::getenv("COCAINE_FAULT_CODE");
  const std::string savedFault = oldFault ? oldFault : "";
  const bool hadFault = oldFault != nullptr;
  setenv("COCAINE_FAULT_CODE", "1", 1);
  auto* historyCode = reinterpret_cast<Common::UInt32*>(
      allocator.Allocate(Common::AllocationDetails("fault history code", 20), 20));
  auto* historyData = allocator.Allocate(Common::AllocationDetails("fault history data", 64), 64);
  std::memset(historyData, 0, 64);
  historyData[38] = historyData[39] = 0xff;
  const uint32_t historyPC = allocator.ToIntPtr(historyCode);
  const uint32_t historyAddress = allocator.ToIntPtr(historyData);
  historyCode[0] = 0xab830026;  // lha r28,38(r3)
  historyCode[1] = x_form(343, 5, 3, 6);  // lhax r5,r3,r6
  historyCode[2] = 0x48000009;  // bl +8
  historyCode[3] = 0x60000000;
  historyCode[4] = 0xa8040004;  // lha r0,4(r4)
  machine.gpr[1] = stackAddress;
  machine.gpr[3] = historyAddress;
  machine.gpr[4] = 0xdead0000;
  machine.gpr[6] = 38;
  bool faulted = false;
  try { vm.Execute(historyCode); }
  catch (const PPCVM::Execution::InterpreterException&) { faulted = true; }
  std::fflush(stderr);
  if (dup2(stderrCopy, STDERR_FILENO) < 0) return 1;
  close(stderrCopy);
  if (hadFault) setenv("COCAINE_FAULT_CODE", savedFault.c_str(), 1);
  else unsetenv("COCAINE_FAULT_CODE");
  std::string trace;
  char chunk[1024];
  ssize_t count;
  while ((count = read(output[0], chunk, sizeof chunk)) > 0) trace.append(chunk, count);
  close(output[0]);
  char expectedLoad[200], expectedIndexedLoad[200], expectedCall[160];
  std::snprintf(expectedLoad, sizeof expectedLoad,
      "last negative halfword load r28 pc=0x%08x address=0x%08x "
      "base=0x%08x offset=0x00000026 value=0xffffffff",
      historyPC, historyAddress + 38, historyAddress);
  std::snprintf(expectedIndexedLoad, sizeof expectedIndexedLoad,
      "last negative halfword load r5 pc=0x%08x address=0x%08x "
      "base=0x%08x offset=0x00000026 value=0xffffffff",
      historyPC + 4, historyAddress + 38, historyAddress);
  std::snprintf(expectedCall, sizeof expectedCall,
      "recent call pc=0x%08x r3=0x%08x r4=0xdead0000",
      historyPC + 8, historyAddress);
  if (!faulted || trace.find("Classix PPC frame 0") == std::string::npos ||
      trace.find("return=0x12345678") == std::string::npos ||
      trace.find("return=0x87654321") == std::string::npos ||
      trace.find("Classix PPC frame 2") != std::string::npos ||
      trace.find("Classix PPC saved registers memory") == std::string::npos ||
      trace.find(expectedLoad) == std::string::npos ||
      trace.find(expectedIndexedLoad) == std::string::npos ||
      trace.find(expectedCall) == std::string::npos ||
      trace.find("negative halfword source (at fault)") == std::string::npos) {
    std::fprintf(stderr, "fault stack trace missing or invalid:\n%s", trace.c_str());
    ++failures;
  }

  return failures ? 1 : 0;
}
