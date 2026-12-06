Source: docs/design/text-gpu-raster.md (#686). Measured (section 6, RTX 4060): a 94-glyph batch through GpuPathRasterizer costs ~1 us CPU per glyph (FreeType 29 to 74 us), 3.8 us GPU at 128 px and 35.8 us at 512 px, one scale-independent document per glyph (encode ~5 us once).

## Work
Rasterize glyph outlines into atlas regions (coverage-only output or a copy into the R8 atlas) for batch rebuilds at 128 px and above; small text, hinting and LCD stay on FreeType, which remains the golden reference. Compare against an SDF/MSDF atlas (not prototyped yet) and against the worker-thread rebuild (issue for the scale step) before shipping.

## Done when
Numbers on both GPUs of ADR-071 against the worker-thread rebuild; goldens for the routed sizes; opt-in config.

Depends on: #685 shipping, the two CPU-side text issues above.