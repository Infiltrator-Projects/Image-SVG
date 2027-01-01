<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Image-SVG

Standalone SVG reader and writer for the InfiltratorOS [Image v1 ABI](https://github.com/Infiltrator-Projects/Libraries/blob/6c8afb0a16d3aa74ee05d486f06afc63dd8b8ecf/docs/Provider-ABIs-v1.md). The module implements the decoder directly in C++20. It has no external library imports and uses the amd64 Linux kernel's anonymous memory mappings for storage.

## Try it

Install either [release package](https://github.com/Infiltrator-Projects/Image-SVG/releases/latest), then open [coast.svg](tests/coast.svg) or another SVG file with [Image Viewer](https://github.com/Infiltrator-Projects/Image-Viewer/releases/latest).

```sh
/Programs/image-viewer tests/coast.svg
```

## Saving pictures

The Image v1 writer receives pixels. It stores those pixels as a lossless PNG inside a self-contained SVG document with the original canvas size and transparency. The PNG codec is built from InfiltratorOS code. No separate PNG module is needed.

**Save edited pictures to a new name if you need the original paths and text.** An exported picture has one embedded image. An unedited same-format copy in Image Viewer 0.2.0 preserves the original SVG source.

## Decoding

The decoder parses SVG markup and draws at the caller's requested resolution. It handles viewBox scaling, groups, transforms, internal use references, paths with straight lines, curves and elliptical arcs, basic shapes, presentation attributes, inline styles, simple class, ID and element rules, solid colours, linear and radial gradients, fills, strokes and embedded base64 PNG images. An active-edge rasteriser combines 4 × 4 subpixel coverage with alpha blending.

This is a static SVG subset. Text layout, external resources, filters, masking, clipping paths, animation and scripting are unsupported. Some advanced style, stroke and group opacity rules are approximated. Unsupported elements can be omitted in a mixed drawing. The renderer never fetches a URL or runs a script.

The provider probes the file contents and supplies the required open, render and close operations. Output uses straight-alpha `0xAARRGGBB` pixels. Up to eight readers can be open at once. The input size limit is 128 MB, with at most 32,768 XML nodes and 64 nesting levels. Rendering is limited to 67,108,864 pixels per surface, 16,384 pixels per side and bounded shape complexity.

## Packaging and verification

The package `infiltrator-image-svg` upgrades the existing module in place at `/System/Resources/DataTypes/Images/sample-image-svg.so`. The filename and provider ID remain stable for compatibility with InfiltratorOS 1.0.178. The display name is now SVG.

- `make check` builds the module and its C test host. It checks the pinned ABI headers, the single public entry point, zero imports, absence of linked libraries, valid pixels, cancellation, truncation and resource bounds.
- `make release` builds a portable amd64 Debian package and a native installer from a clean committed checkout. The native installer fetches the pinned commit and compiles it for the local CPU.
- `make check-package` tests both packages, upgrade and removal using a temporary package database. Building requires a C11 and C++20 toolchain, Make, binutils, coreutils, Git, Bash and dpkg. No codec development packages are required.

The checks cover the landscape at two different resolutions, local references, arcs, transparent paint and an even-odd cutout. GitHub Actions installs both builds on a disposable host and checks the displayed colours in the actual Image Viewer window. The GUI test tools are only used by CI. Screenshots are retained in the workflow's `viewer-windows` artifact.

Licensed under [GPL-3.0-or-later](LICENSE).
