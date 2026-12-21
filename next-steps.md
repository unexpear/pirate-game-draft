# Next steps

The Three.js browser spike at [spikes/threejs-sea-trial/](spikes/threejs-sea-trial/) proved the vertical-slice loop. **It is not the production path.** The final game target is an **engineless native C++ game using selected libraries** — see [tech-stack.md](tech-stack.md). The next build target is a custom C++ vertical slice.

## Immediate

**Milestone 0 is complete** ✅ — [native/](native/):

- [x] Native model self-tests pass — pure C++, verified on g++ (MSYS2 UCRT64) and MSVC 2022, and in CI
- [x] Builds from a clean checkout, exits cleanly, `ctest`-wired
- [x] SDL3 native window opens (release-3.4.10, static submodule)
- [x] bgfx clears the screen (Direct3D 11 auto-selected)
- [x] Dear ImGui debug panel renders (v1.92.8, self-contained bgfx renderer) — shows the 11 self-tests + Test Sloop stats, visually verified
- [x] Vendoring mechanic resolved: **pinned git submodules** under `extern/` (SDL, bgfx.cmake, imgui)

## Next (post-Milestone 0)

- [x] Ship rendering — the Test Sloop draws as 3D oriented boxes (one per hull piece) via bgfx debugdraw, orbit camera, colored by type/damage.
- [x] Buoyancy on the floating ship — `sea::computeFloatPose` derives heave + pitch + heel from the wave surface at the Tier-2 sample points, offset by float margin (heavier rides lower). The ship bobs and tilts on the real waves; live values in the panel. Covered by a self-test.
- [x] Shader pipeline — shaderc + `bgfx_compile_shaders` (D3D11 profile), app forces the D3D11 renderer. Reusable for all future shaders.
- [x] GPU water — solid lit ocean: a dense grid displaced in the vertex shader by the *same* wave sum as `sea::sampleWater` (params passed as uniforms, so it still matches buoyancy), with N·L shading, fresnel, and crest foam. Replaced the CPU wireframe.

## Next (post-water)

