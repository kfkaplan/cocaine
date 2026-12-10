#!/usr/bin/env python3
"""End-to-end PPC Blue Box tests without a PowerPC cross compiler.

usage: python3 tests/bluebox.py [path/to/cocaine]

Builds tiny 32-bit PPC Mach-O guests directly, then runs each in JIT and
interpreter mode. The expected fast-trap numbers and argument roles follow
Apple's public XNU sources:
  osfmk/ppc/PPCcalls.h and PseudoKernel.c (xnu-1228.15.4)
  osfmk/ppc/PseudoKernel.h and mach/mach_host.defs (xnu-1228.15.4)
Only the ABI and observable behavior are used here; no Apple code is copied.
"""

import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile


ROOT = Path(__file__).resolve().parents[1]
BASE = 0x1000
TEXT_ENTRY = BASE + 0x200
DATA_BASE = 0x2000
DESC_PAGE = 0x4000
DESC = DESC_PAGE + 16  # BEDA starts after the four BTTD vector words.
TWI_TABLE = 0x5000
TASK_ID = 0x1234
TASK_ENV = 0x2345
NEW_STACK = 0x5800
OLD_STACK = 0x5700
KERN_FAILURE = 5


def align(value, to=0x1000):
    return (value + to - 1) & ~(to - 1)


class PPC:
    """Small label/fixup assembler for the PPC integer instructions used here."""

    def __init__(self):
        self.words = []
        self.labels = {}
        self.fixups = []
        self.address_fixups = []

    def label(self, name):
        if name in self.labels:
            raise ValueError("duplicate label: " + name)
        self.labels[name] = len(self.words)

    def emit(self, word):
        self.words.append(word & 0xFFFFFFFF)

    def li(self, rd, value):
        self.emit((14 << 26) | (rd << 21) | (value & 0xFFFF))

    def lis(self, rd, value):
        self.emit((15 << 26) | (rd << 21) | (value & 0xFFFF))

    def li_label(self, rd, label):
        index = len(self.words)
        self.li(rd, 0)
        self.address_fixups.append((index, label))

    def cmpwi(self, ra, value):
        self.emit((11 << 26) | (ra << 16) | (value & 0xFFFF))

    def cmpw(self, ra, rb):
        self.emit((31 << 26) | (ra << 16) | (rb << 11))

    def ori(self, ra, rs, immediate):
        self.emit((24 << 26) | (rs << 21) | (ra << 16) | (immediate & 0xFFFF))

    def mfcr(self, rd):
        self.emit((31 << 26) | (rd << 21) | (19 << 1))

    def mtcrf(self, mask, rs):
        self.emit((31 << 26) | (rs << 21) | (mask << 12) | (144 << 1))

    def lwz(self, rd, ra, disp):
        self.emit((32 << 26) | (rd << 21) | (ra << 16) | (disp & 0xFFFF))

    def stw(self, rs, ra, disp):
        self.emit((36 << 26) | (rs << 21) | (ra << 16) | (disp & 0xFFFF))

    def mfspr(self, rd, spr):
        encoded_spr = ((spr & 0x1F) << 16) | ((spr & 0x3E0) << 6)
        self.emit((31 << 26) | (rd << 21) | encoded_spr | (339 << 1))

    def twi(self, to, ra, immediate):
        self.emit((3 << 26) | (to << 21) | (ra << 16) | (immediate & 0xFFFF))

    def sc(self):
        self.emit(0x44000002)

    def branch(self, label, bo=20, bi=0):
        # A zero displacement is patched after all labels are known.
        index = len(self.words)
        self.emit((16 << 26) | (bo << 21) | (bi << 16))
        self.fixups.append((index, label, "bc"))

    def b(self, label):
        index = len(self.words)
        self.emit(18 << 26)
        self.fixups.append((index, label, "b"))

    def beq(self, label):
        self.branch(label, 12, 2)

    def bne(self, label):
        self.branch(label, 4, 2)

    def expect(self, reg, value, failure):
        ok = "expect_ok_%d" % len(self.words)
        self.cmpwi(reg, value)
        self.beq(ok)
        self.fail(failure)
        self.label(ok)

    def fail(self, status):
        self.li(3, status)
        self.li(0, 1)
        self.sc()

    def success(self):
        self.li(3, 0)
        self.li(0, 1)
        self.sc()

    def assemble(self):
        words = self.words[:]
        for at, target, kind in self.fixups:
            if target not in self.labels:
                raise ValueError("undefined label: " + target)
            delta = (self.labels[target] - at) * 4
            if kind == "b":
                if not -(1 << 25) <= delta < (1 << 25):
                    raise ValueError("branch out of range: " + target)
                words[at] |= delta & 0x03FFFFFC
            else:
                if not -(1 << 15) <= delta < (1 << 15):
                    raise ValueError("conditional branch out of range: " + target)
                words[at] |= delta & 0xFFFC
        for at, target in self.address_fixups:
            if target not in self.labels:
                raise ValueError("undefined label: " + target)
            address = TEXT_ENTRY + self.labels[target] * 4
            if address > 0x7FFF:
                raise ValueError("label does not fit in li: " + target)
            words[at] = (words[at] & 0xFFFF0000) | address
        return words

    def address(self, name):
        return TEXT_ENTRY + self.labels[name] * 4


