# Sea Trial

The native C++ prototype uses SDL3 for windows and input, bgfx for rendering
and Dear ImGui for the controls. It starts at sea in a test sloop near Cayo
Perdido. The harbour's buoy ring marks the truce zone.

## Build and run

Run the commands from the **repository root**. Use CMake 3.20 or newer and a
C++20 compiler. Fetch the pinned graphics dependencies before the first build.

```sh
git submodule update --init --recursive
```

### Linux

The game uses Vulkan on Wayland or X11. This example uses Ninja and the
development libraries for X11, OpenGL and Wayland EGL. The first build
also compiles bgfx's shader compiler.

```sh
cmake -S native -B native/build-linux -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build native/build-linux --parallel 4
./native/build-linux/sea_trial
```

On Bazzite with the Freedesktop SDK 25.08 installed, you can run the Linux
commands above in an SDK shell. Start it from the repository root after
fetching the submodules.

```sh
flatpak run --command=bash --filesystem="$PWD" --cwd="$PWD" \
  --socket=wayland --socket=x11 --device=dri org.freedesktop.Sdk//25.08
```

### Windows

Use a Visual Studio 2022 developer shell with the C++ tools and Windows SDK.
The game uses Direct3D 11.

```powershell
cmake -S native -B native/build-msvc -G "Visual Studio 17 2022" -A x64
cmake --build native/build-msvc --config Release --parallel 4
.\native\build-msvc\Release\sea_trial.exe
```

## Controls

| Input | At the helm |
| --- | --- |
| W / S | Raise or lower sail one step. Hold W at full sail for assisted travel speed. Furl to coast to a stop. |
| A / D | Turn the wheel. Half sail gives a tighter turn. |
| H | Leave the wheel or take it again. The boat keeps sailing while you walk. |
| E | Go ashore near the south quay. |
| Y | Open the shipyard directly and freeze the encounter. |
| Space | Fire the broadside facing the patrol. The HUD suggests a turn to bring it onto the beam. |
| Hold right mouse, then left click | Look over the bow for chain shot, over a side for its guns, or astern for a floating powder keg. Space also fires the selected weapon while aiming. |
| Shift | Brace against incoming fire for 0.75 seconds. Bracing has a three-second cooldown and prevents firing. |
| Hold Q | Track the patrol while steering independently. |
| Right drag / wheel / F | Orbit, zoom or reset the view. |
| B | Board a surrendered ship when close alongside at low speed. |
| P | Pause or resume sailing and combat. |
| C / V | Add or remove 200 kg of test cargo. |
| X / Z / R | Damage a timber, repair the ship or reset this design and the voyage. |
| Tab | Toggle the ship log or the yard panel. |
| Esc | Quit. |

### Read the water

Pale turquoise marks the submerged shelf around Cayo Perdido. White foam
follows the water's edge as each swell runs up the beach. Check your draft
before crossing the shallows. A loaded ship can ground farther from shore.

Both ships leave a wake that follows their course through a turn. Its
strength depends on speed and the hull's length and beam at the waterline.
Furl the sails with **S** and watch the foam spread and fade behind you
over the next eight seconds.

### Visit Cayo Perdido

From the starting position, keep the initial half sail and course until **E Go
ashore** appears. The south berth is marked in turquoise on the dial. Approach
inside the buoy line within 22 m of the berth at less than 3.5 m/s. Press **E**
to moor and step onto the pier. Sea encounters pause during a visit.

Walk with **W/S**, turn with **A/D** and hold **Shift** to run. Use **1–4** to
choose the dock, market, shipwright or Salt Kraken tavern. **Tab** cycles
destinations. The arrow follows a walkable route around obstacles. Press **E**
near a local to interact.

- Sell captured crates at the market for 15 crowns each and take provisions to the tavern for 20 crowns.
- Collect rewards and take a 60-crown patrol bounty at the Salt Kraken. Sink or capture a patrol and return to collect.
- Visit the shipwright to change your ship. Launching here returns you to the yard entrance.
- Talk to the dockhand to take the wheel again. The ship faces out to sea with the sails furled.

