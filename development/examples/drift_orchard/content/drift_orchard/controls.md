# Drift Orchard

Gather all twelve seeds in sixty seconds. Move the basket with WASD or the arrow keys. Press Space to switch between Sun (+) and Moon (−). Your magnetic field pulls in matching fruit and pushes the other kind away. The outer dotted ring marks its reach.

Every red thorn costs a shield. The basket briefly flashes red after a hit. Keep moving to avoid another hit when the shield recovers. Lose three shields or run out of time and the harvest ends. Press R to replay the same layout.

## First harvest

1. Steer right along the lower row of golden Sun seeds.
2. Flip to Moon as you turn north at the last golden seed.
3. Sweep left across the blue Moon seeds, avoiding the red thorns between the rows.

Open `challenge.json` for Wild Harvest. The initial seed positions vary with the run seed. Restart repeats the same placements.

## Tune a scene

- Select Basket to change movement speed, magnet radius or strength. Select its child Polarity ring to hide or move the indicator.
- Select Orchard to change the target count or the recovery interval. The starting layout has twelve seeds. Recovery is measured in ticks at 60 ticks per second.
- Each seed has a `moon` flag and a `scatter` distance. A scatter distance of zero keeps the authored starting position.
