# Local AI tools for making the game

Which AI models could help make Penumbra games, run locally on the owner's MacBook Pro (M1 Pro, 16 GB). Checked on
**2026-12-22** at the sources linked below (first written 2026-11-22); the owner accepted the verdicts that day. Nothing
new was installed or downloaded for it. Each tool enters the repository only through its own approved package.

How sure each figure is: **[M]** measured by us on the owner's Mac, **[A]** stated by the author (their machine),
**[?]** not confirmed. Licences and repository sizes are from the model cards. Re-check before each brief.

## Criteria

* **Runs locally on 16 GB** (unified memory, Apple Silicon): no cloud service, no account beyond a model download.
* **Commercial licence**: the game may be sold. Non-commercial models are out, however good.
* **No duplicates**: one model per job.

## House rules (as AssetGen, `Tools/AssetGen/README.md`)

* One model in memory at a time; close the editor and other heavy apps first.
* Weights live in the shared `~/AI/huggingface` (`HF_HOME`), never in the repository.
* Each tool has its own uv environment (`.venv` beside it, `uv.lock`), pinned versions; nothing global, no changes
  to the system Python or the shell profile.
* Every result carries a provenance file beside it (model, revision, licence, prompt, seed, settings,
  `ai_generated: true`), like AssetGen's `.json`.
* The owner approves every install, download and removal before it runs.

## In use

| Job | Model | Tool |
|---|---|---|
| Tileable materials | FLUX.2 klein 4B (Apache-2.0) | `Tools/AssetGen` |
| Pictures | Z-Image Turbo, FLUX.2 klein 4B (Apache-2.0) | `Tools/ArtStudio` |
| Effects, ambience, the tavern's music | **Stable Audio 3 Medium** (Stability AI Community License: free up to USD 1M revenue a year; Gemma Terms for its text encoder); Small SFX for quick drafts | `Tools/AudioGen` |
| Props, architecture | no model: scripts | `Tools/PropGen` |

## Proofs of concept, in this order

At most one at a time; each download is asked for first.

| # | Model | When | Downloads | Failed when |
|---|---|---|---|---|
| 1 | **Kimodo** through [kimodo-turbo](https://github.com/octaviusp/kimodo-turbo) | only if the cart's pushing, made without it, does not satisfy the owner, or to liven up the manor (the owner, 2026-12-23) | 16.3 GB | peak memory over 10 GB, or the cart-pushing motion needs reworking by hand after the retarget |
| 2 | **dots.tts** or **VoxCPM2** | after the slice's package 6; the language is chosen first (the game's lines are English today) | about 2.5-5 GB | the owner accepts none of 10 lines |
| 3 | **Pixal3D** | with the catacombs (statues, bones), only if PropGen's look too plain | about 25 GB | over 45 minutes a model, or out of memory |

Measured the same way each time: wall clock and peak process footprint (`/usr/bin/time -l`), other heavy apps closed.

## Verdicts

