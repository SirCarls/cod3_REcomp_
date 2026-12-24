# The camo paint's check

`camo_paint_test` starts the renderer without a window, draws one square that faces the eye, painted in several ways,
reads the picture back and compares its colours with the sums at the top of `shaders/camo_paint.glsl`, worked out on the
CPU. It does so without and with 4 samples a pixel, because each has pipelines of its own.

What it covers: a camo's colour in the light, its strength, its shine and environment map, the glow behind its windows
with the glow's two copies, the scale, and the direction a pattern slides. What it doesn't: the reflection cube and the
rim (the square faces the eye), and a gun's fine detail (its colour map here is one even colour).
