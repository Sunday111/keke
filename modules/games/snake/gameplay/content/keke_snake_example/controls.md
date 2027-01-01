# Snake

Before starting, press M to cycle between solo, local duel and CPU rival. G cycles through 19×11, 29×15 and 43×23. Press Space or click to start. Solo starts immediately. In a duel, both snakes wait for a three-second countdown. You can queue turns during the countdown.

- Steer with WASD or the arrows in solo. In a duel, player one has WASD and player two has the arrows. Against the CPU, use WASD. The rival seeks the fruit while avoiding confined spaces and head-on collisions.
- Eat apples to grow. The interval drops by one tick every ten apples, using the leading score in a duel. It can shorten by at most one third. At the default settings, speed rises from 5 to 7.5 cells per second over 40 apples. Turns queue two deep. Direct reversals are ignored.
- A wall or body collision ends the round. Both snakes move together. Entering a vacated tail cell is safe. A head-on collision, head swap or simultaneous crash is a draw.
- E pauses or resumes. R returns to setup and keeps the chosen settings and session best.
- Keys 1, 2 and 3 select phosphor, amber and ice. The in-game palette is independent of the editor colours in editor.style.json.

The Arcade cabinet object sets players (1–2), computer (1 for a CPU opponent with two players), grid (1–3), palette (1–3), scanlines (0 or 1), step_ticks (3–30, initially 12 for five cells per second) and target (0 for a full board, otherwise apples to win). Open sprint.json for a one-apple round. The CLI reports the total apples and the outcome from player one's perspective. The message identifies the winner.
