<h1 align="center"><img src="appdata/splash.png" alt="DaedalCAD, a free TinkerCAD alternative" width="600"></h1>

<p align="center"><b>A free, open-source TinkerCAD alternative for 3D printing, right on your desktop.</b></p>

<p align="center"><a href="https://daedalcad.com"><img src="https://img.shields.io/badge/Website-daedalcad.com-e87400" alt="The DaedalCAD website, daedalcad.com"></a> <a href="https://discord.gg/Z8mMTZK6B6"><img src="https://img.shields.io/badge/Discord-Join%20the%20server-5865F2?logo=discord&amp;logoColor=white" alt="Join the DaedalCAD Discord server"></a></p>

DaedalCAD is a desktop 3D modeller for 3D printing, in the same spirit as TinkerCAD. Stack simple shapes, cut holes with other shapes, round off the edges, and send the result to your slicer. It runs as a native Windows program: no browser, no account, and no internet needed to design. Everything is in millimetres, with Z up.

The name comes from Daedalus, the legendary craftsman, and the word “daedal”: skilfully and intricately made. Up to version 0.9 it was called ShapeSynth.

## Modelling

Start from a shape and drag it onto the workplane, or just click it:

> cube · rounded box · sphere · dome · cylinder · cone · tube · capsule · torus · diamond (pointed or cut gem) · heart · hex prism · pyramid · wedge · roof · star (pointed or flat, any number of points) · text

Then shape it into what you need:

- **Holes:** any shape can be a hole. It cuts the solids in its own group (the bed counts as a group too). Give it some clearance, from your printer setting or per hole, and the matching part fits.
- **Move, rotate and scale** with the gizmo, or type exact numbers.
- **Workplanes:** put one on any face, even a slanted one, and new parts stand upright on it. **Lay flat** turns a clicked face onto the plate.
- **Line things up:** mirror, align (pick parts, then click a dot), measure, and drop onto the bed or onto another part.
- **Repeat** makes stepped copies, with a move, spin and scale each time.
- **Group, merge and combine:** group and ungroup, with full undo and redo. **Merge** makes a group one solid part (Unmerge brings it back), **Hull** shrink-wraps parts into one smooth solid or a chain, and **Intersect** keeps only what parts have in common.
- **Assembly:** switch the list on the left from Model Tree to Assembly to see the design as parts (a box, its lid, a pin). Work in one part while the others turn see-through and locked; new shapes go into it, and you can still line up with and stand things on the rest.
- **Split** cuts a part in two with a plane, optionally with pin holes, pegs or a sliding dovetail to put it back together.
- **Threads:** any cylinder can be an ISO metric thread from M2 to M36, as a threaded rod or a threaded hole.
- **Text** in any font on your computer, straight or running along a curve.
- **See inside** with the section view along X, Y or Z. Overhangs that are too steep for printing show striped red.

## Shape tools

- **Fillets:** round outside corners, round the edges of a face you click (pocket rims, tube ends), or let **Detected edge filleting** (beta) find the sharp edges on anything, even merged groups, STLs and text, and round or chamfer the ones you pick.
- **Hollow** turns a part into a shell with even walls.
- **Lattice** turns it into a Voronoi skin, gyroid, honeycomb, Voronoi lattice, sponge, sponge walls or bubbles: open, or inside a solid skin. It builds in the background on every core, and smooths the result onto the true surface so slicers accept it.
- **Texture** adds knurling, ribs, hexagons, dots, wood grain, leather, carbon weave or your own picture as real geometry, raised or cut in, while the bottom stays flat.
- **Wrap** puts text or a logo onto a curved surface.
- **Bend, twist and taper:** bend a part into an arc or close it into a ring, wring it, or make one end narrower. **Bend face** and **Extrude face** work on a single face.
- **Articulate** cuts a part into segments with print-in-place joints: print a flexi dragon or snake flat.
- **Mold** makes a two-piece casting mould of a part, with a pour hole, air vents and keys.
- **Smooth join** makes the parts of a group blend into each other like clay.
- **Restyle** rebuilds something low-poly or from voxel cubes, and **Simplify** slims down heavy sculpts and STLs.

