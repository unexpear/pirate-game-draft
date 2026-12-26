# Build mode (shipbuilding sim)

## Vision

A simulator-grade shipbuilding game where players construct real, functional vessels. Board-bending, structural integrity, hydrodynamics. "Sim but eased" — the boring/repetitive engineering work is automated or abstracted, but the meaningful design decisions remain in the player's hands.

## Core gameplay loop

1. Lay out hull form (keel, ribs, spine)
2. Plank the hull (board-bending, fastening)
3. Add internal structure (decks, bulkheads, framing)
4. Add rigging (masts, spars, sails)
5. Add functional systems (cannons, helm, rudder, capstan, etc.)
6. Test — float trial, sail trial, stress test
7. Iterate
8. Share / export

## Building systems

### Board-bending
- Procedural plank meshes that flex along curves
- Material constraints (different woods bend differently before splintering)
- Steaming/clamping workflow or its eased equivalent
- Real-time collision and buoyancy updates as the hull mesh changes

### Modular placement
- Free placement of pieces (planks, beams, decks, masts) with snapping where helpful
- No strict voxel grid — pieces fit where they geometrically make sense
- Fasteners and joinery as gameplay elements or as abstraction

### Materials & physics
- Wood species with different properties (oak vs. pine vs. teak — weight, strength, rot resistance)
- Iron, brass, canvas, cordage
- Optional: aging, weathering, repair states

### Validation / sea trials
- Float test — does it float, what's the waterline, what's the heel angle?
- Sail test — does it sail upwind, how does it handle?
- Stress test — what loads can it take before failure?
- Failure modes — visible structural failure, not just "you lose"

Sea trials piggyback on the shared [water-tech.md](water-tech.md) pipeline.

## "Sim but eased"

Open list — needs deeper discussion.