**H** while sailing puts the captain on the moving deck. Use **Z/C** to
sidestep the wheel, **W/S** to walk and **A/D** to turn. Press **H** to
return to the helm. The ship can still run aground or take fire.

### Fight a patrol

The dial points up along your bow. A red triangle marks the patrol and a
turquoise circle marks the berth. The blue and gold arrows show true and
apparent wind. Hull and foe meters show remaining buoyancy as a share of
each ship’s undamaged, unloaded reserve. Cargo uses up some of that reserve.

The first patrol holds fire on the initial approach. Fire, enter the harbour
or sail farther offshore to end that courtesy. Inside the buoy line a truce
clears incoming shots and kegs. Outside, follow the turn cue and fire when
**Port** or **Starboard** lights up. Chain shot slows a pursuer by damaging
the rig. A keg arms after half a second and lasts eight seconds.

A surrendered ship stays afloat for 18 seconds. Move within 12 m at less than
4.5 m/s (about 8.7 kn) and press **B**. Stay close and slow for 1.5 seconds to
take the prize. Capturing earns three times the crates of sinking a patrol.

### Build and walk the yard

Press **Y** at sea or visit the shipwright ashore. Right-drag to orbit, use
the wheel to zoom and **F** to reset. **Tab** hides the panels. **G** toggles
guides. The grid shows metres from the stern. Choose **10 cm**, **25 cm**,
**50 cm** or **Free**. **Undo** and **Redo** treat each drag as one edit.

- **Hull** sets keel length, beam, depth, timber, guns and construction method.
  Start with three paired handles and a midship section. Once you edit a rib,
  resizing the hull scales all stations together. **Use starter curves**
  discards individual frame edits and keeps the rig. **Try 16 m / 3 masts**
  loads an editable example and keeps your timber, guns and cargo.
- **Ribs** lets you place 3–18 paired frames between two fixed posts. Click
  **+ Rib**, then click the plan. Drag a centre square along the keel and
  either end across it to change width. Pull the lower handles on the
  cross-section to shape the bilge, or use the slider. The blue area shows
  the loaded waterline. **Frames only** exposes the skeleton. **Fair rib**
  smooths one frame. **Space evenly** moves all frames and keeps their shapes.
- **Planks** shows four rows on each side. Click the bay between two frames.
  **Bend** moves the middle in or out while the ends stay on the ribs.
  **Twist** moves the two edges in opposite directions. On wide screens,
  drag either edge in the drawing on the right. Snap to **1 cm**, **2 cm**,
  **5 cm** or **Free**. Use **Isolate** to see a single board and uncheck
  **Mirror** to work on one side. Watch the gap and fitting strain.
  **Fit to ribs** restores the selected curve. **Match seams** fits its edges
  to the neighbours within bending limits. **Fair all** clears every bend.
- **Masts** lets you place 1–4 masts along the centreline. Choose **+ Mast**
  and click the teal part of the plan. Drag a numbered step to move it.
  Turn off **Snap to ribs** to place it between frames. Set each mast’s height
  and sail width independently. On wide screens you can drag the mastheads.
  **Canvas** previews the sails. **Balance rig** shifts the whole group to
  reduce steering pull while keeping the sail sizes and mast spacing.
- Set **Cargo** to try the intended load. **Widen to steady** searches for
  a wider beam when stability is low. Negative GM means unstable upright.
  A risky design can still launch if the hull is closed, fittings fit and
  the loaded ship floats.

Select **Start construction** or use **Start planking** to fit the backbone
and any required frames first. Click a marked joint or press **Space**.
Choose any open frame, any bay in the current course, or any available mast
step. **Mirror planks**, **Finish step** and **Build all** speed up assembly.
**Backspace** reverses one action. You can bend an open plank just before
fitting it. Changing the framing or rig clears the stocks. Adjusting plank
curves and painting preserve assembly progress.

Select **Walk the yard** and press **Tab**. Use **W/S** to walk and **A/D**
to turn. Once the deck is laid, walk onto the gangplank or press **B** to
cross. **Launch ship** applies the build. **Cancel refit** keeps your old
ship and cargo.

