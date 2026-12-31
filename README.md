# D4R + OptiScaler for AMD RDNA 2

**Experimental D4R + OptiScaler integration for DLSS SR on AMD RDNA 2 via ZLUDA/HIP. Includes the upstream NGX redirection fix from D4R [PR #70](https://github.com/countervolts/d4r/pull/70). Tested on RX 6800 16 GB. Shared for community testing.

**Software versions**

- **D4R:** 0.2.1 — Windows x64, candidate build from commit [`bc5eafbc6b62412e25d175363d2ef17ab06eb43b`](https://github.com/thommen/d4r_thommen/commit/bc5eafbc6b62412e25d175363d2ef17ab06eb43b).
- **OptiScaler:** Nightly — compatibility proxy candidate from commit [`58890d48f8085f596990e408638317a2948c8a96`](https://github.com/thommen/OptiScaler_thommen/commit/58890d48f8085f596990e408638317a2948c8a96).

**[DOWNLOAD — Experimental Windows x64 package](https://github.com/thommen/d4r_thommen/releases/download/thommen-d4r-optiscaler-experimental-2026.12.31/d4r-optiscaler-release-preview.zip)**

**Release page:** [Experimental release](https://github.com/thommen/d4r_thommen/releases/tag/thommen-d4r-optiscaler-experimental-2026.12.31)

**Test hardware:** AMD Radeon RX 6800 16 GB (RDNA 2, gfx1030), Intel Core i7-12700K, 32 GB DDR4-3200, Windows 11.

**Game used for testing:** The Blood of Dawnwalker. It was simply the game I happened to be playing when I encountered the compatibility problem, not a formal benchmark.

> **IMPORTANT — FrameAge setting**
>
> The tested RX 6800 configuration uses `FrameAge=1`.
>
> If D4R hangs during startup or while processing the first frame, check:
>
> `<GameFolder>\OptiScaler\plugins\d4r\d4r.ini`
>
> Under the `[Latency]` section, set:
>
> ```ini
> [Latency]
> FrameAge=1
> ```
>
> If the section already exists, change the existing value rather than creating a duplicate.
>
> This setting bypasses the D3D12 split-frame path associated with the synchronization problem encountered during testing. Native VRAM interoperability remains enabled, at the cost of one additional frame of latency.
>
> This is the known working configuration on the RX 6800. It is not a universal fix for every startup, performance or Frame Generation issue.

---

## What this project does

The aim is to run **DLSS Super Resolution (SR) on AMD RDNA 2** using D4R through its ZLUDA/HIP route, integrated with OptiScaler.

In the tested configuration:

- D4R handles DLSS Super Resolution, using preset K.
- OptiScaler provides the integration with the game.
- Helix SR handles Frame Generation separately.

D4R is not the Frame Generation implementation used in this RX 6800 configuration.

## What was changed

The work focused on a few specific compatibility issues:

- **HIP initialization:** D4R now discovers the existing HIP runtime early, allowing the game to start without the external PowerShell launcher.
- **D3D12 synchronization:** an input-prefix fence was added to D4R's split-frame path to address a synchronization problem.
- **Windows build:** DXC support enables native D3D12 shaders and VRAM interoperability, avoiding degraded builds without native shader support.
- **Important OptiScaler compatibility fix:** This integration also relies on the upstream D4R [PR #70](https://github.com/countervolts/d4r/pull/70), which fixes an NGX DLL redirection issue affecting D4R when used with OptiScaler. This was an essential step in getting the integration working.

The D3D12 split/fence changes passed the available WARP regression tests. The currently working gameplay configuration uses `FrameAge=1`, which bypasses that split-frame path. Therefore, the new fence has not been independently verified during gameplay.

## About this work

I'm a technology enthusiast, not a programmer. I encountered a compatibility problem and decided to investigate it with the help of GitHub Copilot. After many tests, log captures and analyses, we eventually obtained a working configuration.

Had I known from the beginning how much time this would take, I probably would never have started!

I'm sharing the result in case it can be useful to other users or provide information to the original developers. There is no claim of perfection here: some frame-pacing irregularities remain, and further testing is welcome.

## Installation

This is a **three-file integration package**, not a complete standalone installation of OptiScaler and D4R. A compatible OptiScaler installation is required.

Replace `<GameFolder>` with the directory containing the game's executable.

### The three files

**1. OptiScaler proxy — `dxgi.dll`**

Place beside the game executable:

`<GameFolder>\dxgi.dll`

The included proxy can be renamed to another DLL filename supported by OptiScaler and appropriate for the game's injection method. Use only one active proxy filename.

For an existing OptiScaler installation, back up the current proxy and its original-DLL chain target before replacing or renaming it.

**2. D4R provider — `d4r.asi`**

Place in:

`<GameFolder>\OptiScaler\plugins\d4r.asi`

**3. D4R NGX component — `nvngx.dll`**

Place in:

`<GameFolder>\OptiScaler\plugins\d4r\nvngx.dll`

### Existing files and configuration

Preserve the existing D4R configuration:

`<GameFolder>\OptiScaler\plugins\d4r\d4r.ini`

For the tested configuration, keep:

```ini
[Latency]
FrameAge=1
```

Do not replace or remove either of these existing files:

- `<GameFolder>\OptiScaler\plugins\d4r\nvcuda.dll`
- `<GameFolder>\OptiScaler\plugins\d4r\zluda\nvcuda.dll`

Keep the existing HIP and ZLUDA runtime directories. They are not included in this package.

The updated D4R build discovers the existing HIP runtime automatically, so the external PowerShell launcher is no longer required.

## Testing and limitations

The Windows x64 build was compiled using MSYS2 MinGW-w64 and pinned DXC.

The following automated tests passed:

- Early HIP runtime discovery.
- D3D12 split command-list regression tests.
- Native VRAM shader and input-prefix-fence WARP tests.

The integration was also tested in The Blood of Dawnwalker on an AMD RX 6800 16 GB.

D4R Super Resolution works in the reported configuration. Frame Generation appeared to work through Helix SR, but its complete provider and presentation pipeline has not been independently verified.

Frame pacing is not yet perfect. Results on other GPUs, systems and games remain to be tested.

## Project links

- [This D4R fork](https://github.com/thommen/d4r_thommen)
- [OptiScaler fork](https://github.com/thommen/OptiScaler_thommen)
- [Original D4R project](https://github.com/countervolts/d4r)
- [Original OptiScaler project](https://github.com/optiscaler/OptiScaler)

This is an unofficial community effort and is not affiliated with or endorsed by NVIDIA or AMD. The original projects and their respective contributors retain authorship of their underlying software.

See the repository's `LICENSE` and `NOTICE` files for licensing information.
