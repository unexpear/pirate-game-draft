# Pirate game

[![CI](https://github.com/unexpear/pirate-game-draft/actions/workflows/ci.yml/badge.svg)](https://github.com/unexpear/pirate-game-draft/actions/workflows/ci.yml)

**Sea Trial** is a playable C++ prototype for a pirate game that combines sailing
and shipbuilding. Sail around Cayo Perdido, trade broadsides with an AI ship,
or shape a new hull in the yard and see how it handles on the water.

[Build and run the game](native/README.md#build-and-run) on Linux with Vulkan
or Windows with Direct3D 11. You can also [run the tests](native/README.md#run-the-tests)
without the graphics submodules or a display.

Start in **Sail**. Use **W/S** to raise or lower sail and **A/D** to steer.
Hold **Q** to track the patrol. Tap **Space** to fire or **Shift** to brace.
Press **Y** to [build a ship](native/README.md#build-and-walk-the-yard).
Shape the ribs, bend planks between frames and step up to four masts.
[Paint the sails and flag](native/README.md#paint-sails-and-flags), then
try the design at sea. Watch for leaking seams and capsize warnings.
Press **H** to walk the moving deck. Stay on the starting course at half sail and press **E** when
the south quay comes into reach. Walk up the steps to visit the market,
shipwright and tavern.
See the [controls and capture options](native/README.md#controls) for more.

## Project guide

- [Native game](native/) contains the current prototype. The [earlier browser experiment](spikes/threejs-sea-trial/) uses React and Three.js.
- [Concept](concept.md), [Sail](sail-mode.md) and [Build](build-mode.md) describe the planned Steam game. [Ship transfer](interop.md) covers the proposed save format and Workshop validation.
- [Vertical slice](vertical-slice.md), [initial native build plan](native-bootstrap-plan.md) and [visual checks](gauntlet/README.md) describe the prototype milestones and review process.
- [Technology choices](tech-stack.md), [water and buoyancy](water-tech.md) and [multiplayer](multiplayer-infra.md) cover system design.
- [Next steps](next-steps.md), [decisions](decisions.md), [risks](risks.md) and [open questions](holes.md) track the work.
- [Naval gameplay](references/black-flag.md) and [shipbuilding history](references/shipbuilding-history.md) provide design references.

The project is public domain under [The Unlicense](LICENSE). Third-party
dependencies retain their own licenses.