def set_address(p, reg, value):
    if not 0 <= value <= 0x7FFF:
        raise ValueError("test address does not fit in li")
    p.li(reg, value)


def syscall(p, number):
    p.li(0, number)
    p.sc()


def expect_value(p, number, failure):
    p.expect(3, number, failure)


def guest_core():
    p = PPC()
    # Null parameters fail; the following valid enable confirms the failed
    # call did not leave state behind.
    set_address(p, 3, TASK_ID)
    set_address(p, 4, 0)
    set_address(p, 5, DESC)
    syscall(p, 0x6005)
    expect_value(p, KERN_FAILURE, 11)

    set_address(p, 3, TASK_ID)
    set_address(p, 4, TWI_TABLE)
    set_address(p, 5, DESC)
    syscall(p, 0x6005)
    expect_value(p, 0, 12)

    # XNU's bb_enable_bluebox rejects a second enable on the same thread.
    set_address(p, 3, TASK_ID)
    set_address(p, 4, TWI_TABLE)
    set_address(p, 5, DESC)
    syscall(p, 0x6005)
    expect_value(p, KERN_FAILURE, 13)

    # Task environment lookup rejects an unknown task ID and accepts the ID
    # associated with this thread by enable_bluebox.
    set_address(p, 3, TASK_ID + 1)
    set_address(p, 4, TASK_ENV)
    syscall(p, 0x6007)
    expect_value(p, 0xFFFFFFFF, 14)

    set_address(p, 3, TASK_ID)
    set_address(p, 4, TASK_ENV)
    syscall(p, 0x6007)
    expect_value(p, 0, 15)

    syscall(p, 0x6006)
    expect_value(p, 0, 16)

    # Disable clears the Blue Box association; duplicate disable and a later
    # task-environment lookup must therefore fail.
    syscall(p, 0x6006)
    expect_value(p, KERN_FAILURE, 17)
    set_address(p, 3, TASK_ID)
    set_address(p, 4, TASK_ENV)
    syscall(p, 0x6007)
    expect_value(p, 0xFFFFFFFF, 18)
    p.success()
    return p


def guest_invalid_descriptor():
    p = PPC()
    for desc, failure in ((0, 21), (0x7000, 22), (TEXT_ENTRY, 24)):
        set_address(p, 3, TASK_ID)
        set_address(p, 4, TWI_TABLE)
        set_address(p, 5, desc)
        syscall(p, 0x6005)
        expect_value(p, KERN_FAILURE, failure)
    set_address(p, 3, TASK_ID)
    set_address(p, 4, TWI_TABLE)
    set_address(p, 5, 0x4FF8)
    syscall(p, 0x6005)
    expect_value(p, 0, 23)
    syscall(p, 0x6006)
    expect_value(p, 0, 25)
    p.success()
    return p


