#include "kernel/classix_toolbox_internal.h"

#include <cstring>

namespace {
using namespace classix_tb;

// The ninth and later arguments remain on the guest stack, unchanged by call().
void glue(Native target, Globals* globals, State* state, unsigned strings,
          unsigned outputs, unsigned points, bool output_on_success = false) {
  uint32_t args[] = {state->r3, state->r4, state->r5, state->r6,
                     state->r7, state->r8, state->r9, state->r10};
  uint32_t destinations[8] = {};
  Scratch scratch(globals, 8 * 256);
  for (unsigned i = 0; i < 8; ++i) {
    const unsigned bit = 1u << i;
    if (points & bit) {
      if (!valid(globals, args[i], 4)) {
        state->r3 = err(kParamErr);
        return;
      }
      args[i] = r32(globals, args[i]);
    } else if (strings & bit) {
      if (!args[i]) continue;
      const uint32_t source = args[i];
      uint8_t* result = scratch.data() + i * 256;
      unsigned length = 0;
      while (length < 255 && valid(globals, source + length) &&
             r8(globals, source + length)) {
        result[length + 1] = r8(globals, source + length);
        ++length;
      }
      result[0] = static_cast<uint8_t>(length);
      args[i] = scratch.address() + i * 256;
    } else if (outputs & bit) {
      destinations[i] = args[i];
      if (args[i]) args[i] = scratch.address() + i * 256;
    }
  }
  State caller = *state;
  const uint32_t result = call(target, globals, &caller,
                               {args[0], args[1], args[2], args[3],
                                args[4], args[5], args[6], args[7]});
  if (!output_on_success || result == 0) {
    for (unsigned i = 0; i < 8; ++i) {
      if (!destinations[i]) continue;
      const uint8_t* text = scratch.data() + i * 256;
      const size_t length = text[0];
      if (valid(globals, destinations[i], length + 1)) {
        std::memcpy(ptr(globals, destinations[i]), text + 1, length);
        w8(globals, destinations[i] + length, 0);
      }
    }
  }
  state->r3 = result;
}

// Masks use bit zero for the first argument (r3).
#define GLUE(name, target, strings, outputs, points) \
  CLASSIX_TOOLBOX(name) { \
    glue(InterfaceLib_##target, globals, state, strings, outputs, points); \
  }
#define GLUE_ERR(name, target, strings, outputs, points) \
  CLASSIX_TOOLBOX(name) { \
    glue(InterfaceLib_##target, globals, state, strings, outputs, points, true); \
  }

GLUE(addresource, AddResource, 0x08, 0, 0)
GLUE(appendmenu, AppendMenu, 0x02, 0, 0)
GLUE(create, Create, 0x01, 0, 0)
GLUE(createresfile, CreateResFile, 0x01, 0, 0)
GLUE(dibadmount, DIBadMount, 0, 0, 0x01)
GLUE(dizero, DIZero, 0x02, 0, 0)
GLUE(dragcontrol, DragControl, 0, 0, 0x02)
GLUE(draggrayrgn, DragGrayRgn, 0, 0, 0x02)
GLUE(dragwindow, DragWindow, 0, 0, 0x02)
GLUE(eject, Eject, 0x01, 0, 0)
GLUE(findcontrol, FindControl, 0, 0, 0x01)
GLUE(finddialogitem, FindDialogItem, 0, 0, 0x02)
GLUE(findwindow, FindWindow, 0, 0, 0x01)
GLUE(flushvol, FlushVol, 0x01, 0, 0)
GLUE(fsdelete, FSDelete, 0x01, 0, 0)
GLUE(fsopen, FSOpen, 0x01, 0, 0)
GLUE(fsrename, Rename, 0x05, 0, 0)
GLUE(get1namedresource, Get1NamedResource, 0x02, 0, 0)
GLUE(getcontroltitle, GetControlTitle, 0, 0x02, 0)
GLUE(getdialogitemtext, GetDialogItemText, 0, 0x02, 0)
GLUE(getfinfo, GetFInfo, 0x01, 0, 0)
GLUE(getmenuitemtext, GetMenuItemText, 0, 0x04, 0)
GLUE(getnamedresource, GetNamedResource, 0x02, 0, 0)
GLUE(getresinfo, GetResInfo, 0, 0x08, 0)
GLUE_ERR(getvinfo, GetVInfo, 0, 0x02, 0)
GLUE_ERR(getvol, GetVol, 0, 0x01, 0)
GLUE(getwtitle, GetWTitle, 0, 0x02, 0)
GLUE(growwindow, GrowWindow, 0, 0, 0x02)
GLUE(insertmenuitem, InsertMenuItem, 0x02, 0, 0)
GLUE(laddtocell, LAddToCell, 0, 0, 0x04)
GLUE(lcellsize, LCellSize, 0, 0, 0x01)
GLUE(lclick, LClick, 0, 0, 0x01)
GLUE(lclrcell, LClrCell, 0, 0, 0x01)
GLUE(ldraw, LDraw, 0, 0, 0x01)
GLUE(lgetcell, LGetCell, 0, 0, 0x04)
GLUE(lgetcelldatalocation, LGetCellDataLocation, 0, 0, 0x04)
GLUE(lnew, LNew, 0, 0, 0x04)
GLUE(lrect, LRect, 0, 0, 0x02)
GLUE(lsetcell, LSetCell, 0, 0, 0x04)
GLUE(lsetselect, LSetSelect, 0, 0, 0x02)
GLUE(menuselect, MenuSelect, 0, 0, 0x01)
GLUE(newcolordialog, NewColorDialog, 0x04, 0, 0)
GLUE(newcontrol, NewControl, 0x04, 0, 0)
GLUE(newcwindow, NewCWindow, 0x04, 0, 0)
GLUE(newdialog, NewDialog, 0x04, 0, 0)
GLUE(newmenu, NewMenu, 0x02, 0, 0)
GLUE(newwindow, NewWindow, 0x04, 0, 0)
GLUE(opendeskacc, OpenDeskAcc, 0x01, 0, 0)
GLUE(opendriver, OpenDriver, 0x01, 0, 0)
GLUE(openresfile, OpenResFile, 0x01, 0, 0)
GLUE(openrf, OpenRF, 0x01, 0, 0)
GLUE(openrfperm, OpenRFPerm, 0x01, 0, 0)
GLUE(paramtext, ParamText, 0x0f, 0, 0)
GLUE(rstflock, RstFLock, 0x01, 0, 0)
GLUE(setcontroltitle, SetControlTitle, 0x02, 0, 0)
GLUE(setdialogitemtext, SetDialogItemText, 0x02, 0, 0)
GLUE(setfinfo, SetFInfo, 0x01, 0, 0)
GLUE(setflock, SetFLock, 0x01, 0, 0)
GLUE(setmenuitemtext, SetMenuItemText, 0x04, 0, 0)
GLUE(setresinfo, SetResInfo, 0x04, 0, 0)
GLUE(setvol, SetVol, 0x01, 0, 0)
GLUE(setwtitle, SetWTitle, 0x02, 0, 0)
// SFReply contains a Str63, not a C string.
GLUE(sfgetfile, SFGetFile, 0x02, 0, 0x01)
GLUE(sfpgetfile, SFPGetFile, 0x02, 0, 0x01)
GLUE(sfpputfile, SFPPutFile, 0x06, 0, 0x01)
GLUE(sfputfile, SFPutFile, 0x06, 0, 0x01)
GLUE(teclick, TEClick, 0, 0, 0x01)
GLUE(testcontrol, TestControl, 0, 0, 0x02)
GLUE(trackbox, TrackBox, 0, 0, 0x02)
GLUE(trackcontrol, TrackControl, 0, 0, 0x02)
GLUE(trackgoaway, TrackGoAway, 0, 0, 0x02)
GLUE(unmountvol, UnmountVol, 0x01, 0, 0)

#undef GLUE
#undef GLUE_ERR
}  // namespace
