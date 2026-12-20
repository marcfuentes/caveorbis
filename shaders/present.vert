#version 100
attribute vec2 a_pos;
attribute vec2 a_uv;
uniform int u_rotation; // 0 = 0 deg, 1 = 90 CW, 2 = 270 CCW
varying vec2 v_uv;

void main() {
    gl_Position = vec4(a_pos, 0.0, 1.0);
    if (u_rotation == 1) {
        v_uv = vec2(a_uv.y, 1.0 - a_uv.x);
    } else if (u_rotation == 2) {
        v_uv = vec2(1.0 - a_uv.y, a_uv.x);
    } else {
        v_uv = a_uv;
    }
}