**Candidates for abstraction:**
- Bulk fastener placement (don't make players place every nail)
- Auto-rigging given mast and sail positions
- Templates / starter hulls to bend from rather than fully blank canvas
- Symmetry tools (mirror across keel)
- Numeric input for repetitive geometry

**Candidates to keep demanding:**
- Hull form decisions (this is the core design satisfaction)
- Structural decisions (where the ribs go, plank layout)
- Mast positioning and rigging design
- Material selection

## Multiplayer & sharing

- Collaborative building (multiple players on one ship project) — over P2P session
- Steam Workshop publish from Build mode; subscribers see the ship in their Sail and Build modes. See [interop.md](interop.md) for validation rules.
- Possibly competitive challenges (best handling, fastest hull, etc.)
- Sea trial spectating

Shared networking concerns in [multiplayer-infra.md](multiplayer-infra.md).

## Implementation direction (native prototype)

The native yard builds paired frames with independently bent port and
starboard planks and one to four centreline masts.
Press **Y** at sea or visit the shipwright ashore.
See the [yard controls](native/README.md#build-and-walk-the-yard).

### Drawing and building

Three paired widths and a midship section give a starting shape for an
8–24 m keel. Editing a rib turns that outline into a series of stations.
The posts stay fixed. Each of the 3–18 intervening frames has its own
position, half-breadth and bilge fullness. Slopes match across each joint
even when adjacent bays have different lengths. A fairing tool fits one
rib to the curve of its neighbours. The ribs, planks, deck, cross-section
and displacement calculations use the same drawing.

A step can sit on a frame or between frames. The yard reserves space at
the wheel and between steps. Each mast has its own height and yard width.
The rigging follows the spars, the forward mast carries the jib and the
capstan moves to clear the steps. The plan file stores positions as
fractions of keel length and spar dimensions in metres. The keel slider
stops before shortening would make the frames or masts overlap.

Lay the keel and posts, then choose an open frame or a bay within one course
of planks. Four courses run up each side. English assembly raises frames
first. Roman and Viking assembly close the shell first. They share plank
geometry. The deck, spars, fittings and rigging follow. Helpers can mirror
a plank, finish the current step or complete the whole plan. Assembly and
drawing have separate undo histories.

Each plank spans one bay. Its ends stay on the frames. The midpoint
can bow up to 20 cm inward or outward, with up to 10 cm of opposite
movement on the top and bottom edges for twist. Optional mirroring,
centimetre snapping, seam matching and a fair curve through the ribs
help fit each board. The player can still launch with mismatched seams.

The shipwright's [editor drafts](native/README.md#save-and-resume-a-draft)
keep the blueprint, assembly progress, active tool, cloth and layer selections
and whether the sails and flag are down. **Save** (**Ctrl+S**) uses one of
three manual slots. **Drafts** offers two versions per slot and three
autosaves. Drafts keep up to 64 designer and painter undo and redo steps,
the selected transform, painting tools, settings and copied pixels.
Each cloth remembers its zoom, pan and viewing angle. Each layer remembers
its selection, floating pixels and clone source across switches, renames
and reordering. Undoing a layer deletion or mast removal restores these
details, even after reloading a draft that contains the removal step.
Changing just the view, tool or selection triggers autosave.
Voyage progress and damage stay outside the draft.

The [cloth painter](native/README.md#paint-sails-and-flags) maps the pointer
to the same triangles and texture coordinates used to draw the fabric.
Laying the cloth flat changes its shape while keeping those coordinates.
In close-up, scroll to zoom around the pointer, middle-drag to pan on
either hung or flat cloth, and press **F** to fit the cloth again.
Select a rectangle, ellipse, freehand loop or matching color to work on
part of a layer. The outline follows the cloth when you rehang it. Use
it to limit brush strokes, fills, gradients, shapes, lettering, retouching
and color adjustments. **Ctrl+D** removes the outline.

Each square sail, the jib and the flag hold up to 12 layers and 12 groups.
Ctrl-click or Shift-click to select several rows. **Group** saves them
as a set with a shared transform. Double-click the group name to rename
it and use the triangle to collapse it. Drag a row to reorder it, drop
it on a group name to join, or drag it out to make it independent.
Drag one header onto another to nest groups. Use the targets below
the list to move a subgroup up one level or out to the top level.
Select any parent to move, rotate, resize or copy its entire hierarchy.
Its eye and padlock hide or protect every level while preserving
each member's settings. **Alt-click**
edits a single member. An individual lock keeps a layer fixed while its
companions move.
A sail keeps its art when its mast moves past another. **Copy to all**
copies the entire design to other sails with no locked layers and leaves
the flag alone. Copying and pasting between any two pieces of cloth keeps
each layer and its group editable. **Transform layer** projects handles onto the fabric
for moving, rotating and resizing that layer while hung or laid flat.
When moving, **Snap** aligns the artwork with the cloth or other visible
layers. Mint guides mark the cloth and pink guides mark other layers.
Hold **Alt** to move freely. **Snap** and **Guides** work independently.
During a transform, **Show past edges** reveals faded artwork beyond the
hem. Each layer's eye toggles visibility without ending the transform.
The hem hides the extra paint when editing ends. Saved plans keep the
original artwork and its placement. **Bring back** reveals an entire
layer moved out of view.

Choose **Save group** and **Save to library** to reuse artwork on any
ship. The **Design library** also shares `.saildesign` files. Layers,
nested groups and artwork beyond the hem remain editable.

### What the sea trial measures

The model integrates submerged sections to find the waterline that displaces
the weight of the ship, crew, guns, cargo and floodwater. Starter hulls use
32 slices. Hand-drawn plans sample every bay at least four times, weighting
each slice by its length. Volume up to the deck sets the buoyancy reserve.
Draft affects grounding in the harbour.

Initial transverse stability uses the height of the centre of buoyancy,
the waterplane’s second moment of area and the height of the centre of mass.
Low cargo and deck guns of equal mass produce the same draft and different
stability. **Widen to steady** searches for the next grid width that gives
at least 0.10 m of positive GM and enough displacement for the load.
Longitudinal trim depends on the offset between buoyancy and weight.

The rig estimate weights each square sail by area, damage and shelter from
nearby sails. The distance between sail effort and underwater resistance
determines the tendency to head up or bear away. The resulting steering
pull reverses across tacks. **Balance rig** compares possible shifts of the
whole rig. Tall rigs raise the centre of gravity and the lever arm of wind
pressure. Excess heel costs speed. The jib is visual and the square sails
share a trim angle. Travel retains its speed assist.

The stress estimate compares the square of each unsupported plank span
and changes in plank angle at the sheer and lower seam. The most stressed
bay is marked on the plan. Long gaps or abrupt bends add drag. Sustained
load at full or travel sail can open a lower seam and admit water. Reefing
to half sail lets accumulated strain fall. Repairs close damage from strain.
Changing the framing addresses its cause.

Uneven planking moves buoyancy away from the centreline. Mismatched edges
can also leave a permanent opening. The prototype allows 6 cm for overlap
and caulking, then samples the remaining open area along each immersed
joint. Water enters under pressure even when the sails are furled.

Roll carries momentum from one frame to the next. Wind on the rig,
turning, waves and an off-centre load compete with the righting moment
estimated from GM and hull flare. Once a rail dips under water the ship
starts taking water over the side. Water lowers freeboard and reduces
stability. The crew pumps when the deck and seams are clear. A 90° roll
capsizes the vessel. Exhausting the buoyancy reserve starts a descent.
These are game approximations. Individual fasteners and elastic timber
deformation remain outside the model.

## Open questions

- How much more realistic should capsize, wave loads and flooding become?
- Should planks span several bays and end between frames?
- Should the captain be able to climb the rigging?
- Should line tension affect sail handling and allow a halyard to part?
- Mod support · tutorial/onboarding (steep curve) · collaborative-building UX in P2P.

Consolidated in [holes.md](holes.md).