- [x] Ship on lit meshes — each hull piece is a lit box (per-face N·L + ambient) on the shader pipeline; debugdraw removed entirely (water + ship are both GPU now). `src/ship_mesh.*`, `shaders/{vs,fs}_mesh.sc`.
- [x] Interactive cargo/damage — the ship is live: a cargo slider + Damage/Repair/Reset buttons + keys (C/V/X/Z/R) feed straight into buoyancy. Overloading or breaking planks drops the float margin, the ship rides lower, then **founders and sinks beneath the waves** (progressive sink accumulation); lighten it or repair in time and it recovers. Panel shows live status (afloat / SINKING), cargo, damage, float margin.
- [x] **Helm.** W/S step through sail settings. A/D move the rudder progressively. Release to centre it. The chase camera follows turns and pulls back with speed.
- [x] **Wind.** The sail trims and reefs as wind and canvas change. The fastest point of sail is a broad reach.
- [x] **Sail settings.** Start at half sail, tap W for full, hold for assisted travel or use S to coast to a stop. The loaded hull changes the response. See the [controls](native/README.md#controls).
- [x] Naval gunnery — **Space fires a broadside** at a drifting target ship. Cannonballs (one per cannon, spread along the hull, lobbed from whichever side faces the target) arc under gravity and, on hitting the target's hull box, flood its planks — so the target progressively **founders and sinks**, reusing the existing buoyancy/damage/sink loop. Projectile/hit/damage logic lives in the pure-C++ model spine (`fireBroadside`/`stepProjectiles`/`resolveHits`/`pointInHull`) with **6 self-tests (18/18 total)**. Renders the target hull + tracer cannonballs at world-relative positions.
- [x] Two-sided naval battle — the target is now an **AI warship** (`aiCaptain` in the model spine): it crowds sail to close, turns to present a broadside, and **fires back**. Its cannonballs (red tracers) flood *your* hull, so you can be sunk too — a real duel with a **win/lose** outcome (VICTORY when the enemy founders, DEFEAT if you do). 6 more self-tests for the AI decision logic (**24/24 total**). Panel shows enemy status/damage, range, and incoming shots.
- [x] Boarding (the Black Flag crown jewel) — cripple the enemy until it floods to the waterline and **strikes her colours** (stops fighting, furls sail, coasts to a dead stop). Pull **alongside** (< 12 m) at low speed and press **B** to **board & capture** her before she founders — a distinct **VICTORY - captured** outcome vs. just sinking her. Melee-on-deck is abstracted to a short boarding beat for now (next: the real on-deck fight).
- [x] Real sailing feel & look — replaced the arcade wind model with true **points of sail** (`sailPower` polar in the model spine): a **no-go zone** near the wind where the sails luff and there's *no drive* (you must **tack** upwind), fastest on a **reach**, slower dead downwind. The hull now **heels to leeward** under sail pressure (most on a reach), sails **trim** from athwartships (running) to fore-and-aft (close-hauled) and **luff/shiver** in irons. Panel shows the point of sail + drive %, with an "in irons - bear away!" warning. 4 more self-tests (**28/28**); live-confirmed heel + trim + drive tracking (58% close-hauled → 75% running → 84% close reach).
- [x] Wind vane HUD + apparent wind — a masthead vane (top-right): bow-up compass with the **no-go zone** (red) and best-**reach** arcs (green), a **true** (blue) and **apparent** (amber) wind arrow, and two **telltales** that stream aft when the sail draws and flutter when it luffs, with an "IN IRONS - bear away" warning. Apparent wind (`apparentWind` in the model spine, self-tested — the true wind combined with the boat's own motion; it shifts forward and strengthens as you sail) drives the amber arrow. Custom-drawn with the ImGui draw list. 29/29 self-tests; live-confirmed.
- [x] **Shipwright.** Draw the hull on a metre grid. Shape three paired widths and the underwater section. Change timber, guns and cargo and save a local plan. The stability helper can widen a tender hull on request.
- [x] Backbone pieces — the ship model now generates the real **backbone the player makes**: `keel`, `stem` (bow post, raked forward), `sternpost` (stern post), and the `rib`s. `buildOrder` lays the whole backbone first (keel → stem → sternpost) before any framing/planking, in every tradition; the posts render as tall raked timbers at bow and stern (distinct backbone color). 2 self-tests; live-confirmed in Build mode.
- [x] **Rig, spars, fittings and lines** follow the deck. The planking step includes fastenings. The guide highlights the next actual piece in each tradition.
- [x] **Shipyard berth.** A stand supports the keel on blocks and braces the sides. The orbit camera stays still while placing a timber.
- [x] **Sea trials.** The same hull sections drive the planking and the loaded waterline. Draft, stability, reserve to deck, speed, acceleration and turning update as the plan changes. See [Build mode](build-mode.md#what-the-sea-trial-measures).
- [x] **Placement.** Click an open frame station or plank bay in the current course. Mirror port and starboard placements, undo a complete action or let the yard finish a step.
- [x] **Ribs and masts.** Position and shape individual paired frames, step up to four masts and size each sail. Trial the resulting trim, helm, stability and seam strain.
- [x] **Planking.** Bend and twist each board between frames. Fit the two sides independently or mirror them. Inspect seam gaps, strain and the resulting list.
- [x] **Capsize and flooding.** Trial the loaded hull under sail. Reef before a low rail ships water or return to the yard to fix an open seam.
- [x] **Cloth painting.** Paint square sails and the flag directly on the rig or laid flat. Save both drawings with the plan and exchange individual PNGs.
- [ ] Give clinker and carvel planking distinct joints.
- [x] **Captain.** Walk the yard, sail with a visible helmsman and explore town on foot. Three local outfits distinguish the market, tavern and shipwright.
- [x] **Climb aboard in the yard.** The ramp appears with the deck. Walk onto either end or press B to cross from the landing. The deck, fittings, crane and dock constrain movement.
- [x] **Running rigging + pulleys & ropes** — the ship gains a **halyard + sheets** and four **blocks (pulleys)** on top of the standing rigging; the yard's crane **hoists a spar** (rope→block→timber). `tackleAdvantage(parts)` in the spine for future hoist mechanics.
- [x] **Moving deck.** H hands off the helm and returns to it. Footing follows the ship as it steers, pitches and heels.
- [x] **Shore leave.** Dock at the southern quay, sell crates at the market, deliver provisions and collect a bounty at the tavern. Follow walking directions to the shipwright and back to the dock.
- [x] Profile drives heel & acceleration — the baked `HullProfile` now also sets **heel** (tender hull leans hard, stiff hull barely) and **acceleration** (heavy hull gathers way slowly), not just speed/turn; the Sail panel shows the hull's speed/turn/stability while you sail.
- [x] **Patrols.** Each class uses its own displacement, armament and handling. The first patrol holds fire on approach.
- [x] **Directional weapons.** Aim over the bow for chain shot, abeam for a broadside or astern for a powder keg. Rig damage reduces drive and hull breaches admit water.
- [ ] **Pulleys & ropes** — block-and-tackle for the yard cranes (hoisting timbers/masts) and the ship's rigging; rope as a constraint/catenary, pulley as a hoist ratio. Big.
- [x] **Island + port + large shipyard, with harbour mechanics** — a large island (beach / grass / hill / rocky peak) with a working **port** (three piers, stone quay, warehouses, harbourmaster tower, lighthouse, crates, a moored boat) and a **large shipyard** (great ship hall, three slipways, gantry cranes, scaffolding, timber stacks, and a **half-built hull on the stocks**) sits at a fixed spot you sail to (the ocean grid was widened so it reads from a distance). **Collision** (`keepOutsideCircle` in the model spine, self-tested) runs the hull aground at the shore instead of sailing through the island; the grounding penalty is edge-triggered so you're not glued to the beach. A combat-free **safe zone** (harbour truce, marked by a ring of red buoys) disables gunnery while you're inside, and the **enemy is walled out** of the zone so it blockades the mouth rather than sailing through the island. Hardened by an adversarial multi-agent review (7 findings): fixed the enemy-through-island, the per-frame grounding crush, and the truce asymmetry. 36/36 self-tests; live-confirmed. First real **world content** — the anchor for a proper Build → Sail loop (build at the shipyard, sail out).
- [x] **Water is affected by land** — the flat ocean plane no longer renders through/over the island. The water shader (`fs_water.sc`) takes a `u_landCut` (world centre + radius) and **discards** sea fragments inside the land footprint, with a foam ring at the shore. Wired through `water_gpu::render` → `ship_view::render` (sail: island at world (0,120), cut radius 40 — kept inside the min coastline so no dry moat) and the build berth (cut around the dock). Live-confirmed: water laps the shore, nothing floats on a flat sheet.
- [x] **Real island (procedural terrain)** — replaced the stacked land boxes with a baked heightfield (`src/island_gpu.*`, `shaders/{vs,fs}_terrain.sc`): an **irregular coastline** (angular noise), a **beach** rising from the waterline to a grassy interior with **rocky heights**, coloured per-vertex (sand/grass/rock by height & slope) and lit like the rest of the scene. It rises above the waves (occluding the sea) and dips below at the edges (a submerged shelf). Port/shipyard structures are **seated on the terrain** (lifted by ground height at their footprint). Live-confirmed — reads as an island, not a pile of boxes.
- [x] **Fitting textures on ships & buildings** — the mesh shader (`fs_mesh.sc`) gained a procedural `u_mat` surface: **timber plank courses** (hulls, piers, warehouses, decks) with lengthwise grain, and **staggered stone masonry** (quay, harbourmaster tower, lighthouse). World-position based so courses stay put as the ship turns; sail/rope/character/markers stay flat. Live-confirmed.
- [x] **Shifting-level zone map (enemy difficulty)** — the open sea is banded into **danger levels** by distance from the harbour: a level-0 truce ring, then bands of rising level outward, with a **minor overlap** at each frontier so a heavier ship from the next band can prowl a little way into the calmer territory (`sea::ZoneMap` / `zoneLevel` / `spawnLevel` / `enemyConfigForLevel` in the model spine, **11 self-tests, 62/62 total**). The enemy is now **drawn from the player's zone** — a light Sloop near port up to a Flagship in the deep — and **respawns endlessly** (a fresh, zone-scaled ship sails in ~4 s after each kill/capture; peace holds inside the truce). HUD shows the current zone level + patrol class and the enemy's class/level. Live-confirmed (level 1 waters, Sloop patrol).
- [x] **Gauntlet-loop visual pass** — applied the [gauntlet-loop](../gauntlet-loop/README.md) method to the game's look (fresh **blind critics** grade a clean `--shot` frame against a pass/fail answer key; biggest gap drives the fix — the builder never grades its own work). Built the enabler: `sea_trial --shot <path>` renders a headless clean PNG (`src/screenshot.*`, bgfx callback + bimg) with `--scene/--pos/--head/--shot-frames` — reusable scripted-visual verification. Five critic panels drove, objectively: **water 0→3/3 pass** (6-train **Gerstner** sea, crest foam), **ship** box-raft→boat (tapered stem + sheer hull, billowed canvas sail filling the mast, pitch/heel clamp), **island** flat-pad→**a real hill with a rock crown + wide beach**, **composition** engine-test→**coherent daylight** (day-blue sky, aerial-perspective fog on land, contact shadows), **build** near-black→lit planked dry-dock with a visible cradle. New modules `sky_gpu` (gradient sky) + terrain/mesh fog. 62/62 self-tests throughout. See [gauntlet/rounds.md](gauntlet/rounds.md).
- [x] **Cast shadows** use a depth pass and filtering. The town draws in a single batch per pass. The optional graphics test checks the shadow switch in Sail and Build.
- [x] **Waterline foam, bow wave and wake** respond to hull dimensions and speed. A depth map controls surf and shallows.
- [x] **Brace** with Shift to block a volley for 0.75 seconds. Another brace is available after three seconds.
- [x] **Mouse camera controls** include orbit, zoom and reset. Hold Q to keep a patrol in view while steering.
- [ ] The full Build → Sail loop per [vertical-slice.md](vertical-slice.md); Jolt + Steamworks after.

## Done

- [x] Slice scope defined ([vertical-slice.md](vertical-slice.md))
- [x] Web spike (React + Three.js) with Gerstner waves, Tier 2 sampling, ship JSON, validation, cargo/damage/sinking ([spikes/threejs-sea-trial/](spikes/threejs-sea-trial/))
- [x] 11/11 self-tests passing in the web spike — model-spine regression gate
- [x] Engine direction locked: engineless C++ stack ([tech-stack.md](tech-stack.md))
- [x] Version control (this repo)

## Later

- Open-world content (islands, quests, etc. — explicitly held back per slice §25)
- Real Steam Workshop integration (web spike used local `/user_ships/` as stand-in)
- Multiplayer beyond the slice's optional Phase 8 mini-test