def guest_trap_transition():
    p = PPC()
    # BTTD.TrapVector is at page base; BEDA fields are at DESC:
    # srr0 +0, srr1 +4, sprg0/new R1 +8, sprg1/saved R1 +12.
    p.li(1, OLD_STACK)
    set_address(p, 7, DESC)
    p.li(6, 0)
    p.stw(6, 7, 0)
    p.stw(6, 7, 4)
    p.li(6, NEW_STACK)
    p.stw(6, 7, 8)
    p.stw(6, 7, 12)
    set_address(p, 6, DESC_PAGE)
    p.li_label(8, "syscall_handler")
    p.stw(8, 6, 4)
    p.li_label(8, "trap_handler")
    p.stw(8, 6, 0)
    # InterruptVector == 0 selects the preemptive Blue Box mode.
    p.li(8, 0)
    p.stw(8, 6, 8)

    set_address(p, 3, TASK_ID)
    p.li_label(4, "twi_table")
    set_address(p, 5, DESC)
    syscall(p, 0x6005)
    expect_value(p, 0, 31)
    set_address(p, 3, TASK_ID)
    set_address(p, 4, TASK_ENV)
    syscall(p, 0x6007)
    expect_value(p, 0, 30)
    p.li(1, OLD_STACK)
    p.b("twi_table")
    # If the trap was not redirected, cocaine reports SIGTRAP instead of
    # reaching the handler/exit assertions below.

    p.label("trap_handler")
    # Verify both the exception PC and incoming stack saved in the guest
    # descriptor, plus the new R1 installed from BEDA.sprg0.
    set_address(p, 7, DESC)
    p.lwz(8, 7, 0)
    p.li_label(9, "twi_table")
    p.cmpw(8, 9)
    p.bne("bad_transition")
    p.lwz(8, 7, 12)
    p.cmpwi(8, OLD_STACK)
    p.bne("bad_transition")
    p.cmpwi(1, NEW_STACK)
    p.bne("bad_transition")

    # The table's offset 64 is the pseudo-kernel exit. It reloads PC from
    # BEDA.srr0 and CTR from BEDA.sprg1, then resumes at exit_resume.
    p.li(8, 0)
    p.stw(8, 7, 4)  # avoid stale unused BEDA.srr1 data
    p.li_label(8, "exit_resume")
    p.stw(8, 7, 0)
    p.li(8, 0x2468)
    p.stw(8, 7, 12)
    p.b("twi_exit")

    p.label("exit_resume")
    p.mfspr(9, 9)  # CTR
    p.cmpwi(9, 0x2468)
    p.bne("bad_transition")

    # The post-exit fast queries report preemptive mode in CR0.EQ and return
    # the task environment in r0. Preserve diagnostic status until the
    # syscall-vector handler can exit the guest without another redirect.
    set_address(p, 6, DESC_PAGE)
    p.li(10, 0)
    p.stw(10, 6, 64)
    p.li(0, -1)
    p.sc()
    p.beq("preemptive_query_ok")
    p.li(10, 34)
    p.stw(10, 6, 64)
    p.b("queries_done")
    p.label("preemptive_query_ok")
    p.li(0, -2)
    p.sc()
    p.cmpwi(0, TASK_ENV)
    p.beq("task_env_query_ok")
    p.li(10, 35)
    p.stw(10, 6, 64)
    p.label("task_env_query_ok")
    p.label("queries_done")

    # A normal syscall after pseudo-kernel exit must be redirected through
    # BTTD.SysCallVector. Its vector verifies the saved post-sc PC and R1,
    # then disables Blue Box while still in pseudo-kernel context.
    p.li(1, OLD_STACK)
    p.li(0, 0x2222)
    p.sc()
    p.label("syscall_resume")
    p.fail(55)  # Reached only if the ordinary syscall was not intercepted.

    p.label("syscall_handler")
    set_address(p, 7, DESC)
    p.lwz(8, 7, 0)
    p.li_label(9, "syscall_resume")
    p.cmpw(8, 9)
    p.bne("bad_transition")
    p.lwz(8, 7, 12)
    p.cmpwi(8, OLD_STACK)
    p.bne("bad_transition")
    p.cmpwi(1, NEW_STACK)
    p.bne("bad_transition")
    set_address(p, 6, DESC_PAGE)
    p.lwz(3, 6, 64)
    p.cmpwi(3, 0)
    p.beq("syscall_success")
    p.li(0, 1)
    p.sc()
    p.label("syscall_success")
    syscall(p, 0x6006)
    expect_value(p, 0, 32)
    p.success()

    p.label("bad_transition")
    p.fail(33)

    # Blue Box treats the 64-byte slot as the pseudo-kernel exit. The two
    # actual TWI instructions live at table offsets 0 and 64.
    p.label("twi_table")
    p.twi(31, 0, 0)
    for _ in range(15):
        p.emit(0x60000000)  # nop
    p.label("twi_exit")
    p.twi(31, 0, 0)
    return p


