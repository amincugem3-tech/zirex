# Zerix opening film

[Watch the MP4](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.15.0-win64.15/Zerix-intro.mp4) · [Edit the Blender scene](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.15.0-win64.15/Zerix-intro.blend)

The opening runs for 2.8 seconds. Three orange bars and the cyan index from [the application mark](../../assets/zerix.svg) come together above a rotating scale. The camera lifts from the machined edges and the five custom letter shapes rotate into place. There are no external fonts, linked textures, soundtracks or network calls.

## Edit or render

Open the Blender file and use the camera view. The timeline is keyed at 30 fps. The scene includes editable extrusions, bevel modifiers, materials, lights, the animated camera, the rotating bed and the letter shapes. Cycles provides a preview with its own illumination. The release film uses the evaluated 3D meshes, normals and transforms from Blender with a separate software renderer. Its studio reflections, swept light, color grading, soft shadows and fading tooling bed are in [studio.cpp](studio.cpp).

To recreate the release from source on Linux, use Blender 4.3 with its bundled NumPy, a C++20 compiler with OpenMP, Python 3 and FFmpeg with libx264 and FFprobe. From the repository root, run the following command using a fresh scratch directory.

```sh
bash motion/intro/render.sh ../intro-render
```

[scene.py](scene.py) generates the geometry, the editable scene and a private intermediate file. The renderer reads that local intermediate, rasterizes 168 poses sampled at half-frame intervals with 2× supersampling on each axis and pipes RGB frames to FFmpeg. Use the script with its own generated intermediate. Keep modifications to the generator in version control for repeatable builds.

| Output | Use |
| --- | --- |
| `Zerix-intro.blend` | Editable scene with camera and animation |
| `Zerix-intro.mp4` | Silent H.264 at 1920 × 1080 and 60 fps |
| `zerix-intro.mjpg` and `zerix-intro.json` | Desktop playback at 1280 × 720 and 30 fps |

The two desktop files form one unit. Copy both to `assets/` and rebuild the desktop target to change the installed movie. Each frame decodes independently. A monotonic timer chooses the frame for the current time, so a busy computer can skip a frame without extending the movie. The startup player renders a subtle skip cue and progress line, then dissolves its last frame over the actual editor. [Build and playback checks](../../docs/build.md#startup-animation) cover the normal application workflow.
