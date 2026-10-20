#version 120
attribute vec2 corner;
attribute vec2 origin;
attribute vec2 edge1;
attribute vec2 edge2;
attribute vec4 instanceColor;
varying vec4 tint;
void main()
{
    vec2 position = origin + corner.x * edge1 + corner.y * edge2;
    gl_Position = gl_ModelViewProjectionMatrix * vec4(position, 0.0, 1.0);
    tint = instanceColor;
}
