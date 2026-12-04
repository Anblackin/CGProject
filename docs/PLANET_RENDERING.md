# Planet appearance and DIY controls

The visual direction is natural space photography: a directional key, readable terrain at grazing angles, dark nights and a thin illuminated atmosphere. This is an interactive artistic model, with the same fixed Sun and eight-planet catalog and the existing CPU rasterizer.

## Surface and lighting

Displaced meshes keep their geometric normals. A bounded, once-per-body/layer cache stores the height residual above the mesh frequency and its derivatives. The fragment stage adds only that fine detail, using the spherical metric and a polar fade. Detail is omitted on discs smaller than 20 projected pixels in radius, avoiding cache initialization for tiny overview bodies. Earth and Mars retain their relative height images; other surfaces and gas cloud tops retain their image-derived artistic heights. `surface_detail` controls fine shading without changing the silhouette or sculpt coordinates.

The renderer selects the light from the actual snapshot: if it contains a Sun, planets point toward it. Isolated design snapshots use a consistent photographic key. Display lighting has no inverse-square exposure falloff, so outer planets remain visible at the diagram's illustrative distances. Earth's blue-water mask has a Fresnel-weighted, narrow highlight; land uses rough diffuse shading with a weak surface reflection.

## Rocky surface finish

Mercury, Mars, Earth's land and Venus's exposed radar surface use a bounded rough diffuse response inspired by Oren–Nayar and weak dielectric highlights. `surface_roughness` ranges from 0 to 1 with default 0.7; at zero the diffuse term is Lambertian. Wider rough highlights remain subdued. The existing geometric and fine-detail normals provide slopes and crater cues; this change adds no new elevation or craters. Earth's added polar ice mask blends toward a smoother response and suppresses water highlights under that added ice. Fully classified ocean regions retain their prior response. Sun, gas planets, rings and Venus's visible cloud deck retain their existing shading.

The optional project field is validated and saved with the other design overrides, so history and draft recovery include it. These materials are artistic display approximations with bounded lighting terms, not measured BRDFs or a spectral solver. No additional per-fragment height samples or shadow rays are introduced.

## Clouds and atmosphere

Earth's independent cloud shell sits above a conservative bound on the terrain and positive sculpt displacement. `cloud_altitude` is additional clearance as a fraction of the body radius. Clouds use a drifting texture, latitude-corrected mask slopes with a polar fade, and greater optical depth near the limb. A bounded optical-depth response differentiates thin filaments and dense cloud tops; a weak forward-scattering cue is gated by the radial day/night boundary so fine lighting detail cannot light the deep night side. Cloud coverage and the existing view-opacity equation are unchanged.

Surface shadows intersect the same cloud shell and sample the same drifting mask. Direct-light transmission follows a Beer–Lambert approximation with vertical optical depth `2 * opacity * mask` and a grazing cosine floor of 0.15. `cloud_shadow` controls attenuation strength; zero opacity or shadow strength removes this attenuation. Low-angle sunlight therefore travels through a larger optical column. The density mask and optical-depth scale are artistic; this does not solve weather, cloud-volume self-shadowing or terrain shadow rays. No new texture taps or saved controls are added by this refinement.

Thin atmospheric shells use a short exponential scale height, four integration steps, a daylight/twilight weight and a Rayleigh-inspired phase term. Density fades to zero at the outer boundary. Sample depth clips the integration against visible foreground geometry. Scattering changes sample colors without changing depth, body ownership or sculpt UV. Pure halo samples report `Atmosphere` in the pixel trace; they do not count as geometry edges in AA measurements. Venus integrates rim scattering in its visible cloud-deck fragment so that its cloud opacity is applied exactly once and its radar surface stays independent. Mercury has no atmosphere; the Sun remains emissive.

These are inexpensive single-scattering cues rather than a spectral atmosphere solver. The cloud shell and terrain relief are exaggerated for editing visibility. High sculpt peaks may sit above the densest atmospheric layer. Weather simulation and multiple scattering are not implemented. Physical viewing adds an optional bounded Sun halo; see [physical viewing modes](CELESTIAL_SIMULATION.md).

## Rings and storms

Saturn's ring geometry, normals and shadow plane share one tilt transform. A bounded plane-parallel single-scattering approximation distinguishes its reflected and transmitted faces using signed light/view cosines. Texture opacity provides a normal-incidence optical-depth proxy; denser bands attenuate transmitted light more strongly, while thin backlit bands remain visible. Equal light/view cosines use an analytic limit, and grazing cosines have a floor of 0.06 with an incident-light fade. The artistic gain and ambient floor are bounded; this is not a measured particle phase function. Visible texture alpha and its 0.03 cutoff are unchanged, so ring coverage and selection keep their existing behavior.

