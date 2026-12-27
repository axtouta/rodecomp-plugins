#pragma once

class CGameMode;

namespace preview {
  // Monster GIDs occupy the AID field of actor entries and actions. The separate character ID is for PCs.
  constexpr unsigned kMonsterGid = 0x7f000001;
  bool Spawn(CGameMode& game, unsigned job, int x, int y);
  bool Attack(CGameMode& game, unsigned damage, bool critical);
}
