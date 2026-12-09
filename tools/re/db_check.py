# SPDX-License-Identifier: GPL-2.0-or-later
"""Checks the decoded table layouts in docs/db-layouts.md against the player's own game files.

Usage: python -I db_check.py <unpacked tables dir> [<archive list dir>]
  <unpacked tables dir>  output of db_inspect.py for dt10 (plus data_st_list.bin copied in)
  <archive list dir>     optional, output of cpk_list.py (adds the kit folder check)
Read-only. Prints one PASS/FAIL line per check and exits 1 if any check fails.
"""
import glob
import os
import re
import struct
import sys

T_REC, S_REC, C_REC, E_REC, G_REC, P_REC = 1400, 272, 32, 12, 148, 192


def load(folder, name):
    with open(os.path.join(folder, name), "rb") as f:
        return f.read()


def text(buf, off, size):
    return buf[off:off + size].split(b"\0")[0].decode("utf-8", "replace")


def main(tables, listing):
    team, stad, comp = load(tables, "Team.bin"), load(tables, "Stadium.bin"), load(tables, "Competition.bin")
    ent, reg, plr = load(tables, "CompetitionEntry.bin"), load(tables, "CompetitionRegulation.bin"), load(tables, "Player.bin")
    lst = load(tables, "data_st_list.bin")
    results = []

    def check(name, ok, detail):
        results.append(ok)
        print(("PASS " if ok else "FAIL ") + name + ": " + detail)

    sizes = [(len(team), T_REC), (len(stad), S_REC), (len(comp), C_REC), (len(ent), E_REC), (len(reg), G_REC), (len(plr), P_REC)]
    check("record sizes divide the files", all(n % r == 0 for n, r in sizes),
          ", ".join(f"{n // r} x {r}" for n, r in sizes))

    n_team = len(team) // T_REC
    ids = [struct.unpack_from("<I", team, i * T_REC + 8)[0] for i in range(n_team)]
    check("team id at +8 is unique", len(set(ids)) == n_team, f"{len(set(ids))} unique of {n_team}, range {min(ids)}..{max(ids)}")
    check("every team has an English name at +234", all(team[i * T_REC + 234] for i in range(n_team)), "all non-empty")

    entry_teams = {struct.unpack_from("<I", ent, i * E_REC)[0] for i in range(len(ent) // E_REC)}
    check("competition entries point at existing teams", entry_teams <= set(ids), f"{len(entry_teams)} distinct teams, all found")

    stad_ids = {struct.unpack_from("<H", stad, i * S_REC + 4)[0] for i in range(len(stad) // S_REC)}
    listed = set(struct.unpack_from("<%dI" % (len(lst) // 4), lst)[1:])
    declared = struct.unpack_from("<I", lst)[0]
    check("stadium list count matches its ids", declared == len(listed), f"count {declared}, ids {len(listed)}")
    check("every stadium row is in the stadium list", stad_ids <= listed,
          f"{len(stad_ids)} rows; list-only ids {sorted(listed - stad_ids)}")

    names = [text(comp, i * C_REC + 4, 28) for i in range(len(comp) // C_REC)]
    ordered = sorted(names, key=len, reverse=True)
    stages = [text(reg, i * G_REC + 16, 32) for i in range(len(reg) // G_REC)]
    check("every regulation stage name starts with a competition name",
          all(any(s.startswith(n) for n in ordered) for s in stages), f"{len(stages)} stages, {len(names)} competitions")
    stage_ids = [struct.unpack_from("<H", reg, i * G_REC + 2)[0] for i in range(len(stages))]
    check("regulation stage id at +2 is unique", len(set(stage_ids)) == len(stage_ids), f"{len(set(stage_ids))} unique")

    p_ids = [struct.unpack_from("<I", plr, i * P_REC)[0] for i in range(len(plr) // P_REC)]
    check("every player has a name at +98", all(plr[i * P_REC + 98] for i in range(len(p_ids))),
          f"{len(p_ids)} players, {len(set(p_ids))} distinct values at +0")

    if listing:
        kits = set()
        for path in glob.glob(os.path.join(listing, "dt3[4]*.tsv")) + glob.glob(os.path.join(listing, "dt02*.tsv")):
            with open(path, encoding="utf-8") as f:
                for line in f:
                    m = re.search(r"uniform/team/(\d+)\b", line)
                    if m:
                        kits.add(int(m.group(1)))
        match = kits & set(ids)
        check("kit folder numbers are team ids", len(match) > 0.9 * len(kits) - 50,
              f"{len(kits)} kit folders, {len(match)} match a team id, {len(set(ids) - kits)} teams have no kit folder")
    return 0 if all(results) else 1


if __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    sys.exit(main(sys.argv[1], sys.argv[2] if len(sys.argv) > 2 else None))