#### Save and resume a draft

At the shipwright, **Save** (**Ctrl+S**) writes to the active manual slot
or the first empty one. If all three are full and none is active, choose
which slot to replace. **Drafts** shows the last two saves per slot and
the last three autosaves.

The yard autosaves when you pause editing for about 1.5 seconds or every
12 seconds while you keep editing. It saves pending changes when the window
loses focus, when you leave the yard or when you quit. If an autosave exists
when you first open the yard, choose **Resume autosave** to continue.
Opening the yard on its own leaves recovery copies untouched. A sudden
shutdown can lose edits since the last completed write. If a draft fails
its integrity check, the editor tries the preceding copy in that slot.
**Drafts** → **Show earlier copies** lets you choose one yourself.

Drafts restore the blueprint, assembly progress, tool tab, selected cloth
and layers, active transform and whether the sails and flag were taken down.
The painter saves the close-up zoom, pan and viewing angle separately
for every square sail, the jib and the flag. Each layer on that cloth
keeps its own pixel selection and clone source.
Changing the view, tools or selection triggers autosave even before you
make a mark. Voyage progress and damage stay outside the editor.

- The active tool returns with its brush tip, sizes, opacity, both colors,
  grid, mirror, fill, shape, gradient, bucket and retouch settings. Text
  keeps the wording, typeface and size. Snap, guides and the faded preview
  keep their settings too.
- The selection outline, holes and copied pixels return. A pasted or moved
  selection keeps its source pixels and the image underneath, so you can
  resize or move it again. Clone stamp remembers the original sample point
  on the active layer. A drag resumes with the mouse released.
- Open color wheels and adjustment previews reopen. You can still cancel
  a change or apply it. **Save plan** and exported designs contain the
  artwork alone.

The designer and painter share up to 64 undo and redo steps. A draft
keeps both sides of the current edit. **Ctrl+Z** goes back and **Ctrl+Y**
or **Ctrl+Shift+Z** goes forward. After an undo, a new edit replaces
the redo branch. Moving through history requests an immediate autosave.
Earlier drafts restore the history they contain and use default settings
for tools they did not record.

If you delete a layer, **Undo** brings back its artwork, selection, floating
pixels and clone source. Undoing a mast removal restores the whole sail
with its view and all its layers. Both work after reopening a manual save
or autosave while the removal is still in history. Repeating **Redo** and
**Undo** keeps any selection or sample changes you made before the second
removal. A new mast in the same spot starts with a fresh painting view.

The `drafts/` and `designs/` folders sit beside `shipyard.plan`.
The draft format allows 256 MiB per file and 512 MiB of decoded history
pixel buffers. If the history won't fit, autosave tries a shorter history
with the nearest steps and shows a warning. This leaves the live history
intact. Manual saves require the entire history.

**Save plan** stores one design as `shipyard.plan` in the SDL preferences
directory for `CayoPerdido/SeaTrial`. **Load plan** restores the ribs, plank
curves, masts, dimensions, timber, guns, method and all cloth layers.
Nested groups use ST10. Flat groups with names, folds, visibility or locks
use ST9. Default groups and individual locks use ST8. Other plans still
use ST7. These formats keep the source artwork and placement of every
transformed layer, even beyond the hems. ST6 plans keep all previously
saved layer pixels. Older files cannot recover paint cropped before the
upgrade. Each square sail starts with a copy of the shared design when
opening an ST4 or ST5 plan. ST4 artwork keeps its Pixel resolution.
ST1–ST3 plans load with fair planks and the original cloth.
Cargo, damage, build progress and voyage rewards stay out of the plan.

#### Paint sails and flags

Open **Y → Paint**, choose **Sails** or **Flag**, and draw directly on the
cloth. **Take down** lays it flat for detailed work. **Rehang** shows the
same drawing on the rig. In **Close up**, scroll over the detail you want
to magnify or use the **−** and **+** buttons for 50% to 1600% zoom.
Middle-drag to pan on hung or flat cloth. Right-drag to pan when flat
or orbit when hung. **Fit** or **F** resets only the current cloth's view.
**G** toggles the grid.
Turn off **Close up** to check the full ship.

