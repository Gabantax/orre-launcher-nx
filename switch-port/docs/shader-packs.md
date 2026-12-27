# Shader packs

A shader pack changes how the finished picture of Colosseum and XD looks: colours, an old TV, ink outlines. It is a folder
with text files on the SD card. Anyone can write one, without building the port: change a file, press "Read the packs
again" in the game, look.

A pack works on the finished picture, menus and texts included. With a **world shader** it can also work on the 3D picture
before the menus are drawn over it, and there it knows how far away everything is: reflections, shadows, fog.

## Use one

1. Put the pack's folder into `sdmc:/switch/orre-launcher/shaderpacks/`. Both games read it.
2. In the game: Settings, page **Shaders**, row **Shader pack**.
3. The row **Shaders** above it turns the pack off and on again. The game remembers which pack it was.
4. Hold **Y** on that page to see the game without the menu.

Each game keeps its own choice. `Strength` mixes the pack into the picture. `Frame rate first` fades the pack out where it
makes the game run slower for 10 seconds on end, and back in afterwards; a short heavy moment, such as an attack, leaves it on. `3D effects` turns a pack's world shader off; the rest stays. The line under `Shader pack` says what the pack costs.

Seven packs come with the port: `vivid` (Vivid colours), `crt-light` (CRT light: a tube's glow without its lines and curve),
`old-tv` (Old TV), `cartoon` (Cartoon), `raylight` (Ray tracing look),
`oldfilm` (Old cartoon), `natural` (Natural look: floors that mirror, soft shadows and light).

## Your first pack

1. Copy the folder `_template` and name the copy `my-pack`. Folders starting with `_` or `.` are not listed.
2. Open `my-pack/pack.txt` and write your pack's name and your own.
3. Open `my-pack/final.glsl`:

   ```glsl
   vec3 shade(vec2 uv, vec3 color) {
     vec3 warm = color * vec3(1.10, 1.00, 0.85);
     return mix(color, warm, WARMTH * 0.01);
   }
   ```

   `color` is the game's picture at this place, red, green and blue from 0 to 1. What you return is shown. `WARMTH` is the
   option from `pack.txt`; the player sets it in the menu.
4. Copy the folder to the SD card. In the game choose **Read the packs again**, then your pack.
5. Change a number, copy the file again, choose **Read the packs again**.

A mistake does not stop the game. The menu shows the file, the line and the reason, `final.glsl:3: ...`, and the normal
picture goes on.

## pack.txt

One `key = value` a line. `#` starts a comment line.

| Key | Meaning |
| --- | --- |
| `format = 1` | The version of these rules. |
| `name`, `author`, `about` | Shown in the menu. The name is never translated. |
| `final = final.glsl` | The file with `shade()`. This name when left out. |
| `pass = file \| size=1/4 \| store=r8 \| filter=nearest` | A small picture drawn first, see below. At most 6. |
| `world = world.glsl` | The file with `world()`, see "The world shader". Left out: the pack has none. |
| `pass = file \| size=1/4 \| at=world` | A pass for the world shader. These come before the others. |
| `option = NAME \| Label \| start \| lowest \| highest \| step` | A row in the menu. At most 8, each at most 200 steps. |

`NAME` is written in capitals, digits and `_`. In the shaders it is a `float`. With lowest 0, highest 1 and step 1 the row is
an On/Off switch.

## What a shader can use

The language is GLSL 3.30. These are there already; do not declare them:

| Name | What it is |
| --- | --- |
| `image(uv)` | The game's picture at `uv`. 0,0 is the top left, 1,1 the bottom right. |
| `imageSmooth(uv)` | The same, a little blurred: four reads. |
| `luma(c)` | How bright a colour is, 0 to 1. |
| `SIZE` | The picture being drawn now: width, height, 1/width, 1/height. |
| `IMAGE_SIZE` | The game's picture, in the same order. `IMAGE_SIZE.zw` is one pixel's width and height. |
| `TIME` | Seconds, for movement. Starts again after an hour. |
| `GAME` | 0 in Colosseum, 1 in XD. |
| `PASS1` to `PASS6` | The passes' pictures: `texture(PASS1, uv)`. A pass sees only those before it. |

Not allowed: `uniform`, `layout`, `main`, `discard`, `#version`, `#extension`, `#line`, `gl_FragDepth`, `o_color`, and names
that start with `gx_` or `gldk_`. A file is at most 64 KiB.

## Passes

Blur and glow need many reads for each pixel. Drawn small first, they need a fraction:

```
pass = bright.glsl | size=1/4
pass = blur.glsl   | size=1/4
```

A pass's file has `vec4 pass(vec2 uv)` in place of `shade()`. `size` is `1`, `1/2`, `1/4` or `1/8` of the picture's width and
height. All passes together may draw as many pixels as one screen, no more: one `size=1`, or four of `1/2`. `store=r8`
keeps only red, for masks and brightness, at a quarter of the memory traffic. `filter=nearest` reads without smoothing.
`old-tv` and `crt-light` are examples with two passes, `raylight` with four, `natural` with two and three for its world shader.

## The world shader

`world.glsl` has `vec4 world(vec2 uv)`. It runs on the 3D picture, before the game draws menus and texts over it. Its red,
green and blue are **added** to the picture; its fourth value says how much of the picture stays, 1 all of it, 0 nothing.
Nothing to change: `return vec4(0.0, 0.0, 0.0, 1.0);`. Grey fog in the distance:

```glsl
vec4 world(vec2 uv) {
  float fog = smoothstep(200.0, 900.0, distanceAt(uv)) * 0.8;
  return vec4(vec3(0.6) * fog, 1.0 - fog);
}
```

The world shader and its passes (`at=world`) have these as well. The passes can read the picture, `world()` itself cannot:
it draws into it. What a `pass` with `at=world` drew, only the world shader and later such passes can read.

| Name | What it is |
| --- | --- |
| `distanceAt(uv)` | How far away the thing at `uv` is, in the game's units. `FAR` where nothing was drawn. |
| `placeAt(uv)` | Where it is, seen from the camera: x to the right, y up, z towards you (what you see has a negative z). |
| `placeOf(uv, distance)` | The same for a distance you already know: saves a read. |
| `uvOf(place)` | The way back: where on the picture a place is. |
| `normalAt(uv)` | Which way the surface faces. Five reads. |
| `UP` | Up, seen from the camera. `dot(normalAt(uv), UP)` is near 1 on floors. |

`natural` shows the whole of it: `mirror.glsl` follows a ray from the floor through the picture, `soft.glsl` makes that calm, `shadow.glsl` finds corners.
Only what the picture shows can be mirrored. Glass, light beams and other see-through things have no distance of their own.
In a menu without a 3D scene, on a split screen and while an area loads the step is left out.

## Keep it cheap

The Switch's GPU shares its memory with the processor, and a picture has 16.7 ms for everything. The game needs most of it.

- `shade()` runs inside the step that puts the picture on the screen anyway, so a pack without passes adds no extra
  full-screen pass. Use passes only for what needs them.
- Reading the picture costs more than arithmetic. `color` is free; each `image()` is not. `vivid` reads nothing, `cartoon` four times.
- Reads close together are cheaper than far ones.
- Avoid loops. **A loop that never ends hangs the GPU**; the game has to be closed. At the next start such a pack is off, and
  the Shaders page names it.

With a pack on, FSR 1 and NIS are left out (they are full-screen passes of their own) and the picture is scaled with the
plain filter.

## If something is wrong

- **The pack is not in the list**: the folder needs a `pack.txt`, and its name must not start with `_` or `.`.
- **"Resting"**: the game needs the time here. Fewer reads or smaller passes help, or turn `Frame rate first` off.
- **The game no longer starts well**: `SMS_SHADER_PACK=0` in the game's `settings.txt` turns packs off;
  `SMS_SHADER_PACK=old-tv` sets one by its folder.
- The log has a line `shader pack: ...` for each load, error and fade.

## Learn more

These pages are not about this port, but the shader language (GLSL) and the ideas are the same:

- [The Book of Shaders](https://thebookofshaders.com/): fragment shaders from the first line, for beginners. Colours, shapes,
  patterns, noise.
- [LearnOpenGL: Framebuffers](https://learnopengl.com/Advanced-OpenGL/Framebuffers): effects on a finished picture, such as
  greyscale, blur, sharpening and edges. The part "Post-processing" is what `shade()` does.
- [3D Game Shaders For Beginners: Screen Space Reflection](https://lettier.github.io/3d-game-shaders-for-beginners/screen-space-reflection.html):
  how reflections come from the picture and its distances, as in `natural`.

To bring an example from there into a pack:

| In the example | In a pack |
| --- | --- |
| `void main()` that writes `gl_FragColor` or `FragColor` | `vec3 shade(vec2 uv, vec3 color)` that returns the colour |
| `gl_FragCoord.xy / u_resolution`, `TexCoords` | `uv` (0,0 is the top left here, in most examples the bottom left) |
| `texture(screenTexture, TexCoords)` | `color`, or `image(uv)` for another place |
| `u_time` | `TIME` |
| `uniform float amount;` | an `option` in `pack.txt` |

Shaders from Minecraft, RetroArch or ReShade do not run as they are: each has a format of its own. Look at the licence before
you share a pack with someone else's code in it.

## For the port

The file format, limits and the frame rate guard are in `games/src/ext/sms_gx/src/gx_shaderpack_format.h`, the drawing in
`gx_shaderpack.cpp`, the menu page in `games/src/host/shaderpage.c`, port patches 212, 213 and 216 (where the 3D picture ends). Test:
`games/tests/shaderpacks/run.sh`. With `PICTURE=game.ppm OUT=folder` it also draws every pack over that picture on the PC,
so a pack can be tried without a console (`PACKS=folder` for your own).
`SMS_SHADER_PACK_DUMP=300` in `settings.txt` (`2:500`: every 2nd one after the first 500, to look at movement) writes every 300th 3D picture with its depth as `shader-world-1.bin` and so on
beside the game's `shaderpack.txt` while a pack with a world shader is on; `PICTURE=` takes these too. They are game
pictures: not for sharing.