## Sculpting

Want something organic? The Sculpt window lets you push and pull a surface with brushes, much like Blender's Sculpt Mode. Start from a ball, cube, cylinder, slab or capsule, or sculpt a part you already have.

- Brushes: Draw, Clay, Layer, Inflate, Blob, Crease, Smooth, Flatten, Fill, Scrape, Grab, Snake hook, Pinch, Nudge, Rotate, Mask and Stamp.
- Ctrl reverses a brush, Shift smooths, and mirror or radial symmetry do both sides at once.
- The surface always stays a closed, printable solid: strokes that would push it through itself are held back.
- Remesh evens out the triangles at the detail you want.

Put the result in place of the selected part or next to it, double-click it later to keep sculpting, or save it to your library.

## Libraries

- **Parts:** your own parts and imported STLs, searchable by name or by tags you give them.
- **Sculpts** you saved from the Sculpt window.
- **2D shapes:** outlines with nodes, rectangles, circles, polygons, stars, rings, arcs, hearts, arrows, swirls and text, with holes and layers, which extrude into solids. Turn, flip, join, cut out, line up, round corners, repeat in rows, grids and circles, draw mirrored, keep measurements as guides, import any SVG, draw over a picture under the grid, or trace a picture straight into outlines. Placed shapes keep their own copy, and you can update them when the library version changes.
- **Generators:** parametric parts that keep their settings, and use your printer clearance where parts fit together. Boxes with lids (snap and seal options), Gridfinity bins and baseplates, screw-top jars, electronics enclosures, battery holders, watertight O-ring grooves, gears (spur, helical, herringbone, and ring gears with the teeth inside or on both sides), rack and pinion, hinges, ball joints, pulleys, bearing housings, shaft couplers, springs, latches, living hinges, cable chains, tube connectors, servo holders, bit and tool holders, drawer dividers, cable clips, dice, lithophanes, hose adapters, pattern panels and tubes, swirls, and fit test pieces.
- **Standard parts:** ISO and DIN fasteners at real sizes from M2 to M24: screws with various heads, nuts, washers, dowel pins, threaded rod and heat-set inserts, with plain (fast) or modelled threads. Each comes with its matching hole (clearance, counterbore, countersink, tapped or nut trap), and **Add matching hole** puts it in the right spot for you.

## Export and more

- **STL** for one merged mesh. **OBJ** and **3MF** keep every part as its own named, coloured object, and groups can keep their part colours for multi-colour prints. **DXF** puts each part on its own layer.
- **STEP** for other CAD programs, with true curved surfaces for shapes, fillets, text, 2D shapes, threads and bends.
- **Import** STL, 3MF and OBJ files from the File menu. Every object in a 3MF or OBJ becomes its own part, placed as in the file, with its name and colour; objects made of several parts come in as a group. STEP files import the same way.
- **Export slice** writes a flat DXF of one cut, for laser cutters and the like.
- **Technical drawings:** front, top, side and isometric views (first or third angle), hidden lines, dimensions, a title block and a filament estimate, as PDF, SVG, DXF or PNG.
- **The view:** a view cube, Home, perspective or orthographic, and isometric. Every tool and command has a keyboard shortcut you can change.
- **Projects** save as a folder, or as one portable `.daedal` file.
- **CloudSync** (optional) backs up your projects to a DaedalSync server and lets a group share designs. `webapp/README.md` explains how to host one.
- **Updates:** DaedalCAD checks the GitHub releases for a new version, and an installed copy updates itself.

## How it works

DaedalCAD is written in C++20, with Qt 6 for the interface and the OpenGL view, and Manifold for the solid geometry. OpenCASCADE adds the exact STEP export and import; the normal release includes it.

