# ClassixInterfaceToolboxUtilities patches; included in Classix execution order.
  set(classix_datetime_cpp "${classix_compat_dir}/InterfaceLib/DateTimeUtils.cpp")
  file(READ "${classix_datetime_cpp}" classix_datetime_text)
  if(NOT classix_datetime_text MATCHES "kernel/classix_datetime.h")
    classix_replace( "#include \"Prototypes.h\""
      "#include \"kernel/classix_datetime.h\"\n#include \"Prototypes.h\""
      classix_datetime_text "${classix_datetime_text}")
  endif()
  set(classix_datetime_index 0)
  foreach(classix_datetime_name IN ITEMS DateToSeconds GetDateTime GetTime
      ReadDateTime SecondsToDate SetDateTime SetTime LongDateToSeconds
      LongSecondsToDate ValidDate)
    if(classix_datetime_name STREQUAL "GetDateTime")
      set(classix_datetime_old "CFAbsoluteTime time = CFAbsoluteTimeGetCurrent();\n\tCFAbsoluteTime since1904 = time + 3061152000;\n\tuint32_t seconds = static_cast<uint32_t>(since1904);\n\t*globals->allocator.ToPointer<Common::UInt32>(state->r3) = Common::UInt32(seconds);")
    else()
      set(classix_datetime_old "throw PPCVM::NotImplementedException(__func__);")
    endif()
    set(classix_datetime_call "classix_datetime(globals, state, ${classix_datetime_index});")
    classix_replace(
      "void InterfaceLib_${classix_datetime_name}(InterfaceLib::Globals* globals, MachineState* state)\n{\n\t${classix_datetime_old}\n}"
      "void InterfaceLib_${classix_datetime_name}(InterfaceLib::Globals* globals, MachineState* state)\n{\n\t${classix_datetime_call}\n}"
      classix_datetime_text "${classix_datetime_text}")
    string(FIND "${classix_datetime_text}" "${classix_datetime_call}" classix_datetime_position)
    if(classix_datetime_position EQUAL -1)
      message(FATAL_ERROR "Could not patch Classix ${classix_datetime_name}")
    endif()
    math(EXPR classix_datetime_index "${classix_datetime_index} + 1")
  endforeach()
  file(WRITE "${classix_datetime_cpp}" "${classix_datetime_text}")

  set(classix_dialog_cpp "${classix_compat_dir}/InterfaceLib/Dialogs.cpp")
  file(READ "${classix_dialog_cpp}" classix_dialog_text)
  classix_replace( "#include \"Prototypes.h\""
    "#include \"kernel/classix_dialog.h\"\n#include \"Prototypes.h\""
    classix_dialog_text "${classix_dialog_text}")
  # ParamText leaves a string unchanged when its argument is NIL.
  classix_replace(
    "\t\tconst char* pascalString = globals->allocator.ToPointer<char>(state->gpr[3 + i]);"
    "\t\tif (state->gpr[3 + i] == 0)\n\t\t\tcontinue;\n\t\tconst char* pascalString = globals->allocator.ToPointer<char>(state->gpr[3 + i]);"
    classix_dialog_text "${classix_dialog_text}")
  classix_replace(
    "void InterfaceLib_GetNewDialog(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);"
    "void InterfaceLib_GetNewDialog(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tclassix_get_new_dialog(globals, state);"
    classix_dialog_text "${classix_dialog_text}")
  classix_replace(
    "void InterfaceLib_DisposeDialog(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    "void InterfaceLib_DisposeDialog(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tclassix_dispose_dialog(globals, state);\n}"
    classix_dialog_text "${classix_dialog_text}")
  foreach(classix_dialog_entry IN ITEMS
      "DrawDialog|classix_draw_dialog"
      "UpdateDialog|classix_draw_dialog"
      "CountDITL|classix_count_ditl"
      "FindDialogItem|classix_find_dialog_item"
      "GetDialogItem|classix_get_dialog_item"
      "SetDialogItem|classix_set_dialog_item"
      "GetDialogItemText|classix_get_dialog_item_text"
      "SetDialogItemText|classix_set_dialog_item_text"
      "SelectDialogItemText|classix_select_dialog_item_text"
      "SetDialogDefaultItem|classix_set_dialog_default_item"
      "SetDialogCancelItem|classix_set_dialog_cancel_item"
      "StdFilterProc|classix_standard_dialog_filter"
      "ModalDialog|classix_modal_dialog"
      "Alert|classix_alert"
      "GetAlertStage|classix_get_alert_stage"
      "ResetAlertStage|classix_reset_alert_stage")
    classix_replace( "|" ";" classix_dialog_parts "${classix_dialog_entry}")
    list(GET classix_dialog_parts 0 classix_dialog_name)
    list(GET classix_dialog_parts 1 classix_dialog_function)
    classix_replace(
      "void InterfaceLib_${classix_dialog_name}(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
      "void InterfaceLib_${classix_dialog_name}(InterfaceLib::Globals* globals, MachineState* state)\n{\n\t${classix_dialog_function}(globals, state);\n}"
      classix_dialog_text "${classix_dialog_text}")
    string(FIND "${classix_dialog_text}"
      "void InterfaceLib_${classix_dialog_name}(InterfaceLib::Globals* globals, MachineState* state)\n{\n\t${classix_dialog_function}(globals, state);"
      classix_dialog_position)
    if(classix_dialog_position EQUAL -1)
      message(FATAL_ERROR "Could not patch Classix ${classix_dialog_name}")
    endif()
  endforeach()
  if(NOT classix_dialog_text MATCHES "classix_get_new_dialog\\(globals, state\\)" OR
     NOT classix_dialog_text MATCHES "classix_dispose_dialog\\(globals, state\\)")
    message(FATAL_ERROR "Could not patch Classix dialog lifecycle")
  endif()
  file(WRITE "${classix_dialog_cpp}" "${classix_dialog_text}")

  set(classix_fixmath_cpp "${classix_compat_dir}/InterfaceLib/FixMath.cpp")
  file(READ "${classix_fixmath_cpp}" classix_fixmath_text)
  if(NOT classix_fixmath_text MATCHES "kernel/classix_fixmath.h")
    classix_replace( "#include \"Prototypes.h\""
      "#include \"kernel/classix_fixmath.h\"\n#include \"Prototypes.h\""
      classix_fixmath_text "${classix_fixmath_text}")
  endif()
  set(classix_fixmath_index 0)
  foreach(classix_fixmath_name IN ITEMS Fix2Frac Fix2Long Fix2X FixATan2 FixDiv
      FixMul FixRatio FixRound Frac2Fix Frac2X FracCos FracDiv FracMul FracSin
      FracSqrt Long2Fix X2Fix X2Frac)
    set(classix_fixmath_call "classix_fixmath(state, ${classix_fixmath_index});")
    classix_replace(
      "void InterfaceLib_${classix_fixmath_name}(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
      "void InterfaceLib_${classix_fixmath_name}(InterfaceLib::Globals* globals, MachineState* state)\n{\n\t${classix_fixmath_call}\n}"
      classix_fixmath_text "${classix_fixmath_text}")
    string(FIND "${classix_fixmath_text}" "${classix_fixmath_call}" classix_fixmath_position)
    if(classix_fixmath_position EQUAL -1)
      message(FATAL_ERROR "Could not patch Classix ${classix_fixmath_name}")
    endif()
    math(EXPR classix_fixmath_index "${classix_fixmath_index} + 1")
  endforeach()
  file(WRITE "${classix_fixmath_cpp}" "${classix_fixmath_text}")

  set(classix_widemath_cpp "${classix_compat_dir}/InterfaceLib/Unknown.cpp")
  file(READ "${classix_widemath_cpp}" classix_widemath_text)
  if(NOT classix_widemath_text MATCHES "kernel/classix_fixmath.h")
    classix_replace( "#include \"Prototypes.h\""
      "#include \"kernel/classix_fixmath.h\"\n#include \"Prototypes.h\""
      classix_widemath_text "${classix_widemath_text}")
  endif()
  set(classix_widemath_index 18)
  foreach(classix_widemath_name IN ITEMS WideAdd WideBitShift WideCompare WideDivide
      WideMultiply WideNegate WideShift WideSquareRoot WideSubtract WideWideDivide)
    set(classix_widemath_call "classix_widemath(globals, state, ${classix_widemath_index});")
    classix_replace(
      "void InterfaceLib_${classix_widemath_name}(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
      "void InterfaceLib_${classix_widemath_name}(InterfaceLib::Globals* globals, MachineState* state)\n{\n\t${classix_widemath_call}\n}"
      classix_widemath_text "${classix_widemath_text}")
    string(FIND "${classix_widemath_text}" "${classix_widemath_call}" classix_widemath_position)
    if(classix_widemath_position EQUAL -1)
      message(FATAL_ERROR "Could not patch Classix ${classix_widemath_name}")
    endif()
    math(EXPR classix_widemath_index "${classix_widemath_index} + 1")
  endforeach()
  file(WRITE "${classix_widemath_cpp}" "${classix_widemath_text}")

  set(classix_color_picker_cpp "${classix_compat_dir}/InterfaceLib/ColorPicker.cpp")
  file(READ "${classix_color_picker_cpp}" classix_color_picker_text)
  if(NOT classix_color_picker_text MATCHES "kernel/classix_color.h")
    classix_replace( "#include \"Prototypes.h\""
      "#include \"kernel/classix_color.h\"\n#include \"Prototypes.h\""
      classix_color_picker_text "${classix_color_picker_text}")
  endif()
  foreach(classix_picker_entry IN ITEMS
      "CMY2RGB:0" "HSL2RGB:1" "HSV2RGB:2"
      "RGB2CMY:3" "RGB2HSL:4" "RGB2HSV:5"
      "Fix2SmallFract:6" "SmallFract2Fix:7")
    classix_replace( ":" ";" classix_picker_parts "${classix_picker_entry}")
    list(GET classix_picker_parts 0 classix_picker_name)
    list(GET classix_picker_parts 1 classix_picker_operation)
    if(classix_picker_operation LESS 6)
      set(classix_picker_call "classix_color_picker_convert(globals, state, ${classix_picker_operation});")
    else()
      set(classix_picker_call "classix_color_picker_fraction(state, ${classix_picker_operation});")
    endif()
    classix_replace(
      "void InterfaceLib_${classix_picker_name}(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
      "void InterfaceLib_${classix_picker_name}(InterfaceLib::Globals* globals, MachineState* state)\n{\n\t${classix_picker_call}\n}"
      classix_color_picker_text "${classix_color_picker_text}")
    string(FIND "${classix_color_picker_text}" "${classix_picker_call}" classix_picker_position)
    if(classix_picker_position EQUAL -1)
      message(FATAL_ERROR "Could not patch Classix ${classix_picker_name}")
    endif()
  endforeach()
  classix_replace(
    "void InterfaceLib_GetColor(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    "void InterfaceLib_GetColor(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tclassix_get_color(globals, state);\n}"
    classix_color_picker_text "${classix_color_picker_text}")
  if(NOT classix_color_picker_text MATCHES "classix_get_color\\(globals, state\\)")
    message(FATAL_ERROR "Could not patch Classix GetColor")
  endif()
  file(WRITE "${classix_color_picker_cpp}" "${classix_color_picker_text}")

  set(classix_fragments_cpp "${classix_compat_dir}/InterfaceLib/CodeFragments.cpp")
  file(READ "${classix_fragments_cpp}" classix_fragments_text)
  if(NOT classix_fragments_text MATCHES "kernel/classix_fragments.h")
    classix_replace( "#include \"Prototypes.h\""
      "#include \"Prototypes.h\"\n#include \"kernel/classix_fragments.h\""
      classix_fragments_text "${classix_fragments_text}")
  endif()
  foreach(classix_fragment_entry IN ITEMS "GetMemFragment:get_mem_fragment" "CloseConnection:close_connection")
    classix_replace( ":" ";" classix_fragment_parts "${classix_fragment_entry}")
    list(GET classix_fragment_parts 0 classix_fragment_name)
    list(GET classix_fragment_parts 1 classix_fragment_handler)
    classix_replace(
      "void InterfaceLib_${classix_fragment_name}(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
      "void InterfaceLib_${classix_fragment_name}(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tclassix_${classix_fragment_handler}(globals, state);\n}"
      classix_fragments_text "${classix_fragments_text}")
    if(NOT classix_fragments_text MATCHES "classix_${classix_fragment_handler}\\(globals, state\\)")
      message(FATAL_ERROR "Could not patch Classix ${classix_fragment_name}")
    endif()
  endforeach()
  file(WRITE "${classix_fragments_cpp}" "${classix_fragments_text}")
  include("${CMAKE_SOURCE_DIR}/cmake/ClassixHandleState.cmake")
  include("${CMAKE_SOURCE_DIR}/cmake/ClassixMaxMem.cmake")
  include("${CMAKE_SOURCE_DIR}/cmake/ClassixCIcon.cmake")
  include("${CMAKE_SOURCE_DIR}/cmake/ClassixStandardFile.cmake")