Click a preview or use the sail menu to choose a square sail, numbered
from stern to bow, or the triangular jib. Switch back to any sail or the
flag to resume at the same spot. You can leave a pasted selection movable
on one layer while working on another, even on a different cloth. Brush
settings, colors and the clipboard stay shared.

Moving a mast carries its artwork and view with it. **Copy to all** replaces
the other sails with independent copies of every layer, including hidden
ones. It skips sails with a locked layer or group. The jib shows the
lower-left triangle of the design. The flag stays
separate. **Ctrl+Z** reverses the whole copy. Lettering reads backwards on
the reverse side of the cloth.

Each sail and the flag can hold up to 12 layers and 12 groups. Use **Layers & transform**
on narrow screens. Click **+ New** for a transparent layer above the
selected row or its group. The highest row paints over the others.

- Click a row to restore its pixel selection and clone point. Hover over
  another row to check what it remembers. Renaming and reordering keep
  both with the layer. **Ctrl+D** clears only the active layer's selection.
- Hiding, locking or selecting multiple layers suspends individual masks
  and clone points. Show, unlock and select a single row to resume editing.
  A crossed eye marks a hidden layer. Hidden layers and layers at 0%
  opacity cannot be painted.
- **Duplicate** copies a layer. New, duplicated and pasted layers start
  without a selection or sample. **Up** and **Down** change the order.
  **Merge** combines the selected layer with the visible one below it.
- Erase part of a layer or use **Clear** to reveal what is underneath.
  **Delete** removes the selected layer. One layer always remains.

**Select, group and lock layers**

- **Ctrl-click** or right-click a row to add or remove it. **Shift-click**
  selects a range. **All** selects every layer on this cloth. Gold marks
  the active row. Teal marks the rest of the selection.
- Choose **Group** (**Ctrl+G**). Double-click the group name or select its
  header and type in the **Group** field. Clear the field to restore the
  numbered name. Use the triangle to fold or expand the list. Folding
  leaves the artwork visible. The header shows the number of members.
- Drag a layer or group onto a group name to put it inside, even when
  folded. Drop on the insertion line to reorder. The hint names the
  destination. **Esc** cancels the drag.
- To move something out, drag it to the target below the list. Use
  **Up one level** to stay inside the next parent or **Top level** to
  leave all parents. Empty groups disappear when their last member leaves.
- **Ctrl-click** headers to select whole groups together. Use **Group**
  or **New parent** (**Ctrl+G**) to wrap the selection in another group.
  For example, group the birds and lettering separately, then select
  both headers and press **Ctrl+G** to make a single crest.
- Drag the group name to move its layers and subgroups in order.
  Unlock any locked members before reordering the group.
  Grouping separated rows preserves the paint order, so the same header
  can appear above each run. Drag the header to gather them together.
- Click the group **eye** to hide or show all its artwork. The group
  **padlock** protects every member and prevents drops into the group.
  Showing or unlocking the group restores each layer's own settings.
- Click a header to select everything inside it. Clicking a layer selects
  its nearest group. **Ungroup** (**Ctrl+Shift+G**) removes just the
  selected level and promotes its contents, keeping subgroups intact.
  Temporary selections last until you change them or reload the plan.
- **Alt-click** a member to paint or edit it on its own. Click the row
  normally to work with the whole group again.
- Click the **padlock** beside a layer to protect its paint, placement and
  settings. You can still hide or copy it. Locked layers stay fixed while
  unlocked members move, including hidden ones. Changing a lock during a
  transform sets a new starting position for the remaining members.
  Unlock all layers on a cloth before changing its medium.
- Select a parent or any subgroup. **Transform selection** (**Ctrl+T**) gives it one set of
  handles. Drag inside to move, pull a corner to scale proportionally, or
  drag the circle to rotate around the shared center. The layers keep their
  spacing and separate source images. This works before grouping, too.
