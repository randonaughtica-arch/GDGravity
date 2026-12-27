# GD Gravity

<img src="logo.png" width="150" alt="the GD Gravity logo" />

A [Geode](https://geode-sdk.org) mod for the Geometry Dash 2.2091 editor. Give objects gravity, watch them
fall, bounce, skid and tumble, then bake the motion into **keyframes**. Baked levels are ordinary levels, so
players don't need the mod.

![Sample scene played back from generated keyframes](docs/demo.gif)

*A sample scene, played back from the keyframes the mod generates (the dots) by the test program, not
recorded in Geometry Dash.*

See [about.md](about.md) for how to use it.

## How it works

1. **Collect.** Objects with rules, plus the level's blocks, slopes, jump pads and gravity portals, become
   shapes in a [Box2D](https://github.com/erincatto/box2d) world. One block is one metre.
2. **Simulate.** 200 steps a second, recording every body 100 times a second.
3. **Fit.** Each path is covered with as few keyframes as possible while staying within *Max Error* of the
   simulation. Constant acceleration is exactly GD's *Ease In* with rate 2, so a long fall can be one hop.
4. **Bake.** Each body gets a target group with a group parent, a chain of keyframe objects with a group of
   their own, and a Keyframe Animation trigger joining the two.

| Path | What it is |
| --- | --- |
| `src/core` | Physics, keyframe fitting, level strings, saving. No Geode, so it can be tested alone |
| `src/editor/Session.cpp` | Reading objects from the level, baking, previewing |
| `src/editor/Popups.cpp` | The three windows |
| `src/main.cpp` | Hooks: editor buttons, saving rules inside the level |
| `tests` | Tests for `src/core`, and the program behind the picture above |

## Building

```sh
geode build
```

Every push also builds for all platforms on GitHub Actions; the `.geode` file is in the run's
**Build Output** artifact.

The physics tests need only CMake and a C++20 compiler:

```sh
cmake -S tests -B build-tests && cmake --build build-tests && ./build-tests/tests
```