The scene is a flat list of nodes: shapes, holes, groups, text, 2D shapes, imported meshes and generators. The evaluator turns each one into a solid, cuts the holes, merges the groups, and then applies fillets and bends. Results are cached, so only what changed is rebuilt, and heavy work runs in the background on every core while the window stays responsive. Groups that only hold parts together draw straight from those parts, so grouping lots of pieces is instant; the real merge happens when you export.

Fillets are exact-radius, which makes them slow on purpose. About 32 curve segments and 12 fillet segments is a good balance. A fillet bigger than the part leaves the edge sharp.

## Building

On Windows, double-click `build-windows.bat` (or run `setup-windows.ps1`). It installs whatever is missing (Git, the Visual Studio Build Tools, CMake and Qt) and builds `build\Release\DaedalCAD.exe`. Add `step` for the build with exact STEP. [docs/install.md](docs/install.md) has the options and the manual steps.

## Community

Questions, ideas, or something you made with DaedalCAD? Come say hi on the [Discord server](https://discord.gg/Z8mMTZK6B6). Downloads, screenshots and news are on [daedalcad.com](https://daedalcad.com).

## License

DaedalCAD is free software under the GNU General Public License, version 3 ([LICENSE](LICENSE)). Forks and changes are welcome; anything you distribute that is built from this code must be shared under the same license, with its source.

The DaedalSync server in `webapp/` is under the GNU Affero General Public License, version 3. DaedalCAD builds on Qt (LGPL-3.0), Manifold and oneTBB (Apache-2.0), Clipper2 (Boost Software License) and OpenCASCADE (LGPL-2.1 with the Open CASCADE exception). Gridfinity is Zack Freedman's design, under the MIT license. [THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md) has the details and full license texts.

## Personal notes and AI contribution

DaedalCAD started out as a joke, or rather a test: I wanted to see what I could build with AI-assisted development. It turned into this project.

I'm a developer myself. I've done a lot of web application work (front end, back end, Linux server-side, Proxmox and so on), but apart from a few simple console applications I had never really touched C or C++.

I was a little averse to AI-generated work, and in some ways I still understand why people are. AI use can have significant consequences, and most people have a lot to say about it: about jobs, about where the training data comes from, about energy use. I get it, and I don't want to wave that away. But I have no intention of making any money off this. DaedalCAD is free, open source and stays that way, and for me AI has simply been a very useful tool that let me build something I could never have built on my own in this time.

[Grok Build](https://grok.com) and [Claude](https://claude.ai) really impressed me with what they made possible. I made the initial design wireframes and icons to build on, let Grok and Claude do their thing, and I still do a lot of the testing myself. Every change is in the commit history, so you can see exactly what was made by whom.

DaedalCAD also stands on the work of a lot of people: the authors of [Manifold](https://github.com/elalish/manifold), [Qt](https://www.qt.io/), [Open CASCADE](https://dev.opencascade.org/), [Clipper2](https://github.com/AngusJohnson/Clipper2), [oneTBB](https://github.com/uxlfoundation/oneTBB) and the [Gridfinity](https://www.printables.com/model/417152-gridfinity-specification) system by Zack Freedman. The AI wrote code on top of their years of work, and they deserve the credit for that foundation.

What came out of all this is DaedalCAD. I simply like technology. I have a Bambu P2S at home, and I was missing a fairly complete package for doing cool things with it. Now that the app has turned out to be pretty useful to me, I've decided to share it, in the hope that it's useful to you too.

It's a hobby project, so expect the odd bug. If you find one, have an idea, or made something cool with it, I'd love to hear about it on the [Discord](https://discord.gg/Z8mMTZK6B6).

If DaedalCAD won't start or crashes, start it with `--debug` (for example `DaedalCAD.exe --debug` in a command prompt, or add it to a shortcut's Target). It then writes `DaedalCAD.log` in a `logs` folder next to `DaedalCAD.exe`; for the installed copy that is `%LOCALAPPDATA%\Programs\DaedalCAD\logs` (About → Open log folder when it does start). A crash saves a report there too, with or without `--debug`.
