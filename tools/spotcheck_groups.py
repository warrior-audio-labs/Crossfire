#!/usr/bin/env python3
"""Replica spot-checks for Crossfire channel-groups semantics."""
fails = []
def chk(name, cond):
    print(("PASS " if cond else "FAIL ") + name)
    if not cond: fails.append(name)

# Group gain curve: db<=-90 -> 0 else 10^(db/20).
def gg(db): return 0.0 if db <= -90 else 10 ** (db / 20)
chk("group gain curve", gg(-90) == 0.0 and gg(0) == 1.0 and abs(gg(6) - 1.995) < 0.01 and abs(gg(-6) - 0.501) < 0.01)

# Active truth table: active = !muted && !grpMuted && (!anySolo || soloed || grpSolo)
def active(muted, grp_muted, any_solo, soloed, grp_solo):
    return (not muted) and (not grp_muted) and ((not any_solo) or soloed or grp_solo)
chk("no solos: plain pass/mute", active(False, False, False, False, False) and not active(True, False, False, False, False))
chk("group mute silences soloed channel", not active(False, True, True, True, False))
chk("channel solo passes under anySolo", active(False, False, True, True, False))
chk("group solo passes member under anySolo", active(False, False, True, False, True))
chk("non-solo member silent under anySolo", not active(False, False, True, False, False))
chk("group-member solo passes own group mute? no: muted wins", not active(False, True, True, False, True))

# Assignment model: single group per channel; menu toggle semantics.
assign = [0]*16
def menu_toggle(ch, g):
    assign[ch] = 0 if assign[ch] == g else g
menu_toggle(3, 2); menu_toggle(3, 4); menu_toggle(3, 4); menu_toggle(9, 4)
chk("single-group assignment + untoggle", assign[3] == 0 and assign[9] == 4)

# Persistence rules matrix (keepCurrent x key present).
def load_groups(keep_current, present):
    cur = [2]*16
    if present:
        return [1]*16
    return cur if keep_current else [0]*16
chk("patch load absent clears (keepCurrent=false)", load_groups(False, False) == [0]*16)
chk("fx-preset load absent keeps (keepCurrent=true)", load_groups(True, False) == [2]*16)
chk("mixer import absent clears in dialog wrapper", load_groups(False, False) == [0]*16)

print("FAILURES:", fails if fails else "none")
raise SystemExit(1 if fails else 0)
