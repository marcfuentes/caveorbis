#version 100
precision mediump float;

uniform sampler2D u_tex; // GL_RGBA + GL_UNSIGNED_SHORT_5_5_5_1
uniform vec2 u_tex_size;
uniform int u_scanlines;
varying vec2 v_uv;

void main() {
    vec4 color = texture2D(u_tex, v_uv);
    if (u_scanlines != 0) {
        float line = fract(v_uv.y * u_tex_size.y);
        float mask = mix(0.72, 1.0, step(0.5, line));
        color.rgb *= mask;
    }
    gl_FragColor = vec4(color.rgb, 1.0);
}