def guest_interrupt_notification():
    p = PPC()
    set_address(p, 6, DESC_PAGE)
    p.li_label(8, "interrupt_vector")
    p.stw(8, 6, 8)
    p.lis(8, 0x0001)  # kInPseudoKernel
    p.stw(8, 6, 32)
    p.lis(8, 0x0050)
    p.stw(8, 6, 44)
    set_address(p, 3, TASK_ID)
    set_address(p, 4, TWI_TABLE)
    set_address(p, 5, DESC)
    syscall(p, 0x6005)
    expect_value(p, 0, 61)

    # Self-notification posts directly to the backup CR2 bits.
    syscall(p, 0x7FFA)
    expect_value(p, 0, 62)
    p.lwz(8, 6, 32)
    p.lis(9, 0x0001)
    p.ori(9, 9, 5)
    p.cmpw(8, 9)
    p.bne("bad_notification")
    syscall(p, 0x6006)
    expect_value(p, 0, 63)
    p.success()
    p.label("bad_notification")
    p.fail(64)
    p.label("interrupt_vector")
    p.success()
    return p


def guest_nonpreemptive_transition():
    p = PPC()
    set_address(p, 6, DESC_PAGE)
    set_address(p, 7, DESC)
    p.li_label(8, "trap_vector")
    p.stw(8, 6, 0)
    p.li_label(8, "syscall_vector")
    p.stw(8, 6, 4)
    p.li_label(8, "wrong_vector")
    p.stw(8, 6, 8)  # A nonzero InterruptVector marks the nonpreemptive thread.
    p.li_label(8, "pending_vector")
    p.stw(8, 6, 12)
    p.li(8, NEW_STACK)
    p.stw(8, 7, 8)
    p.lis(8, 2)
    p.ori(8, 8, 12)
    p.stw(8, 6, 32)  # system context, with a different old CR2 backup
    p.li(8, 2)
    p.stw(8, 6, 40)  # pending interrupt mask

    set_address(p, 3, TASK_ID)
    p.li_label(4, "twi_table")
    set_address(p, 5, DESC)
    syscall(p, 0x6005)
    expect_value(p, 0, 81)

    # Changing the guest descriptor after registration must not change the
    # registered trap, pending or syscall vectors.
    p.li_label(8, "wrong_vector")
    for offset in (0, 4, 12):
        p.stw(8, 6, offset)
    p.li(1, OLD_STACK)
    p.lis(8, 0x00A0)
    p.mtcrf(0x20, 8)  # CR2 = A
    p.b("twi_table")

    p.label("trap_vector")
    p.lwz(8, 6, 32)
    p.lis(9, 1)
    p.ori(9, 9, 10)
    p.cmpw(8, 9)  # pseudo-kernel context, saved CR2 = A
    p.bne("bad_entry")
    p.lwz(8, 7, 0)
    p.li_label(9, "twi_table")
    p.cmpw(8, 9)
    p.bne("bad_entry")
    p.lwz(8, 7, 12)
    p.cmpwi(8, OLD_STACK)
    p.bne("bad_entry")
    p.cmpwi(1, NEW_STACK)
    p.bne("bad_entry")

    # Exiting to alternate context with a masked pending interrupt must
    # divert to the registered pending vector instead of the requested PC.
    p.lis(8, 3)
    p.stw(8, 6, 36)
    p.li_label(8, "resume")
    p.stw(8, 7, 0)
    p.li(8, 0x2468)
    p.stw(8, 7, 12)
    p.li(1, 0x5600)
    p.b("twi_exit")

    p.label("pending_vector")
    p.mfspr(8, 9)
    p.cmpwi(8, 0x2468)
    p.bne("bad_pending")
    p.cmpwi(1, NEW_STACK)
    p.bne("bad_pending")
    p.lwz(8, 7, 12)
    p.cmpwi(8, 0x5600)
    p.bne("bad_pending")
    p.lwz(8, 7, 0)
    p.li_label(9, "resume")
    p.cmpw(8, 9)
    p.bne("bad_pending")
    p.lwz(8, 6, 32)
    p.lis(9, 1)
    p.ori(9, 9, 10)
    p.cmpw(8, 9)  # aborted exit leaves the ICW in pseudo-kernel context
    p.bne("bad_pending")

    # Resume in system context. Clear CR2 first so its restoration is visible.
    p.lis(8, 2)
    p.stw(8, 6, 36)
    p.li(8, 0)
    p.mtcrf(0x20, 8)
    p.b("twi_exit")

    p.label("resume")
    p.mfcr(10)
    p.lis(9, 0x00F0)
    # and r8,r10,r9, without modifying the condition register
    p.emit((31 << 26) | (10 << 21) | (8 << 16) | (9 << 11) | (28 << 1))
    p.lis(9, 0x00A0)
    p.cmpw(8, 9)
    p.bne("bad_resume")
    p.lwz(8, 6, 32)
    p.lis(9, 2)
    p.ori(9, 9, 10)
    p.cmpw(8, 9)
    p.bne("bad_resume")
    p.mfspr(8, 9)
    p.cmpwi(8, 0x5600)
    p.bne("bad_resume")

    # After the successful exit, any ordinary syscall goes to the snapshot
    # of SysCallVector; the handler can then safely disable the assist.
    p.li(0, 0x2222)
    p.sc()
    p.fail(85)
    p.label("syscall_vector")
    syscall(p, 0x6006)
    expect_value(p, 0, 86)
    p.success()
    p.label("bad_entry")
    p.fail(82)
    p.label("bad_pending")
    p.fail(83)
    p.label("bad_resume")
    p.fail(84)
    p.label("wrong_vector")
    p.fail(87)

    p.label("twi_table")
    p.twi(31, 0, 0)
    for _ in range(15):
        p.emit(0x60000000)
    p.label("twi_exit")
    p.twi(31, 0, 0)
    return p


