# Studio workspaces

Planet Studio opens with an inclined solar-system view, a directional star field and floating controls. The interface uses English labels. The scene preserves its aspect ratio as the window changes size.

## Explore

Use **Featured** for Earth surface editing, a solar-eclipse scene or an orbit-change probe task. **Bodies** opens the searchable catalog. Selecting a planet opens its close-up; **Back to system** returns to the overview. The navigation rail collapses in smaller windows.

**View** contains **Full system**, **Inner system**, **Protect sizes** and **Orbit guides**. Orbit guides are instantaneous two-body osculating ellipses computed from each body's current position, velocity and active parent. They show orbital geometry; the numerical integrator determines the actual future motion. Unbound, degenerate and massless probe states have no ellipse guide. Pixel analysis hides these overlays.

## Experiment

The right inspector provides experiment tasks, numerical methods and velocity controls. Pause before dragging a velocity arrow or applying a numerical increment. The cyan prediction and the orange reference branch retain their original scientific meanings. Task details and assessment are described in [Experiment methods](EXPERIMENT_METHODS.md).

The bottom transport contains **Play / Pause**, **Step**, **Reset**, speed and the timeline. Cyan timeline markers identify velocity interventions; amber markers open collision replay. **Design** returns to initial-state editing. **Settings → Simulation mode** switches between the theoretical scene and the dated Horizons trajectory.

## Analyze

Entering **Analyze** pauses playback and opens the pixel inspector. **Compare** selects two sampling methods; **Find difference** locates differing pixels. Analysis and reference-comparison images fit between the navigation and inspector so both panels remain visible and clickable. The source resolution stays fixed during analysis, preserving pixel coordinates while resizing the window.

Use **Pixel → Details → Processing history** to inspect the recorded rasterization and illumination steps. Sampling comparisons and measurements use the CPU renderer.

## Project and scene controls

**File** contains the project path, Save, Load, Undo and Redo. Ctrl+S saves and Ctrl+O opens; text fields retain their own editing shortcuts. **Settings** contains scene presets, optics, display scale, rendering workers and numerical-method controls. Display scale and orbit guides do not change saved physical initial conditions.