- **Copy layers** (**Ctrl+C**) and **Paste layers** (**Ctrl+V**) transfer
  a selection between sails, the jib and the flag. The whole selection
  fits together on the new cloth. Copies retain stacking order, locks,
  opacity and visibility. A copied group keeps every subgroup, name, fold,
  eye and padlock inside it. Copying just a subgroup leaves its parents
  behind. Pasting requires space for all the layers and groups.

**Reuse and share a design**

1. Select a group header and choose **Save group**. Enter up to 32 printable
   ASCII characters with no leading or trailing spaces. Click **Save to library**.
2. Open **Design library** on any ship, preview the design, choose a sail,
   jib or flag and click **Place editable copy**. Each copy keeps its layers
   and nested groups. If it would exceed 12 layers or 12 groups, choose
   another cloth or confirm **Replace cloth artwork** on an unlocked cloth.
3. **Export file** shares an editable `.saildesign`. Use **Import design**
   or drop a file to preview it before placing or saving it. If the file
   picker is unavailable, enable **Use file path**, enter a full path and
   choose **Read file** or **Write new file**. Use a new filename when writing.

**Copy and place one layer**

1. Select a layer and click **Copy layer** (**Ctrl+Shift+C**). The copy
   keeps its transparency, name, visibility and opacity.
2. Switch to any sail or the flag. Select the row you want underneath your
   copy, then click **Paste layer** (**Ctrl+Shift+V**). The new layer is
   independent. Matching cloth shapes keep the original placement.
   For different shapes the painter fits the complete design to the new
   cloth, including the triangular part of the jib.
3. Visible artwork opens with handles directly on the cloth. To adjust
   an existing layer, choose **Transform layer** (**Ctrl+T**).
   Drag inside to move, a corner to resize or a side to stretch. **Shift**
   locks a move to one axis or temporarily toggles the corner ratio lock.
   Drag the round handle to rotate, holding **Shift** for 15° increments.
4. Move near the center or a hem to **Snap** into place. Mint guides
   follow the cloth, including the sloping edge of the jib. Pink guides
   mark the center or edges of another visible layer. You can match two
   edges or place them side by side. The labels above the cloth identify
   the target for each axis. Hide a layer to exclude it from snapping.
   Hold **Alt** for a free move, or uncheck **Snap** to keep it off.
   **Guides** switches the lines and labels on or off independently.
5. **Show past edges** lets you see and drag faded artwork beyond the hem.
   Adjust **Preview** to change how strongly it shows. The default is 50%
   of the layer's opacity. Use the eyes to compare layers during a transform.
   Hiding the selected layer also hides its handles. Show it to pick up
   where you left off.
6. **Center** moves the design to the middle. **Fit** scales the entire
   layer to fit. **Original** in the transform controls returns to the
   source size, angle and placement. **Reset** returns to the start of
   this edit. You can take down and rehang the cloth while editing.
7. Press **Enter** to finish or **Esc** to cancel the current transform.
   Each drag can be undone. The faded preview disappears when you finish
   and stays out of PNG exports.

The hem hides artwork beyond the edge. **Save plan** keeps the original
pixels, even if you move the whole design out of view. The layer thumbnail
still shows the artwork. Select it and use **Bring back** to reveal the
entire design or **Transform layer** to drag it back yourself. Each new
transform starts from the full source, so shrinking, turning and enlarging
a layer again preserves its original detail.

**Clear** erases the whole layer, including hidden ink. Replacing a layer
with a stencil, solid fill or PNG also replaces its source. **Merge** combines
the two layers at the current resolution, including paint past the hems.

With no pixel selection, **Ctrl+C** copies the layer. **Ctrl+V**
pastes the most recently copied layer or selection. The two dedicated
layer shortcuts work even with an active selection.

Choose a medium separately on each cloth. All layers on a cloth share
the same resolution.

| Medium | Appearance | Sails | Flag |
|---|---|---|---|
| Ink | Clean, smooth edges and solid color | 512 × 512 | 512 × 288 |
| Watercolor | Translucent washes with darker edges | 512 × 512 | 512 × 288 |
| Bristle | Dry strokes with visible fibres | 512 × 512 | 512 × 288 |
| Pixel | Crisp square marks on the original grid | 64 × 64 | 64 × 36 |

