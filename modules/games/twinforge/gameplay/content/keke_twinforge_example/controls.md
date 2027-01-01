# Twinforge

Press M to cycle through local co-op, CPU partner and solo. Space or a click starts play. P pauses both pieces. R resets the board and keeps the mode.

| Action | Copper, left | Ice, right |
| --- | --- | --- |
| Slide | A and D | Left and Right |
| Rotate clockwise | E | Right Ctrl |
| Soft drop | S | Down |
| Hard drop | W | Up |

Pieces can cross the middle. Each stays with its original player. The outlines show where each piece would land with its partner in the current position. Once a piece locks, its partner can finish the row. A new pair arrives when both pieces lock. Clear one row for 100 points, two together for 400, or three together for 900. The pace increases every three rows. Leave space for both new pieces or the round ends.

In CPU mode the partner evaluates possible landings against your projected position. It favours complete rows and avoids holes. The solo board is narrower and uses Copper's controls.

The Foundry object sets players (1 or 2), computer (1 to automate Ice), fall_ticks (5–120), target (rows to clear, 0 for endless play) and foundation (1 for a practice row). Open sprint.json in the editor and hard-drop both starting pieces to complete the practice row.