A ray toward the light tests a spherical planet for the shadow on the rings, attenuating direct ring light while preserving a small ambient floor. A ray from the surface to the ring plane samples the actual ring opacity and Cassini gap; the same optical-depth proxy now sets angle-dependent direct-light transmission onto the planet. The body shadow uses the reference sphere, so deeply sculpted silhouettes do not cast matching detailed shadows. This refinement adds arithmetic without new texture taps or shadow rays. Uranus's thin rings retain their artistic material and follow its complete tilted-axis transform. The ring remains a thin surface; its visible alpha is illustrative rather than a calibrated angular-extinction model.

Gas-band warp and storm relocation use one inverse deformation for color, shape and fine normals. New projects use monotone local latitude/longitude corridors with editable padding; baseline defaults leave UV unchanged. The final band warp pins the storm center to the stored destination. Large moves and size/aspect changes redistribute neighboring bands; they do not synthesize a new fluid vortex. Near an antipodal move, the longitude corridor expands continuously into a full rotation to avoid a sudden shortest-path reversal. The latitude guide expands accordingly. Fine derivatives include the deformation's Jacobian; sculpt displacement and picking remain geometric. Older projects without `storm_influence` retain the previous global deformation until local editing is enabled.

## Saved parameters

| Field | Range | Default |
| --- | --- | --- |
| `surface_detail` | 0–2 | 1 |
| `atmosphere_density` | 0–2 | 1 |
| `cloud_altitude` | 0.005–0.06 | 0.018 |
| `cloud_shadow` | 0–1 | 0.65 |
| `band_warp` | 0–1 | 0 |
| `storm_longitude` | 0–1, one full turn | Jupiter 0.37; Neptune 0.19 |
| `storm_latitude` | 0.08–0.92, north to south | Jupiter 0.61; Neptune 0.16 |
| `storm_aspect` | 0.5–2 | 1 |
| `storm_influence` | 0–0.25; zero selects legacy global deformation | New Jupiter/Neptune 0.1; old files 0 |

Fields are optional when reading older JSON and explicit when saving. Defaults come from the body catalog, including Neptune. The inspector only exposes controls applicable to the selected body. Existing `storm_scale` changes storm size, and `storm_relief` now applies to Neptune as well as Jupiter. The application presents storm longitude and latitude in degrees.

## Reference study

