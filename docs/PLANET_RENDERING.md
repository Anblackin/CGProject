# Planet appearance and DIY controls

The visual direction is natural space photography: a directional key, readable terrain at grazing angles, dark nights and a thin illuminated atmosphere. This is an interactive artistic model, with the same fixed Sun and eight-planet catalog and the existing CPU rasterizer.

## Surface and lighting

Displaced meshes keep their geometric normals. A bounded, once-per-body/layer cache stores the height residual above the mesh frequency and its derivatives. The fragment stage adds only that fine detail, using the spherical metric and a polar fade. Detail is omitted on discs smaller than 20 projected pixels in radius, avoiding cache initialization for tiny overview bodies. Earth and Mars retain their relative height images; other surfaces and gas cloud tops retain their image-derived artistic heights. `surface_detail` controls fine shading without changing the silhouette or sculpt coordinates.

The renderer selects the light from the actual snapshot: if it contains a Sun, planets point toward it. Isolated design snapshots use a consistent photographic key. Display lighting has no inverse-square exposure falloff, so outer planets remain visible at the diagram's illustrative distances. Earth's blue-water mask has a Fresnel-weighted, narrow highlight; land remains diffuse.

## Clouds and atmosphere

Earth's independent cloud shell sits above a conservative bound on the terrain and positive sculpt displacement. `cloud_altitude` is additional clearance as a fraction of the body radius. Clouds use a drifting texture, lit thickness detail and greater optical depth near the limb. Surface shadows intersect the same cloud shell and sample the same drifting mask; `cloud_shadow` controls attenuation of direct sunlight. With zero cloud opacity, cloud shadows vanish too.

Thin atmospheric shells use a short exponential scale height, four integration steps, a daylight/twilight weight and a Rayleigh-inspired phase term. Density fades to zero at the outer boundary. Sample depth clips the integration against visible foreground geometry. Scattering changes sample colors without changing depth, body ownership or sculpt UV. Pure halo samples report `Atmosphere` in the pixel trace; they do not count as geometry edges in AA measurements. Venus integrates rim scattering in its visible cloud-deck fragment so that its cloud opacity is applied exactly once and its radar surface stays independent. Mercury has no atmosphere; the Sun remains emissive.

These are inexpensive single-scattering cues rather than a spectral atmosphere solver. The cloud shell and terrain relief are exaggerated for editing visibility. High sculpt peaks may sit above the densest atmospheric layer. There is no bloom, weather simulation or multiple scattering.

## Rings and storms

Saturn's ring geometry, normals and shadow plane share one tilt transform. A ray toward the light tests a spherical planet for the shadow on the rings. A ray from the surface to the ring plane samples the actual ring opacity and Cassini gap for the shadow on the planet. The body shadow uses the reference sphere, so deeply sculpted silhouettes do not cast matching detailed shadows. Uranus's thin rings retain their artistic material and follow its complete tilted-axis transform.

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