Click a design below the palette to cover the selected layer. Try changing
the medium before drawing to see the whole stencil in different finishes.
Once you draw, switching between Ink, Watercolor and Bristle changes the
next stroke and keeps the artwork intact. Pixel reduces the detail of a
custom drawing. **Undo** restores the full resolution.

- Use **Pencil** (**P**) for a single pixel, **Brush** (**B**) to choose
  a tip, size and opacity, or **Eraser** (**E**) to reveal lower layers.
  **[** and **]** adjust size. Right-click a swatch to store a second
  color. **X** swaps the two colors.
- Click the **hex code** beside the rainbow ring to open the color wheel.
  Pick a hue on the ring and a shade in the triangle. Drag the RGB sliders
  or Ctrl-click one to type a value from 0 to 255. You can also enter or
  paste a hex code such as `#13ACFC` or `#3CF`. **Copy** copies the full code.
- Choose **Eyedropper** (**I**) or hold **Alt** and click the cloth to sample dye.
  The hex value combines visible layers before lighting and shadows.
  The eyedropper returns to your drawing tool. Clone stamp uses Alt-click
  to set its source.
- **Mirror** repeats strokes across the centre. Hold **Shift** to snap
  lines to 45° steps or draw squares and circles. **Shapes** (**U**)
  adds rounded rectangles, triangles, polygons, stars and arrows. Choose
  3–12 sides or points. **Shift** locks proportions or snaps the arrow angle.
- **Gradient** (**D**) blends the two swatches along a line, out from
  a centre or on both sides of a line. Drag to set the start and end.
  **Fade to clear** lets the existing artwork show through at the far end.
- **Retouch** offers blur, smudge, sharpen and clone stamp. For **Clone
  stamp** (**S**), Alt-click the source on the active layer or choose
  **Set source** and click. Paint elsewhere to copy it. The gold marker
  follows the sampled point as you move.
- **Adjust** previews hue, saturation, brightness, contrast, grayscale
  and inversion. Check **Before** to compare, then **Apply** to commit
  one undoable edit. **Cancel** discards the preview.
- **Text** (**T**) previews up to ten uppercase letters, digits or symbols per
  stamp. Choose **Serif**, **Round** or **Italic** and set the height,
  or use the block alphabet in Pixel. Drag to position and release to stamp.
- **Select** a rectangle (**M**) or ellipse, draw a freehand loop with
  **Lasso** (**L**) or click a color with **Magic wand** (**W**).
  The wand and **Bucket** (**K**) match pixels on the active layer.
  Increase **Tolerance** for similar shades and opacity. Uncheck
  **Contiguous** to reach separate areas of the same color.
- Hold **Shift** to add to the selection or **Ctrl** to subtract. Mix
  shapes freely. For example, select an emblem with the wand, then
  Ctrl-drag an ellipse to leave its centre untouched.
- Choose a drawing tool while the outline is visible to edit only inside
  it. This works with lettering, gradients, retouching and adjustments too.
  **Fill** colors the entire selection. **Ctrl+Shift+I** inverts the
  selection. **Ctrl+D** or **Done** removes the outline.
- In **Select**, drag inside the outline to move the pixels. Resize with
  the width and height sliders, flip or rotate. **Transparent** skips bare
  cloth when moving or pasting. **Ctrl+A/C/X/V** select all, copy, cut and
  paste. The shape and holes travel between sails and flags. **Delete**
  removes the selected pixels. **Ctrl+Z/Y** undo and redo edits.
- Import a PNG or drop it on the window to replace the selected layer.
  The image scales to fit and keeps its transparency. **Export PNG** saves
  the visible layers over the cloth as a single image. The **…** menu uses
  `sail-1.png` through `sail-4.png`, `jib.png` or `flag.png` in the plans folder.

Use **Save plan** to keep the designs between sessions. **Apply paint**
returns to the current voyage with cargo and damage intact. If the hull,
rig or load also changed, choose **Return to build** and launch the refit.

