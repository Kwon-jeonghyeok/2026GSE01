#version 120
uniform vec4 color;
void main() {
    // Palette colors are authored in display space; lighting/compositing is linear.
    gl_FragColor=vec4(pow(max(color.rgb,vec3(0.0)),vec3(2.2)),color.a);
}