def guest_cross_thread_notification():
    p = PPC()
    set_address(p, 6, DESC_PAGE)
    p.li_label(8, "unexpected_interrupt")
    p.stw(8, 6, 8)
    p.lis(8, 2)  # system context
    p.stw(8, 6, 32)
    p.lis(8, 0x0050)  # post CR2 bits 0101
    p.stw(8, 6, 44)
    set_address(p, 3, TASK_ID)
    set_address(p, 4, TWI_TABLE)
    set_address(p, 5, DESC)
    syscall(p, 0x6005)
    expect_value(p, 0, 91)

    p.li_label(3, "worker")
    p.li(4, 0)
    p.li(5, 256)
    syscall(p, 366)
    p.b("thread_failure")  # BSD success skips this instruction.

    p.li(8, 0)
    p.mtcrf(0x20, 8)
    p.li_label(3, "worker")
    p.li(4, 0)
    p.li(5, 0x4000)
    p.li(6, 0)
    p.li(7, 0)
    syscall(p, 360)
    p.b("thread_failure")

    # Delivery is asynchronous; ppc_run yields to the kernel between slices.
    # The runner's subprocess timeout bounds this loop if delivery is broken.
    p.lis(9, 0x00F0)
    p.lis(11, 0x0050)
    p.label("wait_for_cr2")
    p.mfcr(10)
    p.emit((31 << 26) | (10 << 21) | (8 << 16) | (9 << 11) | (28 << 1))
    p.cmpw(8, 11)
    p.bne("wait_for_cr2")
    syscall(p, 0x6006)
    expect_value(p, 0, 92)
    p.success()

    p.label("worker")
    syscall(p, 0x7FFA)  # PPC fast traps do not skip the following instruction.
    p.cmpwi(3, 0)
    p.bne("notify_failure")
    p.li(3, 0)
    p.li(4, 0)
    p.li(5, 0)
    p.li(6, 0)
    syscall(p, 361)
    p.fail(93)  # thread termination must not return
    p.label("notify_failure")
    p.fail(94)
    p.label("thread_failure")
    p.fail(95)
    p.label("unexpected_interrupt")
    p.fail(96)
    return p


def guest_privilege_denied():
    p = PPC()
    set_address(p, 3, TASK_ID)
    set_address(p, 4, TWI_TABLE)
    set_address(p, 5, DESC)
    syscall(p, 0x6005)
    expect_value(p, KERN_FAILURE, 71)
    p.success()
    return p


def guest_unrelated_trap(after_disable=False):
    p = PPC()
    if after_disable:
        set_address(p, 3, TASK_ID)
        set_address(p, 4, TWI_TABLE)
        set_address(p, 5, DESC)
        syscall(p, 0x6005)
        expect_value(p, 0, 41)
        syscall(p, 0x6006)
        expect_value(p, 0, 42)
    p.twi(31, 0, 0)
    p.success()  # An unrelated/unhandled trap must not reach this point.
    return p


