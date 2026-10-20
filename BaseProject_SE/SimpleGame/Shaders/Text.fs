#version 120
uniform sampler2D atlas;
uniform vec4 tint;
varying vec2 uv;
void main()
{
    gl_FragColor = vec4(tint.rgb, tint.a * texture2D(atlas, uv).a);
}
