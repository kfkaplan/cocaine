#pragma once

#include "kernel/classix_file_manager.h"
#include "../../cmake/ClassixNativeFile.h"

// The UI receives catalog labels and row indices, never filesystem paths.
// 0 cancels, positive values select a row (one based), -1 goes up,
// -2 opens Classic documents, and -3 opens the application folder.
using ClassixFileChooser = int32_t (*)(InterfaceLib::Globals*, uint32_t,
    const std::string&, const std::string&, const std::vector<ClassixFileChoice>&);
using ClassixNativeChooser = ClassixNativeFileReply (*)(InterfaceLib::Globals*, bool,
    const std::string&, const std::string&, const std::string&, const std::string&);

extern "C" void classix_native_standard_file(InterfaceLib::Globals*, PPCVM::MachineState*,
    bool standard_reply, bool save, ClassixOpenRoot, ClassixNativeChooser = nullptr);

extern "C" void classix_standard_file(InterfaceLib::Globals*, PPCVM::MachineState*,
    bool standard_reply, ClassixOpenRoot, ClassixFileChooser = nullptr);
// StandardPutFile (standard_reply) or SFPutFile: asks for a name in the
// catalog through the head's Save panel.
extern "C" void classix_standard_put_file(InterfaceLib::Globals*, PPCVM::MachineState*,
    bool standard_reply, ClassixOpenRoot);
int classix_open_guest_root();
