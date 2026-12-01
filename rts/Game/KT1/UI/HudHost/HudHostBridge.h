/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 interface: Spring.KT1.HudHost for hud_core.lua while it runs (LUA-FREE U01). Unsynced; synced callers get nothing.
//
//   PanelRect(id) -> handled[, x, y, width, height]: actual visible GL bounds, or handled with no bounds.
//   PanelClearance() -> ordered camera bounds and signature. Both panel calls read the current HUD only
//        from LuaUI with active native mode, and return nothing when the caller must use Lua.
//   TakeVisibility(wants, hidden) -> true when the active LuaUI owner takes the initial string wishes.
//   ReleaseVisibility() -> current wishes, even after the switch was disabled.
//   ShowPanel(id, on) -> handled; updates one wish and writes its class if the element exists.
//   PanelWanted(id) -> logical visibility (false is a handled answer).
//   SetVisibility(hidden[, hideAll]) -> handled; changes the overall hide and optionally the root hide-all class.
//   StartLayout(profile) -> layout, migrated: apply the saved layout migration to this UI profile.
//   Apply(uiscale, displayScale, ecoDp, layoutC) -> dpRatio, effectiveScale, applied
//         uiscale: the profile's percent (nil or 0: none saved); displayScale: the windowed display's scale (nil: none);
//         ecoDp: the economy panel's measured height in dp (nil: not yet); layoutC: bool (nil: true).
//         On: sets the dp ratio of the RmlUi context "hud". Check: only works it out (the Lua sets its own).
//   Report(dpRatio)  -> nothing: check mode, the dp ratio the Lua set (compared with the last Apply)
//   ClampScale(pct)  -> the OPT-UISCALE range, 50 to 200
//   UpdateStatus(hidden, buildPreview) -> text (possibly empty) once the native RmlUi model owns #status, nil otherwise.
//   ClearStatus()    -> removes the native model and its bindings from the shared HUD document.
//   OpenDocument(widget) -> true when the active host owns the document in the LuaUI HUD context.
//   CloseDocument()  -> closes that document, even if the runtime host switch is now off. LuaUI only.

#ifndef KT1_UI_HUD_HOST_BRIDGE_H
#define KT1_UI_HUD_HOST_BRIDGE_H

struct lua_State;

namespace KT1 {

void PushHudHostBridge(lua_State* L);   // fills the table on top of the stack
void ResetHudPanelVisibility();

} // namespace KT1

#endif
