# Custom Vulkan Post-Processing Shaders

Drop custom GLSL 450 fragment shaders in `shaders/post/<name>.glsl` (compiled to
`<name>.spv`) and enable them by name in `graphics.ini` or with `--post-chain`.

## Configuration (`graphics.ini`)

```ini
post_chain = smaa,bloom,cas
post_cas_sharpness = 0.50
post_bloom_threshold = 0.75
post_bloom_strength = 0.35
post_crt_strength = 0.50
post_lcd_strength = 0.50
```

Built-in pass names (case-insensitive): `smaa`, `cas`, `bloom`, `crt`, `lcd`,
or `off`/`none` to disable. Any other valid identifier (`[A-Za-z0-9_-]{1,63}`)
loads `<name>.spv` as a custom fragment pass.

CLI/environment overrides:
- `--post-chain <list>` (sets `SR_POST_CHAIN`)
- `--post-shader-dir <dir>` (sets `SR_POST_SHADER_DIR`)

If `anti_aliasing = smaa` is set and `smaa` is not explicitly listed in
`post_chain`, SMAA is automatically prepended to the chain.

## Shader Contract

Custom fragment shaders must be GLSL 450 compiled for Vulkan 1.0:

```glsl
#version 450

layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 out_color;

layout(set = 0, binding = 0) uniform sampler2D uSource;
layout(set = 0, binding = 1) uniform sampler2D uAux;

layout(push_constant) uniform PostParams {
    vec4 texel_size;   // (1/w, 1/h, w, h)
    vec4 source_size;  // (1/480, 1/272, 480, 272)
    vec4 params;       // x=strength (1.0 for custom), y=0, z=0, w=frame_index
} uPost;
```

## Compile Command

CMake automatically compiles `shaders/post/*.glsl` into
`<build_dir>/shaders/post/*.spv` when `glslangValidator` is installed.
To compile manually:

```bash
glslangValidator -V --target-env vulkan1.0 -S frag -o my_shader.spv my_shader.glsl
```

## Search Order for `<name>.spv`

1. `$SR_POST_SHADER_DIR/<name>.spv`
2. `<data_root>/shaders/post/<name>.spv`
3. `<exe_dir>/shaders/post/<name>.spv` (or `$SR_RESOURCE_DIR/shaders/post/<name>.spv`)
4. `./shaders/post/<name>.spv`