- [threejs-procedural-planets](https://github.com/dgreenheck/threejs-procedural-planets): studied the actual vertex/fragment shaders in `index.html`, `atmosphere.js` and UI parameters. Displaced tangent/bitangent normals and height-masked specular informed this implementation. Its particle atmosphere was not ported.
- [3D-CSS-Solar-System](https://github.com/juliangarnier/3D-CSS-Solar-System): studied its orbital presentation and animated inset shadows. Ring/planet shadows here use analytical geometry rather than the CSS animation.

OpenGL and Metal still display the CPU image. MSAA retains sample-level coverage/depth while reusing fragment and atmospheric shading within a pixel; SSAA shades each sample. The trace contains the final composited linear RGB, and render time and shading counts include the new optical passes. Existing asynchronous, reduced-resolution interaction previews continue to bound the cost while editing.

## Spatial filtering and motion stability

Solar assets have alpha-aware mip chains. Color mip generation averages premultiplied linear RGB; cloud masks average linear mask values. Filtered sampling interpolates between levels and wraps longitude periodically; the legacy bilinear API remains available for controlled raw-coverage fixtures. Perspective-correct UV and world derivatives are evaluated at each actual shader point. Single/MSAA use a full-pixel footprint, SSAA4 a half-pixel footprint, and SSAA16 a quarter-pixel footprint. Gas deformation modifies the footprint too. Unresolved fine normals are attenuated. `RenderConfig::filter_shading=false` supplies an explicit unfiltered reference for numerical fixtures and exports through the renderer API.

Saturn's surface ring shadow samples a footprint-sized radial interval, including the Cassini gap. The planet's shadow on the rings uses a footprint-sized visibility transition. Filtering preserves real traces and shared MSAA calls. It is spatial filtering without accumulated previous frames; thin geometry can still change coverage as the camera moves, and mip filtering can soften unresolved details. Shading cost increases in high quality and must be weighed against motion stability.

## Mesh reuse and responsive previews

Local solar positions/normals are immutable and cached by body, surface layer, 12/24/48 latitude rows and geometry-affecting design values, including sculpt maps. The cache has 60 slots, with one recent design per slot. Camera, spin, optical controls and colors reuse geometry; displaced edits replace the relevant slot. Entries are shared safely between render threads. Analysis retains 48×96 geometry. Ordinary interaction uses projected-size mesh selection and a preview scale between one quarter and one half of configured dimensions, aiming for a roughly 45 ms CPU preview based on the last completed preview cost. This is a bounded adjustment, not a guaranteed frame rate.

After 0.18 seconds without interaction, configured resolution and sampling return. Compare/Inspect/Pixel stay fixed for honest measurements. Offscreen body culling uses conservative sphere/frustum plane tests. Request-to-display latency is kept separately from CPU render time and includes queued work. Old image picking remains blocked when the view context changes.

## Canvas editing

The brush draws its angular footprint on visible picked geometry, with center, mode color and strength. Venus radar and cloud layers and Earth's discarded-cloud regions follow the layer that supplied the displayed hit. Shift+wheel adjusts radius; Ctrl+wheel adjusts strength; regular wheel zooms. The radius minimum matches the sculpt grid's existing slider minimum.

Jupiter and Neptune expose Sculpt / Move storm under Cloud flow and storms. Move storm shows a visible handle and latitude influence bounds. Dragging updates the existing storm, groups one gesture into one Undo step, and persists through project/draft JSON. It cannot sculpt. Handle placement uses the displayed design; unrelated edits, view/body changes, analysis modes and baseline preview cancel or disable dragging. Release anywhere finishes the gesture; moving off the body pauses it. Latitude is clamped to the supported range. A far-side storm asks the user to rotate the globe.

Scalar texture sampling avoids interpolating unused channels for cloud masks and ring-shadow alpha. RGB means use one interpolation only when all four sampled RGB corners are grayscale, otherwise they retain three-channel averaging. Detection is local to the footprint, so edited or colored textures cannot leave stale grayscale metadata. Bilinear arithmetic, validation, wrapping, cloud cutoffs and ring alpha sampling at latitude 0.5 stay unchanged. This reduces CPU work without altering resolution or optical formulas; six fixed cloud/ring before-and-after scenes retain byte-identical displayed images and body/UV buffers. Timing benefits depend on scene and hardware; this does not guarantee interactive frame rates at larger resolutions.

## Motion filtering and close-up geometry

Solar color, cloud masks and Saturn ring density use lazy, immutable mip pyramids and trilinear distance filtering. Color pyramid reduction uses linear-light averages; cloud masks and alpha use scalar averages. Height/sculpt source sampling remains unchanged. View grazing increases color/ring LOD, while incident grazing filters ring-shadow density and the analytical gap. Fine normal detail attenuates continuously at small projected radii. `RenderConfig::texture_filtering=false` restores baseline bilinear sampling for diagnostic fixtures. It is a spatial filter, with no accumulated temporal history; alpha filtering may change which edge pixels are visible.

Textured spheres use 24, 48 or 96 latitude intervals (twice that longitude), selected from projected radius. The intermediate 40–80 and 160–320 pixel ranges morph coarse-grid displacement toward the finer original height samples. Topology switches still occur, so small silhouette changes remain possible. Rings use 48, 96 or 144 angular segments. `adaptive_geometry=false` retains the diagnostic 48×96 sphere and 72-segment ring. Existing sculpt grids stay 96×49; finer display geometry does not invent higher-resolution editable data or new geology. Geometry, transparency and shading changes can alter AA counts, so method comparisons must share rendering preferences.

## Design preview tools

The visible sculpt footprint projects a geodesic circle using the displayed body's UV, shape, rotation and camera. Body/UV checks clip it against the visible surface. It is an editing overlay, absent during stale frames, analysis, comparison and camera transitions; extreme relief and coarse grids may yield partial outlines. A captured per-body design reference renders alongside current edits with matching camera/light/sampling, through both synchronous and background paths. Comparison disables sculpting and clears when leaving design focus. Capture, preview light and reference state are session-only, and successful document loading clears the reference. Simulation lighting still follows the snapshot Sun.

## Physical viewing

The spatial filters described above can coexist with adjustable exposure, finite-source eclipse visibility and paused-snapshot viewing history. The latter is optional and is disabled for pixel analysis, Inspect and Compare. World positions and camera targets use three components. Teaching illumination and default display scales remain available alongside AU/day/solar-mass scenes. See [physical model and controls](CELESTIAL_SIMULATION.md) for the approximation limits.