| Model | Job (roadmap) | Licence | Size and memory | Verdict |
|---|---|---|---|---|
| **Kimodo** ([card](https://huggingface.co/nvidia/Kimodo-SOMA-RP-v1.1)), kimodo-turbo | text to body motion (Kimodo PoC, M) | [NVIDIA Open Model License](https://www.nvidia.com/en-us/agreements/enterprise-software/nvidia-open-model-license/): commercial, no claim on outputs; text encoder under the Llama 3 licence. Only the SOMA and G1 models: the SMPL-X one is for research | peak 3.74 GB on an M5 Pro [A]; on the M1 Pro [?] | **Now** (PoC 1). Risk: feet slide, the retarget onto our skeleton |
| [kimodo.cpp](https://github.com/localai-org/kimodo.cpp) | the same | Apache-2.0 code | Vulkan or CPU; macOS [?]; exports the skeleton only | Rejected: kimodo-turbo is made for Apple Silicon |
| **dots.tts** ([MLX](https://huggingface.co/shraey/dots-tts-mlx)) | voices (AudioGen C, M) | Apache-2.0 | 2.4 GB (int4); about 6 GB for a short clip, 13 GB for 30 s [A] | **Later** (PoC 2). Polish listed; its quality [?] |
| **VoxCPM2** ([card](https://huggingface.co/openbmb/VoxCPM2)) | the same | Apache-2.0 | 5 GB; about 8 GB of VRAM [A] | **Later** (PoC 2). Polish listed; makes a voice from a description, so no recording is needed |
| [Chatterbox Multilingual](https://github.com/resemble-ai/chatterbox) | the same | MIT; its MLX port's tokenizer states no licence | 2.7 GB (MLX, V3) | Rejected: retired and unmaintained since August 2026 |
| **Pixal3D** ([MLX port](https://github.com/lyonsno/pixal3d-mlx)) | hero props from a picture (Pixal3D PoC, M) | MIT; image encoder under the DINOv3 licence | 512 px: about 12 GB, 10 min on an M4 Max [A]; 1024 px: 33 GB | **Later** (PoC 3). Meshes need cleaning in Blender |
| [TRELLIS.2](https://github.com/lyonsno/trellis2mlx) (MLX) | the same | MIT; some bundles add DINOv3 and RMBG-2.0: check the latter before use | a shoe on a 16 GB M2 Pro: 21 min, 6.75 GB; a figure at 768 px: 63.8 GB [A] | In reserve for Pixal3D: the old reason (no room in 16 GB) no longer holds for simple objects |
| [Stable Fast 3D](https://github.com/Stability-AI/stable-fast-3d) | the same | Stability AI Community License | about 6 GB; the authors advise the CPU under 32 GB | Rejected: simple props are PropGen's; one model per job |
| [ACE-Step 1.5](https://github.com/ace-step/ACE-Step-1.5) | music (AudioGen B) | MIT | 10 GB; under 4 GB of VRAM [A]; the XL models do not suit 16 GB; seamless loops [?] | Later, only if Stable Audio 3 Medium, whose tavern music the owner accepted, falls short |
| [SkinTokens](https://huggingface.co/mlx-community/SkinTokens-bf16) | automatic rigs | MIT | 1.7 GB; the MLX port is Swift | Rejected for now: our people have a rig. Again if the game gets animals |
| Depth Anything ([V2 Small](https://huggingface.co/depth-anything/Depth-Anything-V2-Small), [3 Mono Large](https://huggingface.co/depth-anything/DA3MONO-LARGE)) | height maps (AssetGen add-on, S) | Apache-2.0 | 0.1 GB, 1.3 GB | Later; whether it beats `bake_height.py` [?] |
| [BiRefNet](https://huggingface.co/ZhengPeng7/BiRefNet) | icons' backgrounds (AssetGen add-on, S-M) | MIT | 0.4 GB | Later, with the inventory |
| Real-ESRGAN | upscaling (AssetGen add-on, S) | BSD-3-Clause | [?] | Not now: the slice does not need it; tiling and successors not checked |
| [Whisper large-v3-turbo](https://huggingface.co/openai/whisper-large-v3-turbo) | subtitles | MIT | 1.6 GB | Rejected: the lines' text is known |
| [Qwen3.5-9B](https://huggingface.co/Qwen/Qwen3.5-9B) | a local language model | Apache-2.0 | 19.3 GB | Rejected: adds nothing beside Claude |
| Hunyuan3D, [HY-Motion 1.0](https://huggingface.co/tencent/HY-Motion-1.0/raw/main/LICENSE.txt) | 3D, motion | Tencent's community licence | | Rejected: the licence does not apply in the European Union |
| Other non-commercial models (FLUX.2 klein 9B, larger Depth Anything V2) | | non-commercial | | Rejected: the game may be sold |

Blender MCP (no model) stays an option for live sessions beside the scripts (`MissionOne.md`, "Scripts or Blender MCP").