The round tip is joined by eight adapted [MyPaint Brushes](https://github.com/mypaint/mypaint-brushes)
presets from the classic and deevad sets. The game's own rasterizer uses
their [CC0 settings](https://github.com/mypaint/mypaint-brushes/blob/08da4a48a4b63f2e0f3303942d7c21da8479ea9f/Licenses.dep5).
See [the brush definitions](src/brush_presets.hpp) for credits and parameters.

#### Read the sea trial

The speed estimate assumes full sail on a broad reach. Acceleration and
turning compare with the starting sloop. Wide sails close together lose
drive. A tall rig can make a tender hull heel enough to lose speed. Too much
canvas forward turns the bow away from the wind. Too much aft turns it into
the wind. Watch the helm indicator as you change tack.

A sharp bend or a long unsupported gap strains the planks. Look for the
orange mark in **Ribs**. Use **Fair marked rib** or **Reinforce gap** to
change just that area. At full or travel sail, persistent strain can open
a seam and let water in. At the helm, lower to half sail with **S** to
unload the hull and use **Z** to repair damage. A weak design can leak again.

An open seam below the waterline can flood the ship even with sails furled.
Press **Y** and correct the fit in **Planks**. **Z** repairs damage and
leaves the shape of the boards unchanged.

Watch the heel angle and water aboard. Wind, turns, waves and uneven
planking can roll the low rail under water. Reef early with **S**. Once
the rail is clear and the seams stop leaking, the crew pumps out water.
The ship capsizes at 90° of roll and sinks if it exhausts its buoyancy.
After a loss, **R** retries the design and **Y** lets you change it.

## Run the tests

The ship design, handling, voyage, patrol, street, town layout and harbour
navigation tests need only CMake and a C++20 toolchain. They work without submodules, a GPU or a display.

```sh
cmake -S native -B native/build-tests -DSEA_TRIAL_BUILD_APP=OFF
cmake --build native/build-tests --config Release
ctest --test-dir native/build-tests -C Release --output-on-failure
```

## Inspect the town and capture frames

Run `sea_trial --list-buildings` to print the numbered buildings, terrain
map and layout defects without opening a window. A nonzero exit code signals
a failed check. The test-only build provides the same audit through
`sea_trial_town_test` and also checks slipway supports and keel blocks.

Screenshots require a display and the full app. These Linux examples write
PNGs in the current directory and exit. On Windows, use the executable path
from the Windows build above.

```sh
./native/build-linux/sea_trial --shot sail.png --hud
./native/build-linux/sea_trial --shot wakes.png --pos 0 -19 --head 0.12 --shot-frames 432 --cam 25 18 -15 3 2 5
./native/build-linux/sea_trial --shot yard.png --scene build --head 2.15 --hud
./native/build-linux/sea_trial --shot planks.png --scene build --head 2.15 --pieces 47 --hud
./native/build-linux/sea_trial --shot pier.png --scene town --hud
./native/build-linux/sea_trial --shot captain.png --scene deck --hud
./native/build-linux/sea_trial --shot hall.png --isolate 28 --iview 0
```

- `--shot FILE.png` hides the HUD by default. Add `--hud` to include it.
- `--scene build` shows the plan. Add `--pieces N` to view construction or `--walk` to walk the yard.
- `--scene town` interprets `--pos` in island-local metres and `--head` as the captain’s direction.
- `--noshadow` disables cast shadows.
- `--pos X Z` and `--head RADIANS` set the initial sailing position and heading for a shot.
- `--cam EX EY EZ AX AY AZ` sets the eye and target in metres relative to the player ship in the sailing view.
- `--isolate ID --iview 0..5` frames one building on flat ground. Use the ID from `--list-buildings`.
- `--frames N` exits after a short test run. Use `--shot-frames N` to set the frame count for a capture.

To check the shadow switch with a display, run
`cmake --build native/build-linux --target check_shadows`. On Windows use
`cmake --build native/build-msvc --config Release --target check_shadows`.
The check saves four PNGs in the build directory and fails if toggling
shadows produces identical frames in either scene. Screenshot runs use
a fixed simulation step of 1/60 second for reproducible comparisons.
