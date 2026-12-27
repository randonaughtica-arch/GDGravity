# GD Gravity

Give editor objects **gravity**. Watch them fall, bounce, skid and tumble, then bake the whole thing into <cl>keyframes</c>.

Baked levels are ordinary levels. <cg>Players don't need this mod.</c>

## How to use it

1. Select some objects and press the <cg>green</c> gravity button at the top left of the editor.
2. Give them rules and press <cg>Apply</c>.
3. Press the <cl>blue</c> button, then <cy>Watch</c> to see what happens.
4. Happy with it? Press <cy>Bake</c>. The animation triggers end up selected, so you can move them to where the action should start.

## Rules

- **Falls**: starting speed and direction, spin, friction, bounce, weight, air drag, its own gravity, and jumping by itself
- **Solid**: things land on it. Give it a speed and it becomes a conveyor belt
- **Pad**: turns any object into a jump pad
- **Ignore**: everything passes through it
- **Glue Together**: the selected objects move as one piece

Blocks, slopes, jump pads and gravity portals already in your level join in by themselves.

## Good to know

- Speeds are in blocks per second. Directions are in degrees: <cy>0</c> right, <cy>90</c> up, <cy>180</c> left, <cy>270</c> down.
- Each moving thing uses two group IDs and one trigger. Raise **Max Error** to use fewer keyframes.
- Baking again replaces the previous bake.
- Rules are saved with the level.
