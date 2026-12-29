# Zerix opening film

[Watch the MP4](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.16.0-win64.16/Zerix-intro.mp4) · [Edit the Blender scene](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.16.0-win64.16/Zerix-intro.blend)

The five-second opening starts with the same 30- and 18-tooth pair seen in [the editor's gear assembly](../../examples/drive.zasm). The geometry generator samples the [20° involute profile](../../adapters/occt/Features.cpp), uses the model's gear module of 2.25 mm, and projects a 54.00 mm centre distance. The shafts seat as the camera rises. A moving plane resolves the construction lines into brass and cobalt steel. The components of [the original mark](../../assets/zerix.svg) come together over the rotating scale and the five titanium letters turn into place.

The film uses one Blender unit per 20 mm. The tooling bed, socket details, lighting and inlays are stylized. The gears rotate in the ratio −30/18. The keyframes illustrate assembly and camera movement. For actual dimensions use the CAD model.

## Edit or render

Open the Blender file and use the camera view. The timeline is keyed at 30 fps. The scene includes editable extrusions, bevel modifiers, materials, lights, the animated camera, the rotating bed and the letter shapes. Cycles provides a preview with its own illumination. The release film uses the evaluated 3D meshes, normals and transforms from Blender with a separate software renderer. Its studio reflections, swept light, color grading, soft shadows and fading tooling bed are in [studio.cpp](studio.cpp).

To recreate the release from source on Linux, use Blender 4.3 with its bundled NumPy, a C++20 compiler with OpenMP, Python 3 and FFmpeg with libx264 and FFprobe. From the repository root, run the following command using a fresh scratch directory.

```sh
bash motion/intro/render.sh ../intro-render
```

[scene.py](scene.py) generates the geometry, the editable scene and a private intermediate file. The renderer reads that local intermediate, rasterizes 300 poses sampled at half-frame intervals with 2× coverage on each axis and shared shading on smooth surfaces and pipes RGB frames to FFmpeg. Use the script with its own generated intermediate. Keep modifications to the generator in version control for repeatable builds.

| Output | Use |
| --- | --- |
| `Zerix-intro.blend` | Editable scene with camera and animation |
| `Zerix-intro.mp4` | Silent H.264 at 1920 × 1080 and 60 fps |
| `zerix-intro.mjpg` and `zerix-intro.json` | Desktop playback at 1280 × 720 and 30 fps |

Check the editable scene independently with the following command. The check loads the saved file, verifies the centres, gear phase, camera, lettering, timeline and absence of external Blender libraries.

```sh
blender -b --factory-startup --disable-autoexec ../intro-render/Zerix-intro.blend --python-exit-code 1 --python motion/intro/check_scene.py
```

The two desktop files form one unit. Copy both to `assets/` and rebuild the desktop target to change the installed movie. Each frame decodes independently. A monotonic timer chooses the frame for the current time, so a busy computer can skip a frame without extending the movie. The startup player renders a subtle skip cue and progress line, then dissolves its last frame over the actual editor. [Build and playback checks](../../docs/build.md#startup-animation) cover the normal application workflow.