def macho(p):
    code = b"".join(struct.pack(">I", word) for word in p.assemble())
    code_off = TEXT_ENTRY - BASE
    text_size = align(code_off + len(code))
    text = bytearray(text_size)
    text[code_off:code_off + len(code)] = code

    data_size = 0x4000
    data = bytearray(data_size)
    # Keep the BTTD/BEDA page and data TWI-table addressable and writable. The
    # exception guest places its actual PPC trap slots in executable text; it
    # tests kernel transitions, not firmware's table-generation code.

    def segment(name, vmaddr, vmsize, fileoff, filesize, maxprot, initprot):
        return struct.pack(">II16sIIIIIIII", 1, 56, name.encode(), vmaddr, vmsize,
                           fileoff, filesize, maxprot, initprot, 0, 0)

    commands = [
        segment("__PAGEZERO", 0, BASE, 0, 0, 0, 0),
        segment("__TEXT", BASE, text_size, 0, len(text), 7, 5),
        segment("__DATA", DATA_BASE, data_size, len(text), len(data), 7, 3),
    ]
    thread_state = [0] * 40
    thread_state[0] = TEXT_ENTRY
    commands.append(struct.pack(">IIII", 5, 176, 1, 40) +
                    struct.pack(">40I", *thread_state))
    load_commands = b"".join(commands)
    header = struct.pack(">7I", 0xFEEDFACE, 18, 0, 2, len(commands),
                         len(load_commands), 1)
    if len(header) + len(load_commands) > 0x200:
        raise ValueError("Mach-O load commands do not fit in header room")
    text[:len(header) + len(load_commands)] = header + load_commands
    return bytes(text) + bytes(data)


CASES = [
    ("fast-traps", guest_core, 0, None, True),
    ("invalid-descriptor", guest_invalid_descriptor, 0, None, True),
    ("trap-and-pseudo-kernel-exit", guest_trap_transition, 0, None, True),
    ("nonpreemptive-pending-exit", guest_nonpreemptive_transition, 0, None, True),
    ("interrupt-self-notification", guest_interrupt_notification, 0, None, True),
    ("interrupt-cross-thread", guest_cross_thread_notification, 0, None, True),
    ("privilege-denied", guest_privilege_denied, 0, None, False),
    ("unrelated-trap", lambda: guest_unrelated_trap(), 128 + 5, "trap instruction", True),
    ("trap-after-disable", lambda: guest_unrelated_trap(True), 128 + 5, "trap instruction", True),
]


def run_case(cocaine, path, mode, expected_status, expected_text, as_root):
    env = os.environ.copy()
    env["COCAINE_NO_VIEWER"] = "1"
    env["COCAINE_JIT"] = str(mode)
    try:
        command = [str(cocaine)]
        if as_root:
            command.append("--as-root")
        command.append(str(path))
        result = subprocess.run(
            command,
            cwd=ROOT, env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
            text=True, timeout=20,
        )
    except subprocess.TimeoutExpired:
        return False, "timed out after 20s"
    output = result.stdout + result.stderr
    if result.returncode != expected_status:
        detail = "exit %d, expected %d" % (result.returncode, expected_status)
        if output:
            detail += "\n" + "\n".join(output.rstrip().splitlines()[-12:])
        return False, detail
    if expected_text and expected_text not in output:
        return False, "expected diagnostic %r was absent" % expected_text
    return True, ""


def main(argv):
    cocaine = Path(argv[1]).expanduser().resolve() if len(argv) > 1 else ROOT / "build/cocaine"
    if len(argv) > 2:
        print("usage: python3 tests/bluebox.py [path/to/cocaine]", file=sys.stderr)
        return 2
    if not cocaine.is_file():
        print("cocaine executable not found: %s" % cocaine, file=sys.stderr)
        return 2

    passed = failed = skipped = 0
    with tempfile.NamedTemporaryFile(prefix="bluebox-", suffix=".macho") as binary:
        for name, guest, expected_status, expected_text, as_root in CASES:
            if name == "privilege-denied" and os.geteuid() == 0:
                print("SKIP privilege-denied (host process is already root)")
                skipped += 1
                continue
            binary.seek(0)
            binary.truncate()
            binary.write(macho(guest()))
            binary.flush()
            for mode, label in ((1, "JIT"), (0, "interpreter")):
                ok, detail = run_case(cocaine, Path(binary.name), mode, expected_status, expected_text, as_root)
                if ok:
                    print("PASS %s (%s)" % (name, label))
                    passed += 1
                else:
                    print("FAIL %s (%s): %s" % (name, label, detail))
                    failed += 1
    print("%d passed, %d failed, %d skipped" % (passed, failed, skipped))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
