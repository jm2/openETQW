<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Render path: how a world view is drawn, and the traps found so far

The order of the passes in each backend, and the non-obvious rules behind them, as learnt
while matching retail 1.5 (#122, #212, #233, #246, #256, #265, #267, #270 and their PRs).
Read it before changing lighting, sorting, stencil use or the scene's alpha. Retail
measurement methods are in `docs/retail-comparison.md`.

Written 2026-10-25 against engine `main` after #278. Function names are given rather than
line numbers; check the code before relying on a detail.

## 1. OpenGL (retail's own programs)

OpenGL runs retail's ARB render programs. It also runs our ARB ports of retail's Cg
programs (`base/glprogs/`, loaded by `SD_LoadCgReplacement` in
`DeclRenderProgram_opengl.cpp`): the sky, the atmosphere fades, the grass and the
post-process (#219, #223, #263). Other Cg programs are skipped (ledger 077).

- **Finding the ports:** they're found through the file system search path. `fs_cdpath`
  defaults to `Sys_DefaultCDPath()`: the app bundle's resources on macOS, else the folder
  that holds `base/vkprogs`, else the working directory.
  - A client started from the build folder finds no ports, and the log says "Reference
    shader of type 1 is defaulted in '<prog>'". Start it from the checkout root or the
    install folder; `screenshot_set.py` does.
- **With `r_megaDrawMethod != 0`** (retail's default is 3), every opaque surface the
  atmosphere sun lights goes to the light's `mtInteractions`, and its bit is set in
  `space->ambSurf` (`tr_light.cpp`).
  - `R_FillDepthAmbient` (`draw_new.cpp`) then skips those surfaces.
  - `R_DrawMTInteractions` draws them with the sun interaction's amblit program:
    ambient = diffuse × vertex colour × `$ambientAvgColor` (the atmosphere's
    `minSpecAmbientColor`). That uses no ambient cube, no `$ambientScale` and no specular
    cube.
- **Shadows:** the stencil is cleared to 128 and the shadow volumes count around it.
  - Lit means `128 >= stencil` (GL_GEQUAL), so a negative count (a front face without
    its cap under z-fail) still counts as lit.
  - After the volumes, a full-screen `shadow/multiplitive` quad multiplies every pixel
    with a positive count (GL_LESS 128) by `minSpecShadowColor` (0.75 on valley).
  - So for the sun: shadowed = (ambient + sun) × m, lit = ambient + sun.
- **Light colour registers are clamped to [0, 1] before `r_lightScale`** (#250).
- **A view of a world with no map** (a GUI's: the limbo and menu models,
  `idRenderWorldLocal::HasMap()`) binds a black specular map in the interaction pass
  (#251, ledger 079).
- **Extension entry points:** every `qgl*` extension pointer must be loaded with
  `LOAD_QGL` in `R_CheckPortableExtensions` (`RenderSystem_init.cpp`). An unloaded pointer
  fails silently, because the callers check it for NULL.
  - Missing `qglMultiTexCoord4fARB` (#252): every instanced model collapsed to a point.
  - Missing `qglSampleCoverageARB` (#253): the coverage fade never ran.
  - Audit by comparing the declarations in `qgllib.cpp` with the `LOAD_QGL` list.
- **The window:** every client creates its window through the SDL3 path
  (`src/sys/sdl/sdl_glimp.cpp`), Windows included. Multisample attributes are set there,
  and `RenderSystem_init.cpp` logs "GL multisample: N samples" (#254). An unsupported count
  retries without multisampling (#255, #259).
  - Apple's OpenGL never refuses a sample count; it quietly clamps it (3, 32, 64 → 4).
  - Apple's OpenGL 2.1 has no LATC, so retail's ATI1/ATI2 normal maps are decoded on the
    CPU (#220).
- **Screenshots:** `r_vkScreenshot` also captures OpenGL, and forces alpha to 255
  (`WriteOpenGLScreenshot`). Measuring the framebuffer's alpha needs a local patch.

### Porting a retail Cg program to ARB (`base/glprogs/`)

- **Texture coordinates:** the ARB path's preamble (`decompressVertex` in
  `DeclRenderProgram_opengl.cpp`) already unpacks `$texCoordAttrib` for `r_32ByteVtx`. Drop
  the Cg's own `$if r_32ByteVtx tex *= 1/4096`, or the coordinates collapse and the frame
  comes out one flat colour.
- **Rectangle textures:** `$currentRenderTexelSize.xy` is the viewport in pixels (the Cg's
  `screenSize`), and RECT textures sample in pixels.
- **ARB vertex programs** can't read `result.*`; keep values in a TEMP.
- **The GUI path:** the OpenGL GUI path (`GuiModel.cpp`, `SubmitFrame`) is separate and
  immediate-mode. A stage feature handled in `draw_new.cpp` (`destinationBuffer`,
  `_currentRender`) has to be added there separately (#263).
- **Render-target lookup:** `ImageFromFile` (`Image_init.cpp`) now finds render targets by
  name. It used to make a second, defaulted `_currentRender`; the symptom was a stage image
  pointer different from `globalImages->currentRenderImage`.
- **Reading retail's decl text** with temporary prints:
  - render programs: in `sdDeclRenderProgram::Parse`. The first parse is the real text;
    a failed parse reparses the default under the same name, so number the dumps.
  - compiled ARB text: in `sdRenderShaderARB::Upload`.
  - materials: in `idMaterial::Parse`. `.mtrb` bodies are compressed and can't be read
    offline.
  - GUI decls: through `idLexer::LoadMemoryBinary` in `sdDeclGUI::Parse` (game repo).

  All of it is retail-derived, so keep it in scratch.
- **Finding which draw wrote a pixel:** read the pixel back before and after each draw in
  `RB_DrawElementsWithCounters`, and log the blend state with `glGet*`, armed by a temporary
  cvar for one frame. `tr_render.cpp` doesn't include `tr_local.h`, and `tr_backend.cpp`'s Doom 3 `backEnd` state is
  compiled out (`#if 0`), so use `glGet*` for state.

## 2. Vulkan raster, in order (`sdVulkanBackend::DrawView`)

1. **Sky gradient,** only for a world with a map (#187).
2. **Base pass** over the view's surfaces in sort order.
   - **Instancing:** an instanced entity (`sdInstStatic`: trees, shrubs, map objects) is
     expanded into one copy per instance by `sdVulkanInstanceSurfaces::ForEach` (#248),
     culled by the instance's bounds and by `R_DistanceVisibility`.
   - **Grass ordering:** stuff grass sorts at `SS_DECAL` but carries its own light. It is
     moved after the other opaque and decal surfaces (#275).
3. **`RunRasterLighting`,** started by the first surface sorted after `SS_DECAL`, or by the
   first stuff grass. Everything drawn before it gets the lighting; nothing after it does.
   1. **Scene-albedo snapshot,** for MegaTexture terrain that a light other than the sun
      reaches. It ends the render pass, which a tile-based GPU pays for with a store and a load
      of the whole screen, so the sun's terrain does without (#475).
   2. **Ambient:** `ClearViewStencil()` (0), then the ambient-cube pass
      (`ambient_cube.frag`) over the lit opaque surfaces up to `SS_DECAL`, skipping
      translucent ones and MegaTexture.
      - It multiplies the destination (2·src·dst; the shader writes ambient/2, so up to 2
        fits the UNORM target).
      - It marks the stencil "equal 0, then increment", so each pixel is scaled once.
      - The terrain the sun lights goes first, with the same blend and marks: its colour times
        retail's `notlit_lit` constant (`VulkanSunTerrainFactors`).
      - Surfaces with an `ambSurf` bit take the flat `minSpecAmbientColor` instead of the
        cube, as OpenGL's amblit does (#257). Other surfaces get the cube plus its
        specular term (2 × specular map × the specular cube along the reflection).
      - A second, additive draw puts back self-illumination (#249).
   3. **Flat ambient:** a full-screen multiply by `r_rayTracingAmbient` (0.34) over the
      pixels that aren't marked (the stencil-zero-only pipeline). It also covers the
      MegaTexture terrain that the sun doesn't light.
   4. **Per light,** the sun first, as retail's `R_DrawMTInteractions`: clear the light's scissor in the stencil to 128, draw the shadow
      volumes (INCR/DECR_AND_WRAP; z-fail, or z-pass for an external volume), then the interactions.
      - Shadowed interactions test GREATER_OR_EQUAL against 128, as OpenGL does (#271).
      - Terrain lit by the sun is scaled by `minSpecShadowColor` where the count is above zero,
        as retail (#242). A pixel that its light took past white is darkened from white.
        `r_vkTerrainScale 0` adds the light from the snapshot instead, in two parts.
      - Under a shadowed sun its other surfaces are lit once, whatever the count, and then
        scaled by m where the count is above zero (LESS against 128), sun and ambient alike, as
        retail's quad does (#268).
   5. **Fog:** clear the stencil to 0 again, then fog each lit, non-translucent surface
      once (stencil) (#236). Translucent surfaces, grass among them (`valley_stuff`'s coverage is
      MC_TRANSLUCENT), aren't fogged here.
4. **The rest of the base pass:** surfaces sorted after `SS_DECAL`, translucent ones,
   then the viewmodel. Each draws with its own depth range.
5. **The GUI and post-process.** `sdGuiModel::SubmitFrameVulkan` hands the post-process
   to `sdVulkanBackend::DrawPostProcessGlow` (#272).

### Shadow casters the view culled (#128, #536)

The view's draw surfaces are only what it sees, but a light's shadow can come from
outside it. Doom 3 takes a light's casters from its interactions, whatever the view sees.
So `R_AddLightSurfaces` (`tr_light.cpp`) adds, for each shadow light, the casters the view
culled whose shadow may reach it: their bounds, extruded away from the light to the light's
bounds, aren't all outside one view plane (`ShadowMayReachView`, `OffViewCasters.h`). The
pass is Vulkan raster's only; `r_offViewShadows 0` turns it off.

- **What casts** (`GatherOffViewCasters`, once a view):
  - the surfaces the view culled of the spaces it has, and the spaces it culled whole;
  - the world models it culled whole (for the sun, not the areas it culled whole: #128);
  - the entities it made no space for, as `R_OffViewCasterKind` decides. A static model
    casts its surfaces. An animated model (an MD5 player or vehicle, `DM_CACHED`) is posed
    for its shadow (#536). Left out: entities with `noShadow`, a weapon or model depth
    hack, instances, this view's `suppressSurfaceInViewID` or another view's
    `allowSurfaceInViewID`, `drawSpec` above `com_gpuSpec`, or beyond `maxVisDist`; stuff
    models; and static models with a render callback, which may change the model.
- **Posing an animated model** (`PoseOffViewGroup`): it gets a shadow-only space, not
  linked into the view's entities, so nothing draws or lights it. The first light whose
  shadow of its bounds may reach the view runs its render callback, where the game builds
  its animation frame (`idEntity::ModelCallback`), and instantiates its snapshot, as
  `R_BuildDrawView` does in view. That light and the later ones cast the snapshot's
  surfaces; a GPU-skinned surface is posed on the CPU for its volumes, as in view (#480).
  It's posed at most once a view, and never when no light needs it
  (`R_OffViewLightStep`). `r_offViewAnimatedShadows 0` leaves animated models out.
  `R_BuildDrawView` runs the callback of an entity whose bounds touch the view frustum,
  and may still cull it before or after instantiating its model; it notes what it did,
  and the pose doesn't do it again (`R_OffViewPoseWork`: no second callback, the view's
  snapshot reused, a failed instantiation not retried).
- **Per light** (`AddOffViewShadows`): `suppressShadowInViewID` and `InLightID`, the
  shadow distance (`EntityShadowInRange`) and the light's areas (`SurfaceSharesLightArea`,
  from the entity's areas, or `SpaceInSun` for the sun) for the group, before it's posed,
  so a light in other areas whose box reaches the model through a wall doesn't pose it;
  then the light frustum and `ShadowMayReachView`; then per surface the material, the
  light frustum and `ShadowMayReachView` again, as the volumes in view take them.
- **Not here:** OpenGL has no off-view casters. Ray tracing skips the pass; it takes the
  animated models itself (§3, "Casters the view culled").

### More Vulkan details

- **Layouts:** `guiDescriptorSetLayout` has 5 bindings (`VULKAN_MATERIAL_TEXTURES`: diffuse,
  bump, specular, self-illumination, ambient cube). The front-end layout has 8
  (`VULKAN_FRONTEND_TEXTURES`), with the same push-constant range: the ambient pass takes those
  5 and the specular cube, and terrain takes six MegaTexture levels, all 2D, the detail texture
  and its mask. The ambient-cube pipelines use
  `frontEndPipelineLayout`, so bind the joint set (set 1) with that same layout.
- **Ambient-cube push constants** (40 floats, then, in the per-map variant, the interaction's
  texture matrices, which `interaction.vert` reads):
  - 16–18: the view origin in model space;
  - 32–35: brightness, `$ambientScale.x`, mode (0 scale, 1 add specular and
    self-illumination, 2 shadow scale), the self-illumination flag;
  - 36–39: the flat ambient colour and its use flag.
- **Cube or 2D:** generated ambient and specular cubes keep `cubeFiles` = CF_2D. Check a
  slot's type on the uploaded resource (`resource->cubeMap`), not on `cubeFiles`.
  Checking `cubeFiles` swapped every generated cube for black until #249.
- **The specular cube** (`SpecularCubeMapImage`) is our reconstruction: power-16 lights
  plus a power-32 sun on black, with no mips.
- **No facing cull:** interaction geometry (`CreateLightInteractionGeometry`) is culled to
  the light's frustum only, never by facing. `interaction.frag` discards N·L ≤ 0, but
  OpenGL's amblit program doesn't, so a pass that must match OpenGL's coverage must not add
  a facing test (#268).
- **`$diffuseColor`:** the light interaction doesn't apply the stage's `$diffuseColor`
  (OpenGL multiplies it into the light colour). No retail material sets it, so this only
  matters for mods.
- **The interaction's stage** (`VulkanInteractionStage`, `VulkanSurfaceStage.h`): the light,
  ambient-cube and fog passes draw a surface with the stage the base pass drew (#508), where
  OpenGL's interaction filter (`RB_ARB2_UseStage`, `RBP_INTERACTION`: condition on, not a
  depth stage, an interaction program) would draw it. Otherwise they fall back to the first
  stage that filter draws, such as an interaction stage blended zero, one, which the base
  pass skips; with none, the surface isn't lit.
- **Recreating the swapchain:** toggling `r_swapInterval` recreates it in `BeginFrame`
  without a resize. That's the cheapest way to exercise swapchain-recreation paths.
- **A probe for OpenGL's amblit surfaces:** `r_skipInteractions 1`, `r_ambientScale 0` and a
  white ambient cube don't change OpenGL's lighting of sun-lit models, because those take the
  amblit path. `r_shaderSkipSpecCubeMaps` is read only by `basic_ambient_fragment.inc` and
  `basic_fragment.inc`, so at `r_lightScale 0` it isolates the ambient specular-cube term.

### Stencil users and their baselines

| user | clear | test |
|---|---|---|
| sunlit terrain, ambient-cube marks and the flat ambient | 0 (`ClearViewStencil`) | terrain and cube: equal 0, then increment; flat: equal 0 |
| a light's shadows | 128 over the light scissor | lit: 128 >= stencil; shadowed scale: 128 < stencil, then 128 |
| fog once | 0 | equal 0, then increment |

A new stencil user must pick its baseline and say where it clears.

### Push constants that several passes share

- **The interaction** (`interaction.vert`/`.frag`):
  - `pc.color.rgb` is the view origin for specular, or the scale in the notlit shadow
    split; `pc.color.a` is the specular factor (0 for foliage and GUI worlds), or −1 for
    MegaTexture terrain (scene albedo);
  - `parameters.x` turns the vertex colour on;
  - `parameters.z` is the alpha reference, or the ambient already applied for notlit;
  - `lightColorDirectional.w` = 1 for the sun, + 2 for an unculled two-sided material,
    + 4 for notlit terrain, + 8 for `interaction/foliage*` (no `N·L` or bump-map diffuse
    attenuation, matching retail's `foliage_fragment.inc` / `foliage_fragment_fallback.inc`,
    #493). Under the sun (`r_megaDrawMethod != 0`, `r_skipAtmosInteractions 0`), high-spec
    foliage (`Max(com_gpuSpec, space->minGpuSpec) >=` the program's `machineSpec`, walking
    its fallback/amblit chain) also drops the flat `minSpecAmbientColor` scale in the
    ambient pass (modes 0 and 1, leaving mode 2 shadow multiply intact), matching
    `foliage_fragment.inc`; lower specs keep it, matching `foliage_fragment_fallback.inc`.
  - `CreateInteractionPipeline` uses dynamic face culling (`VK_DYNAMIC_STATE_CULL_MODE`),
    set per draw from the stage's `cullType` and `view->isMirror` (`VulkanInteractionCullMode`)
    to match OpenGL's `GL_Cull`, so `twoSided` interaction materials with pre-built back
    sides (`shouldCreateBackSides`, `CT_FRONT_SIDED`) are not lit twice additively (#493).
  - 40–55 are the bump and specular maps' texture matrices, as `textureMatrixS` and `T` are
    the diffuse map's (#510; `VulkanInteractionTextureMatrices`). With them the lit
    interaction needs 224 bytes of push constants, and Vulkan promises only 128, so
    `VulkanInteractionVariant.h` picks the lit interaction from the device's
    `maxPushConstantsSize` (#535):

    | push constants | lit interaction | its vertex shaders' block |
    |---|---|---|
    | 224 bytes or more | per-map (`OPENETQW_INTERACTION_PER_MAP_MATRICES 1`): each map moves by its own matrix | 56 floats |
    | 160–223 bytes | 40-float (`OPENETQW_INTERACTION_PER_MAP_MATRICES 0`): the bump and specular maps take the diffuse map's coordinates, as before #510 | 40 floats |
    | below 160 bytes | none: the albedo pass | `material.vert`'s 32 floats |

    One set of sources serves both lit variants. `CreateInteractionPipeline` compiles every
    shader of the lit pipelines through `CompileVulkanInteractionShader`, which puts the
    define after the `#version` line, with a `#line` after it so compiler errors keep the
    file's line numbers. The define is part of the text the SPIR-V cache key hashes, so the
    variants never share a cache entry. Floats 0–39 mean the same in both, and a draw pushes
    56 or 40 floats, never past the layout's range. A shader compiled without the define
    (`vkCompileShader`) takes 1. Below 160 bytes `CreateInteractionPipeline` creates none of
    the lit pipelines, so the view loses:
    - the lit interaction: lights add the old albedo pass (`material.frag`) instead;
    - the whole ambient stage: the ambient-cube pass and its self-illumination and specular
      add, the sun's terrain scale (`VulkanSunTerrainFactors`) and the flat
      `r_rayTracingAmbient` multiply, so the base pass's albedo is left unscaled;
    - the atmosphere fog;
    - the scene-albedo snapshot that lights MegaTexture terrain;
    - GPU-skinned lighting: a GPU-skinned surface is lit in its bind pose, which misses the
      base pass's depth.

    Vulkan init logs the device's maximum, the floats in use and the lit interaction
    (`Vulkan push constants: device maximum … bytes, … floats (… bytes) in use; lit
    interaction: …`). `r_vkMaxPushConstantBytes` (0, the default, uses the device's maximum)
    caps the bytes used, so a device with 224 bytes or more (many GPUs report 256 bytes or
    more) can draw the 40-float variant (`160`) or the albedo pass (`128`). It is read once,
    when the Vulkan renderer starts (`vid_restart` keeps the renderer), so it is an init
    cvar: only the command line sets it (`+set r_vkMaxPushConstantBytes 160`), and `set` or
    `seta` in the console or a config file is refused as write protected.
- **The world base pass** (`ambient.vert`/`.frag`): out = texture × `pc.color` ×
  mix(1, vertex colour, `parameters.x`).
  - `parameters` = {vertex colour, texcoord scale, alpha reference, alpha-test flag: 1
    for an alpha test, 2 for the grass dither}.
  - `VulkanStageUsesVertexColor` decides `parameters.x`. It's on for `SVC_MODULATE`
    stages and for `interaction/foliage*` and `stuff/grass*`, since retail's programs
    always read `$colorAttrib`.

### The scene's alpha is the glow's weight

- **The glow:** retail's `postprocess/glow` composites clean × glare.x + blur × glare.y.
  The blur source (`downsample_glare`) is 0.3 × the scene's alpha on valley, so the
  scene's alpha decides how much each pixel glows.
- **Vulkan mirrors retail OpenGL's alpha** (#272):
  - the clear is 1;
  - an opaque lit surface (MegaTexture `notlit_lit`, the opaque base pass) writes 0;
  - the skybox writes about 0.35;
  - alpha-tested surfaces keep 1;
  - glBlendFunc factors apply to alpha too;
  - fog blends alpha as SRC_ALPHA / 1 − SRC_ALPHA.
- **The machinery:** specialization constant 0, `OPAQUE_BASE`, in
  `CreateWorldPipelineVariant`, used by the world fragment shaders. `r_vkGlowDebug 1`
  draws the scene's alpha instead of the glow.
- **Valley's post-process parameters:** glare 1.12, 1.02, 1, 0.7; glareBases 1, 1, 0, 0;
  saturation, contrast and tint all 1. With glare.z = 1, the Cg's smoothstep(1, 1, lum) is a
  step at 1. `guis/postprocess` draws `postprocess/glow` while
  `globals.gameHud.showPostProcess` is 0; Strogg players get glowStrogg; heatsight is
  separate.
  - The cost on Apple M1 OpenGL is +0.15 to +0.18 ms a frame.
  - `g_skipPostProcess 1` skips it (`sdPostProcess::DrawPost`, game `HudModule.cpp`).
- **Residuals:** fogged far cliffs carry about 0.3 against OpenGL's about 0; glowStrogg
  and heatsight aren't ported.

### Descriptor caches

- **Front-end sets:** front-end (ambient-program) descriptor sets have their own pool
  (4,096 sets, also capped in software, because Adreno ignores `maxSets`). They're
  hashed by owner (#261).
- **Material sets:** material sets share `guiDescriptorPool` (#264).
- **Freeing:** both are freed when a purged image's frame retires, and evicted when unused
  for more than `NUM_VULKAN_FRAMES` frames and the pool is full. Image descriptors
  allocate through the same evicting path. The sets that name `_currentRender` are
  purged when the swapchain is recreated (#266).

## 3. Ray tracing

`RunRasterLighting` does nothing with ray tracing on; `lighting.comp` lights the frame
instead.

- **Multiple views in one frame (#542):** each frame holds `MAX_RAY_TRACING_VIEWS` view
  slots (`sdRayTracingViewSlot`), each with its own host-mapped instance buffer, build
  scratch buffer, TLAS, and descriptor set (paired with its own dynamic slice of
  `frame.viewLighting`), so a second ray-traced view in the same frame (e.g. a GUI render
  world with a 3D model over the map) never overwrites an earlier view's host instance
  memory or updates a descriptor set already bound in the frame's command buffer.
- **Instances:** instanced surfaces reach ray tracing once per surface, through
  `rayTracingSource`. `AppendRayTracingInstances` expands every instance unculled (#248).
- **Light colour:** the colour clamp of #250 also applies here.
- **Instance masks and entity shadow limits (#536):** `lighting.comp` and
  `draw_raytracing.cpp` use four disjoint instance mask bits: `SCENE_MASK` /
  `RAY_TRACING_SOLID_INSTANCE_MASK` (`0x01`, drawn opaque surfaces for camera self-hit
  and water reflections), `WATER_MASK` / `RAY_TRACING_WATER_INSTANCE_MASK` (`0x02`, water
  visibility rays), `SHADOW_CASTER_MASK` / `RAY_TRACING_SHADOW_CASTER_INSTANCE_MASK`
  (`0x04`, point-light shadow rays), and `SUN_SHADOW_CASTER_MASK` /
  `RAY_TRACING_SUN_SHADOW_CASTER_INSTANCE_MASK` (`0x08`, sun shadow rays).
  `R_RayTracedSpaceShadows` (`R_RayTracedEntityShadowTraits` and
  `R_RayTracedEntityShadows`, `OffViewCasters.h`) applies per-entity shadow limits to
  both in-view drawn surfaces and `view->rayTracingShadowCasters`:
  - `weaponDepthHack` and `modelDepthHack` exclude the space from the TLAS completely;
  - `noShadow`, `suppressShadowInViewID`, `shadowSpec` and the shadow distance
    (`R_EntityShadowInViewRange`, and `R_InstanceShadowInViewRange` per instance in
    `AppendRayTracingInstances` for instanced entities) drop both shadow bits while
    keeping `SCENE_MASK` on drawn surfaces (so they still resolve camera self-hit and
    water reflections);
  - `dontCastFromAtmosLight` and `suppressShadowInLightID == sunLightId` drop
    `SUN_SHADOW_CASTER_MASK` while keeping `SHADOW_CASTER_MASK`;
  - `MF_ONLYATMOSPHEREINTERACTION` drops `SHADOW_CASTER_MASK` while keeping
    `SUN_SHADOW_CASTER_MASK`.
  `RayTracingInstanceMask` combines these flags, and `BuildAccelerationStructures` skips
  zero-mask instances before BLAS acquisition. Non-sun point lights still share one
  `SHADOW_CASTER_MASK`, so `suppressShadowInLightID` for a non-sun light only removes
  that light from the off-view reach test.
- **Shadow-only meshes (#480, #536):** retail props, vehicles and players cast shadows
  through shadow-only meshes (`forceShadows` with no draw stages, whose `Coverage()`
  defaults to `MC_TRANSLUCENT` in `idMaterial::Parse`). `R_RayTracedShadowSurface`
  applies the translucency filter only to drawn surfaces, so shadow-only meshes are
  accepted both in view (`AddRayTracingInViewShadowOnlyCasters`, reading
  `frontEndShadowSurfaces` and committing their caches regardless of
  `r_offViewAnimatedShadows`) and off view (`AddRayTracingOffViewCasters`). They enter
  the TLAS as `shadowOnly` geometry (shadow bits only, never `SCENE_MASK`), so camera,
  water and reflection rays never see them; static shadow-only meshes cache their static
  BLAS (`geometryOwner = geo`), while posed `_MD5_Snapshot_` meshes use deforming BLASes.
- **Casters the view culled (#536):** the scene holds what the view draws (and its
  in-view shadow-only meshes), so a model outside it threw no shadow in.
  `AddRayTracingOffViewCasters` (`tr_light.cpp`, from `R_AddLightSurfaces`) takes the
  animated models the view culled whole, and those it made a space for that its scissor
  culled whole, which have nothing in the scene either (`R_OffViewEntityInView`), as
  `R_OffViewCasterKind` decides (§2, "Shadow casters the view culled"). Entity limits
  hold as above (`suppressShadowInViewID`, `shadowSpec`, `EntityShadowInViewRange`,
  `dontCastFromAtmosLight`, `suppressShadowInLightID`). The stencil pass's area test
  isn't applied: a shadow ray runs straight to the sun or the light through any window,
  with no portal clipping, and in view every drawn surface is in the scene whatever its
  area. A model casts when it may stop a shadow ray traced from the view
  (`R_RayTracedShadowMayReachView`, `OffViewCasters.h`): the sun's rays,
  `RAY_TRACING_SUN_SHADOW_DISTANCE` (100000) units towards `R_RayTracingSunDirection`
  (none when `r_rayTracingShadowStrength` is 0 or sun-suppressed), carry its shadow into
  the view, or it's inside a point light's sphere and that light's shadow of it may reach
  the view. `WriteViewLighting` and `R_RayTracingShadowLightRadius` share
  `RayTracingActiveLight` (`RayTracingLightRadius` plus `ResolveLightColor` with
  `LengthSqr() > 1e-6`), and `R_RayTracingShadowLightRadius` also returns 0 for
  `noShadows` lights, so switched-off point lights never cause off-view models to be
  posed. Each off-view model is posed once a view, its render callback first
  (`PoseOffViewModel`, as with stencil shadows, and not again for what the view did),
  and only when it has a surface `R_RayTracedShadowSurface` accepts (drawn shadow-casting
  opaque/perforated or shadow-only). Its surfaces reach the back end in
  `viewDef_s::rayTracingShadowCasters` as `shadowOnly` geometry.
  `r_offViewAnimatedShadows 0` turns off the off-view pass while leaving in-view
  shadow-only meshes on.
- **Not cast from outside the view:** static models and the world (ray tracing has no
  off-view casters of those), and the surfaces the view culls of a model it sees.

## 4. MegaTexture

- **Levels:** level 0 is the finest (256 tiles a side).
  - A level is drawn only when it's complete. After a teleport, the finest level takes
    seconds to stream and decode, so wait about 15 s before measuring.
  - `megaTextureInfo` prints each level's state. Its `valid` flag can stay 1 across a
    teleport, so time against "256 loaded and decoded, 0 queued, 0 to upload".
  - Use a different teleport target each time, since a repeat hits a warm tile cache.
- **One draw:** `mega_levels.frag` takes every level at once, from the finest down.
  `r_vkTerrainOneDraw 0` blends a draw per level instead, as a device with the minimum
  push-constant range does (#475).
- **The decoder** (`megatexturecodec.cpp`) is bit-identical to the original reference
  loop. The IDCT sums only the nonzero coefficients, from a product table, in the original
  order (#247).
- **Codec quality:** valley's tiles are quality 75/75/40, and its LUM level 78/78/27. Ours
  truncates `std × scale / 100` where libjpeg rounds (+50): exact for luma DC at quality 75,
  but chroma DC 8 against 9 and about 2% on AC. That's a possible small follow-up; it isn't
  what made #233's terrain dark.
- **Mipmaps on Vulkan:** levels above 0 of images with a mipmap state (for example the
  detail texture's fade to grey) are uploaded from the CPU mips (`GenerateImageEx`, #241),
  not blitted on the GPU.
- **Moving-atlas mip count (#492):** each 16×16-tile moving atlas allocates the exact
  6-level mip chain (`MEGA_TEXTURE_TILE_SIZE` 128 down to `MEGA_TEXTURE_MIN_MIP_SIZE` 4,
  `MegaTextureTileMipLevels()` in `src/renderer/megatexture/MegaTextureMips.h`) that
  `idMipMap::CreateMips` generates and `idMegaTextureTile::Upload` populates, for both
  compressed DXT and uncompressed RGBA formats. On Vulkan, `UploadImage2D` sets
  `sampler.maxLod` to `mipLevels - 1`; on OpenGL, `idImage::SetImageFilterAndRepeat`
  clamps `GL_TEXTURE_MAX_LEVEL` to `numMipLevels - 1`, so neither backend samples
  unuploaded grey fallback mips on distant high-gradient terrain.

## 5. Stuff: grass and rubbish (`Model_Stuff.cpp`)

- **Snapshots:** the stuff snapshot is rebuilt when the view moves `r_stuffUpdateDistance`
  (100) or turns, or when a fade cvar changes. To force a rebuild after a `setviewpos`,
  move away and back.
- **Grass fade:** retail fades grass per vertex between `r_stuffFadeStart` and
  `r_stuffFadeEnd`, and discards against `_diffusionMask`: a 16×16 screen-space threshold,
  sampled at the fragment position / 16.
  - `_diffusionMask` was a white placeholder until #269, which made it an ordered dither.
    Retail's coverage and instance-dither programs use it too.
  - Vulkan writes each grass instance's fade into the vertex alpha. The world shader
    discards against the same dither when the alpha-test flag is 2.
- **Grass colour:** diffuse × the instance tint (from the `.clustb`) × (ambient cube ×
  brightness + the clamped sun term). On Vulkan it must draw after the lighting block
  (#275).

## 6. Instancing and imposters (#246, deferred)

- **What exists:** `sdInstStatic` (game `Misc.cpp`) fills per-instance origin, axis,
  `maxVisDist`, `minVisDist` and `fadeOrigin` for every `misc_instance_spawner`.
  - Valley has 72 spawners, 30 of them with an `imposter_instance`; their `maxVisDist`
    values run 1,536–6,144.
- **Not drawn yet:**
  - The renderer never reads `renderEntity.imposter`; `declimposter.cpp` only parses it.
  - Retail's `imposters/lit` and `lit_foliage` programs are Cg, and `lit_foliage` fails
    to parse.
- **The distance cull:**
  - Vulkan raster culls instances by distance;
  - OpenGL's instance loop (`tr_render.cpp`) and ray tracing don't;
  - the unmerged branch `fix/instance-distance-cull-246` adds it for both.
- **Retail:** with `r_useMaxVisDist 0`, retail stops drawing distant trees, so it draws
  imposters past the cut.

## 7. Debugging traps

- **Placeholders:** images and bindings from the initial commit can be placeholders
  (`_diffusionMask` was white). Check a generated image's contents before trusting
  the program that samples it.
- **Cvars that need a callback:** `r_skipSpecular` and `r_skipBump` act only through
  change callbacks (`draw_arb2.cpp`), so set them at runtime, not on the command line.
  The same goes for `r_skipInteractions` and `r_skipAmbient` when bisecting.
- **Unknown cvars in programs:** a render program's `$if` reads a cvar by name, and a cvar
  that doesn't exist reads as 0 (`RenderProgramParser.cpp`). That's why
  `r_dxnNormalMaps` and `r_usePerFragmentSpecular` are always 0.
- **Confirm the knob took effect,** from a log line or a visible change, before reading a
  result. Several wrong conclusions came from tests whose switch never applied.

## 8. Indoors: the sun and the ambient (#482)

The front end decides both for every back end, from the map's portals (`PortalFlood.h`).
The maps mark their openings to the outside with `textures/editor/outsideportal`, whose
portal flags are `outside` and `blockAmbient`.

- **The sun** lights only the areas connected to the atmosphere entity's without crossing
  an `outside` portal (#486, `SpaceInSun` in `tr_light.cpp`). `r_sunOutsideOnly 0` lets it
  in everywhere.
- **The ambient cube map** a space takes comes from its areas
  (`BackendAmbientCubeMapForArea` and `ForModel`, `RenderWorld.cpp`). The game sets the
  atmosphere's cube map on the atmosphere entity's area, and each ambient light entity's
  (`sdAmbientLight`) on its own, and means it for every area reached without crossing a
  `blockAmbient` portal (`sdAtmosphere::FloodAmbientCubeMap`). Its `AreasAreConnected` is a
  stub (#317), so the renderer floods each one into its sector itself (`AmbientSectors.h`).
  - An indoor area takes its ambient light's cube map, or none, never the outdoor one.
  - An `_areaN` world model takes area N's, from its name, as `SpaceInSun` does, whatever its
    list of areas holds; other world models take one of their listed areas'.
  - The world's cube map (for what is in no area, and the world space) is the one flooded
    into area 0, as the game's loop would set it.
  - `r_ambientSectors 0` goes back: each area takes what was set on it, else the one set on
    area 0, and world models go by their lists.
  - With `developer 1`, the first view of a map logs which areas no cube map reaches
    ("ambient sectors: no ambient cube map reaches N of M areas: ...").
- **No cube map** (`space->ambientCubeMap` NULL) is black almost everywhere:
  - OpenGL binds black cubes, brightness 1 and a zero average colour
    (`SetAmbientCubeMapBindings`, `draw_new.cpp`), so its ambient programs add nothing;
  - Vulkan's front-end (ambient-program) surfaces bind black ambient and specular cubes
    (`GetVulkanFrontEndDescriptor`, `VulkanBackend.cpp`), and its material descriptors a
    black ambient cube;
  - Vulkan's stuff grass takes a zero ambient term, only the sun's (`vec3_zero` in the
    grass light, `VulkanBackend.cpp`);
  - only Vulkan raster's ambient-cube pass differs: it skips the surface, which then takes
    the flat `r_rayTracingAmbient` scale over the unmarked pixels.

  Ray tracing's lighting ambient is that flat term everywhere (`lighting.comp`), indoors too;
  it reads no cube map.
